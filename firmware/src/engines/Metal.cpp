// The Metal engine (engines/Metal.h). Written natively from public techniques: the 808's six Schmitt-trigger squares and its cowbell's two
// (published circuit values), a struck plate's mode ratios, Simper's SVF for the bands and the high-pass, the lean voice's polynomials for every
// per-block exp2. Plaits' drums/hi_hat.h (MIT) was read for reference only.
#include "engines/Metal.h"

#include <math.h>
#include <new>
#include <string.h>

#include "core/Cold.h"
#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace metal {
namespace {

using lean::kCtl;                  // pitch, spread and band cutoffs move every kCtl samples when a listen moves them
constexpr float kCoherent = 0.5f;      // spread exponent (SPREAD 250) under which the cluster starts to sum in phase
constexpr float kCoherentCut = 0.3f;   // the bands' cut at SPREAD 0 (3 dB)
constexpr float kVelOctaves = 2.0f;    // VEL BRIGHT at its top: how far the softest hit's bands stand under the hardest's
constexpr float kIdle = dsp::kTailEnd;   // a band's envelope below this is over (-60 dB, engines/EngineDsp.h)
// Six squares make a dense, noise-like band: its last sample over -60 dB of the hit's spiky first peak lands 5 to 10% before the envelope's own
// -60 dB point (measured on the 808 presets); a tonal cluster (two squares, or triangles) tracks its envelope. tail() reports the sound's, as
// the kernel bounds measure it.
constexpr float kDenseTail = 0.92f;
using dsp::kLn1e3;

// The ratio tables, lowest oscillator first. A set's size is its own: the cluster runs exactly that many oscillators.
constexpr int kOsc = 6;                                      // the largest set
constexpr float k808Ratios[] = {1.0f, 1.4827f, 1.8003f, 2.5460f, 2.6303f, 3.8967f};   // 205.3, 304.4, 369.6, 522.7, 540, 800 Hz
constexpr float kCowbellRatios[] = {1.0f, 1.4815f};          // 540 and 800 Hz
constexpr float kPlateRatios[] = {1.0f, 1.5937f, 2.1355f, 2.2954f, 2.6531f, 2.9173f};  // a free circular plate's first modes
struct SetDef { const float* ratio; uint8_t n; };
constexpr SetDef kSets[] = {
    {k808Ratios, sizeof k808Ratios / sizeof k808Ratios[0]},
    {kCowbellRatios, sizeof kCowbellRatios / sizeof kCowbellRatios[0]},
    {kPlateRatios, sizeof kPlateRatios / sizeof kPlateRatios[0]},
};
constexpr int kSetCount = sizeof kSets / sizeof kSets[0];
static_assert(kSetCount == kPlate + 1, "a ratio table per Set");

constexpr float kRoundFrom = 0.06f;                          // of the rate: a triangle over this gives way to a sine
constexpr int kBands = 2;                                   // LO and HI

struct BandPatch {
    float weight;        // its share of the loudness: LEVEL squared, times how long it lasts
    uint8_t on;
    float hz, q;
    float level;
    float decayK;        // per sample, -60 dB over DECAY
};
struct Patch {
    uint8_t set, wave, n, hpOn;
    float baseHz;
    float lr[kOsc];      // log2 of each ratio
    float spread;        // the ratios' exponent: 1 = the set's own
    float ring, noise;
    float hpHz;
    float velBright;     // octaves the bands fall for the softest hit
    float work;          // what the oscillators cost, in voice units (cost)
    lean::SvfCoef hp;
    BandPatch b[kBands];
    float sr, invSr;
    float tail;
    int32_t declickN;
    mutable float at60;  // throughBands at note 60, once a note has asked for it (0: none has)
};

struct Band {
    lean::Svf f; lean::SvfCoef c;
    float env, decayK;
};
// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane.
struct Voice {
    uint32_t ph[kOsc], inc[kOsc];
    Band b[kBands];
    lean::Svf hp;
    uint32_t rng;
    float vel, pitchMul;
    float velTone;                        // octaves the bands stand under their FREQ for this hit's velocity
    float pitchNow, spreadNow, toneNow;   // the bend and the listen values the increments and the band coefficients were made for
    float off, offStep; int32_t offN;     // the re-strike declick: the old voice's last value, faded to 0
    float last;
    int32_t ctl;
    dsp::Level lv;                        // level() (W13 B)
    uint8_t active, fresh;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Metal patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Metal voice over the cap");

int16_t asKnob(const int16_t* v, int i);   // v[i] as its knob could hold it (under the knobs, below)

void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    const auto in = [&](int i) { return asKnob(v, i); };   // (what tunes a filter: outside its range the filter never settles)
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.set = (uint8_t)((unsigned)v[SET] < (unsigned)kSetCount ? v[SET] : 0);   // (a value under its range too: none is read before the table)
    P.wave = (uint8_t)v[WAVE];
    const SetDef& s = kSets[P.set];
    P.n = s.n;
    for (int i = 0; i < s.n; ++i) P.lr[i] = log2f(s.ratio[i]);
    P.baseHz = dsp::hzOfTune(in(TUNE));
    P.spread = (float)v[SPREAD] * (1.0f / 500.0f);
    P.ring = (float)v[RING] * 0.001f;
    const float nz = (float)v[NOISE] * 0.001f;
    P.noise = nz * nz;   // the knob's low half stays a tint
    P.velBright = (float)v[VEL_BRIGHT] * 0.001f * kVelOctaves;
    P.hpOn = v[HPF] > 0;
    P.hpHz = dsp::hzOfTune(in(HPF));
    P.hp = lean::svfCoef(P.hpHz, 0.7071f, P.sr);
    float edges = 0.0f, high = 0.0f, last = 0.0f;   // a sample's edges, and the pairs that stand high (triangles)
    for (int i = 0; i < P.n; ++i) {
        const float f = fminf(P.baseHz * lean::fastExp2(P.lr[i] * P.spread) * P.invSr, 0.45f);
        edges += 2.0f * f;
        if (i % 2 && fmaxf(f, last) > kRoundFrom) high += 1.0f;
        last = f;
    }
    // (fitted, see cost(): an edge costs, the time between two does not; the cowbell's are softened)
    if (P.wave == kTriangle) P.work = P.n == 2 ? 0.05f : 0.37f + 0.085f * high;
    else P.work = P.n == 2 ? 0.62f * fminf(edges, 0.4f) + 0.26f * edges : 0.035f + 0.115f * edges;
    float peak = 0.0f;
    for (int k = 0; k < kBands; ++k) {
        const int a = k * kBandStride;
        BandPatch& b = P.b[k];
        b.level = (float)v[a + LO_LEVEL] * 0.001f;
        b.on = b.level > 0.0f;
        b.hz = dsp::hzOfTune(in(a + LO_FREQ));
        b.q = 0.5f * powf(20.0f, (float)in(a + LO_RES) * 0.001f);   // 0.5 .. 10
        const float n = (float)v[a + LO_DECAY] * 0.001f * P.sr;
        b.weight = b.level * b.level * powf(n > 1.0f ? n : 1.0f, 0.8f);   // (the ear: a hit twice as long is not quite twice as loud)
        b.decayK = expf(kLn1e3 / (n > 1.0f ? n : 1.0f));
        if (b.on && b.level > peak) peak = b.level;
    }
    const float tailK = P.n == kOsc && P.wave == kSquare ? kDenseTail : 1.0f;
    for (const BandPatch& b : P.b)   // seconds until this band is 60 dB under the louder band's start
        if (b.on) {
            const float thr = 1e-3f * peak / b.level;
            if (thr < 1.0f) P.tail = fmaxf(P.tail, tailK * logf(thr) / logf(b.decayK) * P.invSr);
        }
    P.declickN = (int32_t)(kDeclickMs * 0.001f * P.sr + 0.5f);
}

// The cluster's increments for a pitch offset (octaves) and a spread exponent.
void setIncs(Voice& v, const Patch& P, float pitchOct, float spread) {
    const float base = P.baseHz * v.pitchMul * lean::fastExp2(pitchOct) * P.invSr;
    for (int i = 0; i < P.n; ++i) {
        // Rounded to 2^-20 of a cycle (0.04 cents at 205 Hz): a square's edge falls on a whole sample, so an increment one float ulp apart (FMA on
        // one target, not the other) would drift the edges and move whole samples; on this grid both targets land on the same increment.
        const float f = lean::fclamp(base * lean::fastExp2(P.lr[i] * spread), 0.0f, 0.45f);
        v.inc[i] = (uint32_t)lean::floorInt(f * 1048576.0f + 0.5f) << 12;
    }
    v.pitchNow = pitchOct; v.spreadNow = spread;
}
void setBands(Voice& v, const Patch& P, float toneOct) {
    const float m = lean::fastExp2(toneOct);
    for (int k = 0; k < kBands; ++k) v.b[k].c = lean::svfCoef(P.b[k].hz * m, P.b[k].q, P.sr);
    v.toneNow = toneOct;
}

// How much of the cluster gets through the bands with its oscillators `mul` times their pitch: a power, near enough to set two notes of one sound
// side by side (within 1 dB of the loudness measured over C3 to C5 on 36 of 37 presets). Each oscillator's first harmonics by themselves, the
// rest as an even spectrum, NOISE under them.
DBOY_COLD float throughBands(const Patch& P, float mul) {
    constexpr int kHarmonics = 3;                       // 1, 3, 5
    constexpr float kEarHz = 1500.0f, kEar = 2.5f;      // the ear hears what lies over the first by 1 + the second stronger (K-weighting)
    const bool tri = P.wave == kTriangle;
    const float dry = 1.0f - P.noise, tones = dry * dry * (tri ? 0.33f : 0.81f) / (float)(P.n * P.n), hpInv = 1.0f / P.hpHz;   // (HPF off: 8 Hz)
    const float plain = (1.0f - P.ring) * (1.0f - P.ring), rung = P.ring * P.ring * (tri ? 0.22f : 0.5f);
    float hz[kOsc];
    for (int i = 0; i < P.n; ++i) hz[i] = fminf(P.baseHz * mul * lean::fastExp2(P.lr[i] * P.spread), 0.45f * P.sr);
    struct Through { float inv, q2, width, mid, got; } bands[kBands];
    // the band's, the high-pass's and the ear's gain at f, squared, for each band: the last two are the same for all of them
    const auto heard = [&](float f, float* out, int from, int to) {
        f = fmaxf(f, 1.0f);
        const float e = f * f * (1.0f / (kEarHz * kEarHz)), h = f * hpInv, h4 = h * h * h * h, ear = 1.0f + kEar * e, earDiv = 1.0f + e, hpDiv = 1.0f + h4;
        for (int k = from; k < to; ++k) {
            if (!P.b[k].on) continue;
            const float x = f * bands[k].inv, x2 = x * x, d = x2 - 1.0f;
            out[k] = x2 * ear * h4 / ((x2 + bands[k].q2 * d * d) * earDiv * hpDiv);
        }
    };
    float at[kBands], over[kBands];
    for (int k = 0; k < kBands; ++k) {
        const BandPatch& b = P.b[k];
        if (!b.on) continue;
        bands[k] = {1.0f / b.hz, b.q * b.q, 1.57f * b.hz / b.q, 0.0f, 0.0f};   // width: the band as an even spectrum sees it
        heard(b.hz, at, k, k + 1);
        bands[k].mid = at[k];
    }
    for (int i = 0; i < P.n; ++i) {
        for (int j = 0; j < kHarmonics; ++j) {
            const float h = (float)(2 * j + 1), f = hz[i] * h, a = 1.0f / (h * h), weight = plain * (tri ? a * a : a);
            if (f >= 0.5f * P.sr) continue;
            heard(f, at, 0, kBands);
            for (int k = 0; k < kBands; ++k) if (P.b[k].on) bands[k].got += weight * at[k];
        }
        for (int k = 0; k < kBands; ++k) {
            if (!P.b[k].on) continue;
            const float h = P.b[k].hz / hz[i];
            if (h > (float)(2 * kHarmonics)) bands[k].got += plain * (tri ? 1.0f / (h * h * h * h) : 1.0f / (h * h)) * bands[k].width / (2.0f * hz[i]) * bands[k].mid;
        }
    }
    for (int i = 0; rung > 0.0f && i + 1 < P.n; i += 2) {
        heard(fabsf(hz[i] - hz[i + 1]), at, 0, kBands);
        heard(hz[i] + hz[i + 1], over, 0, kBands);
        for (int k = 0; k < kBands; ++k) if (P.b[k].on) bands[k].got += rung * (at[k] + over[k]);
    }
    float sum = 0.0f;
    for (int k = 0; k < kBands; ++k) {
        const BandPatch& b = P.b[k];
        if (b.on) sum += b.weight * (bands[k].got * tones + P.noise * P.noise * 0.66f * bands[k].width / (0.5f * P.sr) * bands[k].mid);
    }
    return sum;
}
// The gain that keeps a note as loud as note 60: the bands stand still while the oscillators move under them, so a bowl was 22 dB louder two
// octaves up. A drum at its own pitch asks nothing; another note costs about half a point of a block, once, here and not in compile(), and the sound's first one twice that.
float keyGain(const Patch& P, float mul) {
    constexpr float kMost = 4.0f;                       // 12 dB either way: a note the bands all but shut out stays the quieter one
    if (mul == 1.0f) return 1.0f;
    if (P.at60 == 0.0f) P.at60 = throughBands(P, 1.0f);
    return lean::fclamp(sqrtf((P.at60 + 1e-12f) / (throughBands(P, mul) + 1e-12f)), 1.0f / kMost, kMost);
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool restrike = v.active;
    const float last = v.last;
    new (&v) Voice();   // (in place: v = Voice{} is built on the stack and copied)
    v.pitchMul = ev.note >= 0 || ev.detune ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f)) : 1.0f;   // detune: cents (design L22)
    setIncs(v, P, 0.0f, P.spread);
    v.velTone = -P.velBright * (1.0f - dsp::hardOf(ev.vel));
    setBands(v, P, v.velTone);
    for (int k = 0; k < kBands; ++k) {
        v.b[k].env = P.b[k].on ? 1.0f : 0.0f;
        v.b[k].decayK = P.b[k].decayK;
    }
    v.rng = dsp::laneSeed(ev.lane, 0);
    v.vel = dsp::velGain(ev.vel) * keyGain(P, v.pitchMul);
    v.off = restrike ? last : 0.0f;
    v.offN = restrike && P.declickN > 0 ? P.declickN : 0;
    v.offStep = v.offN ? v.off / (float)v.offN : 0.0f;
    v.last = last;
    v.ctl = kCtl;
    v.active = 1;
    v.fresh = 1;
    v.lv = dsp::Level{};
}

void release(void*) {}   // one-shot: the bands' envelopes end the hit

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.value(v.vel) : 0.0f; }

constexpr uint32_t kHalf = 1u << 31;   // half a turn: a square's edge is there

// m samples of N squares into buf. Between two edges the cluster does not move, so the edges are looked up and the value held between them: a square
// is its top bit, and a ring-modulated pair of squares is their XOR. Six are a dense cluster no fold stands out of: they keep their hard edges.
// The cowbell's two are heard as tones. An edge between two samples: both give way by how near it fell (a two-sample polyBLEP), or it would jump
// to a whole sample and the harmonics over half the rate fold back as tones the note does not have. (Out of line: the six have a place in fast memory.)
template <int N>
__attribute__((noinline)) void squares(Voice& v, float ring, float* buf, int m) {
    static_assert(N % 2 == 0 && N <= 6, "the ring takes the oscillators in pairs, and a byte holds their edges");
    constexpr bool kSoft = N == 2;
    constexpr uint32_t kStates = (1u << N) - 1u, kPairs = 0x15u & kStates;   // (the first of each pair)
    constexpr int kCuts = 6;                          // the first bit of `turns` that says an oscillator gives way here
    uint8_t turns[kCtl];
    float cut[kSoft ? N : 1][kCtl];                   // read only where its bit is set
    for (int j = 0; j < m; ++j) turns[j] = 0;
    uint32_t state = 0;
    for (int i = 0; i < N; ++i) {
        const uint32_t ph = v.ph[i], inc = v.inc[i];
        v.ph[i] = ph + inc * (uint32_t)m;
        state |= (ph >> 31) << i;
        if (!inc) continue;
        const float per = kSoft ? 1.0f / (float)inc : 0.0f;
        const auto giveWay = [&](int j, float q) { if (j >= 0 && j < m) { cut[i][j] = q * q; turns[j] |= (uint8_t)(1u << (kCuts + i)); } };
        uint32_t left = kHalf - (ph & (kHalf - 1u));   // to the next edge
        for (uint32_t k = 0;;) {
            const uint32_t n = (left + inc - 1u) / inc, over = n * inc - left;   // the first sample past it, and by how much
            k += n;
            if (k > (uint32_t)m + (kSoft ? 1u : 0u)) break;
            if (kSoft) {   // (a sample between two edges less than a sample away takes the nearer)
                const float q = (float)over * per;
                if (over <= kHalf / 2) giveWay((int)k - 1, 1.0f - q);
                if (inc - over <= kHalf / 2) giveWay((int)k - 2, q);
            }
            if (k > (uint32_t)m) break;
            turns[k - 1] ^= (uint8_t)(1u << i);
            left = kHalf - over;
        }
    }
    const float a = (1.0f - ring) / (float)N, b = ring * 2.0f / (float)N;   // of each oscillator, of each pair
    // (one product to a sum, here and below: with two, a compiler that fuses them may choose differently at a block's end than inside it, and where
    // the host cuts a block would move a sample)
    const float a2 = 2.0f * a, b2 = 2.0f * b;
    const auto held = [&] { return (1.0f - a2 * (float)__builtin_popcount(state)) - b2 * (float)__builtin_popcount((state ^ (state >> 1)) & kPairs); };
    float flat = held();
    for (int j = 0; j < m; ++j) {
        const uint32_t t = turns[j];
        if (t) {
            state ^= t & kStates;
            flat = held();
            if (kSoft && t >> kCuts) {
                const float c0 = t & (1u << kCuts) ? cut[0][j] : 0.0f, c1 = t & (2u << kCuts) ? cut[N > 1 && kSoft ? 1 : 0][j] : 0.0f;
                const bool rung = (state ^ (state >> 1)) & 1u;
                buf[j] = (flat - a * ((state & 1u ? -c0 : c0) + (state & 2u ? -c1 : c1))) - b * (rung ? -(c0 + c1) : c0 + c1);
                continue;
            }
        }
        buf[j] = flat;
    }
}

// m samples of two triangles, a of each and b of their product, added to buf. kRound: they stand high (triangles).
template <bool kRound>
void trianglePair(uint32_t* ph, const uint32_t* inc, float a, float b, const float* round, float* buf, int m) {
    uint32_t p0 = ph[0], p1 = ph[1];
    const uint32_t i0 = inc[0], i1 = inc[1];
    const float r0 = round[0], r1 = round[1];
    const auto wave = [](uint32_t p, float r) {
        const int32_t t = (int32_t)p;
        const float o = (float)(t ^ (t >> 31)) * (1.0f / 1073741824.0f) - 1.0f;   // |t| / 2^30 - 1: a triangle in [-1, 1)
        if (!kRound) return o;
        const float o2 = o * o;
        return o + r * o * (0.2733f - o2 * (0.5236f - o2 * 0.0645f));   // toward the sine of its own first harmonic
    };
    for (int j = 0; j < m; ++j) {
        p0 += i0; p1 += i1;
        const float x = wave(p0, r0), y = wave(p1, r1);
        buf[j] = (buf[j] + x * (a + b * y)) + a * y;
    }
    ph[0] = p0; ph[1] = p1;
}

// m samples of N triangles into buf. One played high gives way to a sine as its harmonics near half the rate, and a ringing pair fades as its sum
// does: past it they come back as low tones, and the bands of a bowl or a bell, which stand low, let little else through.
template <int N>
void triangles(Voice& v, float ring, float* buf, int m) {
    static_assert(N % 2 == 0, "the ring takes the oscillators in pairs");
    constexpr bool kRounds = N == kOsc;   // (no shipped sound plays the cowbell's pair as triangles)
    constexpr float kTurn = 1.0f / 4294967296.0f;
    constexpr uint32_t kFrom = (uint32_t)(kRoundFrom * 4294967296.0f);
    const float a = (1.0f - ring) / (float)N, b = ring * 2.0f / (float)N;
    for (int j = 0; j < m; ++j) buf[j] = 0.0f;
    for (int i = 0; i < N; i += 2) {
        const float f0 = (float)v.inc[i] * kTurn, f1 = (float)v.inc[i + 1] * kTurn;
        const float fade = kRounds ? lean::fclamp(5.0f - 10.0f * (f0 + f1), 0.0f, 1.0f) : 1.0f;
        const float round[2] = {lean::fclamp((f0 - kRoundFrom) * 20.0f, 0.0f, 1.0f), lean::fclamp((f1 - kRoundFrom) * 20.0f, 0.0f, 1.0f)};   // count-ok: the pair
        if (kRounds && (v.inc[i] > kFrom || v.inc[i + 1] > kFrom)) trianglePair<true>(v.ph + i, v.inc + i, a, b * fade, round, buf, m);
        else trianglePair<false>(v.ph + i, v.inc + i, a, b * fade, round, buf, m);
    }
}

// The bands' outputs come from lean::Svf's own two states with the steps that leaves: v1 = a1 (ic1 + g (x - ic2)), and both states move by it.
struct Tick {
    float a1, g, ic1, ic2;
    Tick(const lean::Svf& f, const lean::SvfCoef& c) : a1(c.a1), g(c.a2 / c.a1), ic1(f.ic1), ic2(f.ic2) {}
    inline float band(float x) {
        const float v1 = a1 * (ic1 + g * (x - ic2));
        ic1 = 2.0f * v1 - ic1;
        ic2 += 2.0f * g * v1;
        return v1;
    }
    void keep(lean::Svf& f) const { f.ic1 = ic1; f.ic2 = ic2; }
};

// x through one band or both, in place, each under its envelope. A band that has ended (or was never on) is not worked out.
template <bool kBoth>
void bands(Band& p, Band& q, float gp, float gq, float* x, int m) {
    Tick f(p.f, p.c), h(q.f, q.c);
    float ep = p.env, eq = q.env;
    const float kp = p.decayK, kq = q.decayK;
    for (int j = 0; j < m; ++j) {
        const float s = x[j];
        float y = gp * ep * f.band(s);
        ep *= kp;
        if (kBoth) { y += gq * eq * h.band(s); eq *= kq; }
        x[j] = y;
    }
    f.keep(p.f); p.env = ep;
    if (kBoth) { h.keep(q.f); q.env = eq; }
}

// m samples of the cluster, NOISE, the high-pass and the two bands into buf (overwritten), a pass each.
void cluster(Voice& v, const Patch& P, float noise, float* buf, int m) {
    if (P.wave == kTriangle) { if (P.n == 2) triangles<2>(v, P.ring, buf, m); else triangles<kOsc>(v, P.ring, buf, m); }
    else if (P.n == 2) squares<2>(v, P.ring, buf, m);
    else squares<kOsc>(v, P.ring, buf, m);
    if (noise > 0.0f) {
        uint32_t rng = v.rng;
        for (int j = 0; j < m; ++j) buf[j] += noise * (dsp::white(rng) - buf[j]);
        v.rng = rng;
    }
    if (P.hpOn) {
        Tick f(v.hp, P.hp);
        const float k = P.hp.k + f.g;                 // x - k v1 - v2, and v2 = ic2 + g v1
        for (int j = 0; j < m; ++j) {
            const float x = buf[j] - f.ic2;
            buf[j] = x - k * f.band(buf[j]);
        }
        f.keep(v.hp);
    }
    // the SVF's band output has gain Q at the cutoff: back to unity. Near SPREAD 0 the oscillators fall into one frequency and sum in phase,
    // where spread out they partly cancel: the bands come down by up to 3 dB over SPREAD's bottom quarter (#501; 1 above it, bit for bit)
    const float sg = v.spreadNow < kCoherent ? 1.0f - kCoherentCut * (1.0f - v.spreadNow * (1.0f / kCoherent)) : 1.0f;
    const float g0 = P.b[0].level * v.b[0].c.k * sg, g1 = P.b[1].level * v.b[1].c.k * sg;
    if (v.b[0].env == 0.0f) bands<false>(v.b[1], v.b[0], g1, g0, buf, m);
    else if (v.b[1].env == 0.0f) bands<false>(v.b[0], v.b[1], g0, g1, buf, m);
    else bands<true>(v.b[0], v.b[1], g0, g1, buf, m);
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const float spread = fmaxf(P.spread + mod.listen[2], 0.0f);   // SPREAD: +-500 of the knob
    const float tone = mod.listen[1];                          // TONE: the bands +-1 octave
    const float noise = lean::fclamp(P.noise + mod.listen[3], 0.0f, 1.0f);   // NOISE: added to the mix
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (v.fresh) {   // DECAY (per hit): each band's decay time times 2^(3 listen), latched at the hit's first block (open <-> closed)
            v.fresh = 0;
            const float d = mod.listen[0];
            if (d != 0.0f) {
                const float s = lean::fastExp2(-3.0f * d);
                for (Band& b : v.b) b.decayK = lean::fastExp2(lean::fastLog2(b.decayK) * s);
            }
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid, so the segment sizes never move a sample
                for (Band& b : v.b) if (b.env < kIdle) b.env = 0.0f;
                if (spread != v.spreadNow || mod.bend != v.pitchNow) setIncs(v, P, mod.bend, spread);
                if (tone + v.velTone != v.toneNow) setBands(v, P, tone + v.velTone);
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float buf[kCtl];
            if (v.b[0].env != 0.0f || v.b[1].env != 0.0f) cluster(v, P, noise, buf, m);
            else for (int j = 0; j < m; ++j) buf[j] = 0.0f;
            float y = v.last, pk = 0.0f;
            const float g = v.vel;
            if (v.offN <= 0) {
                for (int j = 0; j < m; ++j) { y = buf[j] * g; pk = fmaxf(pk, fabsf(y)); buf[j] = y; l[i + j] += y; }
            } else {
                float off = v.off;
                int32_t offN = v.offN;
                for (int j = 0; j < m; ++j) {
                    y = buf[j] * g + off;
                    pk = fmaxf(pk, fabsf(y));
                    if (offN > 0) { off -= v.offStep; if (--offN == 0) off = 0.0f; }
                    buf[j] = y;
                    l[i + j] += y;
                }
                v.off = off; v.offN = offN;
            }
            if (r) for (int j = 0; j < m; ++j) r[i + j] += buf[j];   // a stereo caller gets the same signal (Metal is kMono)
            v.last = y;
            v.ctl -= m;
            v.lv.add(pk, m);
            i += m;
        }
        v.active = v.b[0].env != 0.0f || v.b[1].env != 0.0f || v.offN > 0;
        if (!v.active) { v.last = 0.0f; v.lv = dsp::Level{}; }
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice). Fitted to the M7's instructions over the shipped presets and each knob's ends (tests/qemu/costs.cpp).
float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    return 0.355f + P.work + (P.noise > 0.0f ? 0.07f : 0.0f) + (P.hpOn ? 0.07f : 0.0f) + 0.05f * (float)(P.b[0].on + P.b[1].on);
}

// Rung 0: drop the high-pass (the bands still shape the cluster).
void shed(void* patch, uint16_t mask) {
    if (mask & 1u) static_cast<Patch*>(patch)->hpOn = 0;
}

float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}   // no arena

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
constexpr const char* kSetNames[] = {"808", "COWBELL", "PLATE"};
constexpr const char* kWaveNames[] = {"SQUARE", "TRIANGLE"};
constexpr ParamDef kParamDefs[kParams] = {
    {"SET", 0, kPlate, k808, Display::List, 0, kSetNames},        {"TUNE", 0, 1350, 558, Display::Pitch, kLv, nullptr},
    {"SPREAD", 0, 1000, 500, Display::Permille, kLv, nullptr},    {"WAVE", 0, kTriangle, kSquare, Display::List, 0, kWaveNames},
    {"RING", 0, 1000, 0, Display::Permille, kLv, nullptr},        {"NOISE", 0, 1000, 150, Display::Permille, kLv | kLowCoarse, nullptr},
    {"LOW CUT", 0, 1350, 1080, Display::Pitch, kLv | kHighFine, nullptr},
    {"LO FREQ", 0, 1350, 1100, Display::Pitch, kLv | kHighFine, nullptr},     {"LO RES", 0, 1000, 300, Display::Permille, kLv, nullptr},
    {"LO DECAY", 5, 8000, 40, Display::Ms, kLv, nullptr},         {"LO LEVEL", 0, 1000, 500, Display::Permille, kLv | kLowFine, nullptr},
    {"HI FREQ", 0, 1350, 1190, Display::Pitch, kLv | kHighFine, nullptr},     {"HI RES", 0, 1000, 400, Display::Permille, kLv, nullptr},
    {"HI DECAY", 5, 8000, 60, Display::Ms, kLv, nullptr},         {"HI LEVEL", 0, 1000, 900, Display::Permille, kLv | kLowFine, nullptr},
    {"VEL BRIGHT", 0, 1000, 0, Display::Permille, 0, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {SET, TUNE, SPREAD, WAVE, RING, NOISE, HPF, VEL_BRIGHT}},
    {"BODY",   Group::Body,   {LO_FREQ, LO_RES, LO_DECAY, LO_LEVEL, HI_FREQ, HI_RES, HI_DECAY, HI_LEVEL}},
};

}  // namespace

// The five presets the kernel bounds pin (tests/engines/test_metal.cpp). OPEN HAT is CLOSED HAT with longer decays.
//              SET       TUNE SPRD WAVE       RING NOISE  HPF | LO FREQ RES DECAY LEVEL | HI FREQ RES DECAY LEVEL
const Preset kPresets[] = {
    {"CLOSED HAT", {k808,     558, 500, kSquare,     0, 150, 1080,  1100, 300,   40, 500,  1190, 400,   60, 900}},
    {"OPEN HAT",   {k808,     558, 500, kSquare,     0, 150, 1080,  1100, 300,  300, 500,  1190, 400,  500, 900}},
    {"CYMBAL",     {k808,     558, 500, kSquare,   300, 100, 1000,  1080, 200,  350, 600,  1200, 200, 1600, 900}},
    {"COWBELL",    {kCowbell, 725, 500, kSquare,     0,   0,    0,   790, 200,  350, 450,  1000, 200,  120, 200}},
    {"BELL",       {kPlate,   810, 500, kTriangle, 200,   0,    0,   810, 300, 1500, 900,  1000,   0,  500, 300}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Metal, "METAL",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), 0,
    kOneObject | kMono | kDecaysHeld | kBends,
    {{"DECAY", kPerHit | kPerBar, {LO_DECAY, HI_DECAY}, ListenLaw::Octaves, 3},
     {"TONE", kSmooth | kPerHit | kPerBar, {LO_FREQ, HI_FREQ}, ListenLaw::Add, 120},
     {"SPREAD", kSmooth | kPerHit | kPerBar, {SPREAD, kNoParam}, ListenLaw::Add, 500},
     {"NOISE", kSmooth | kPerHit | kPerBar, {NOISE, kNoParam}, ListenLaw::Square, 1000}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets),
};

}  // namespace metal
}  // namespace engines
