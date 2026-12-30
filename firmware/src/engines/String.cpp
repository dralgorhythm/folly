// Written natively from public techniques: the Karplus-Strong loop as a waveguide with Jaffe and Smith's extensions, a
// tube as an inverting reflection at half the length, Catmull-Rom reads. Rings' string model (MIT) was read for
// reference only.
#include "core/Cold.h"
#include "engines/String.h"

#include <math.h>
#include <string.h>

#include <initializer_list>

#include "engines/Amp.h"
#include "engines/EngineDsp.h"
#include "engines/Exciter.h"
#include "engines/Wood.h"
#include "lean/LeanDsp.h"
#include "lean/Mix.h"

namespace engines {
namespace string {
namespace {

using lean::kCtl;   // idle checks and choices of loop move on this grid
constexpr uint32_t kMask = kLine - 1;
static_assert((kLine & kMask) == 0, "the line wraps with a mask");
constexpr float kLevel = 0.5f;   // the peak at velocity 127: room for a pluck onto a ringing string
constexpr float kNoiseLevel = 0.25f;   // the burst's RMS into the loop at NOISE 1000
constexpr float kNoiseYield = 0.3f;   // NOISE 1000 takes this off both (3 dB): pulse and burst peak together
constexpr float kIdle = dsp::kTailEnd * kLevel;   // a whole period under it ends the hit
constexpr float kGMax = 0.99995f;   // gain a pass: over it a high note self-oscillates
using dsp::kLog2Of1e3;
constexpr float kMinPeriod = 8.0f;   // samples: the tube's tap still has four points behind it
constexpr float kMaxPeriod = (float)(kLine - 4);
constexpr int kFade = 64;   // samples (1.5 ms): taps crossfade to a new pitch
constexpr float kFlush = 1e-18f;   // added and taken off, zeroes a pulse's smeared edges,
                                   // which would turn denormal long before the hit ends
// LET GO 1000: stops the string in 40 ms, its top first
constexpr float kPawS = 0.04f, kPawOct = 5.5f, kPawLoss = 0.12f;
constexpr float kPawLands = 0.25f;   // share of the way each control block: 3 ms, no click
constexpr int kTailHarmonics = 12;   // weighed one by one; the rest decay at the 13th's rate

// One read: ages d+1, d, d-1, d-2 samples, oldest first. The weights carry the fractional delay and the tap's share of
// the loop (1 - TUBE for the string's, -TUBE for the tube's).
constexpr int kPoints = 4;
constexpr int kMaxTaps = 2;   // the string's and the tube's
constexpr int kBisect = 40;   // 30 s to under a sample
struct Tap {
    int32_t d;
    float c[kPoints];
};

struct Patch {
    float* line;   // the lane's arena: kLine floats
    // loss: the filter's outer weight, 0..0.25; pos: middle to bridge
    float baseHz, decayS, loss, tube, pos;
    float sr, invSr, burstN;   // samples to -60 dB
    // LET GO: seconds to -60 dB once the note ends (0: it rings on), and the loss it adds
    float letGoS, letGoLoss;
    wood::Wood box;   // WOOD and BOX
    uint8_t boxed, taps, points;   // shed: 1 tap (TUBE snaps to its nearer end), 2 points (linear)
    exciter::Patch ex;
    amp::Patch hand;
};

// All-zero bytes are idle. With w = hist = 0 no sample is read before this voice wrote it, so the arena never needs
// clearing.
struct Voice {
    exciter::State a, b;   // the strike, and its copy a pick delay late, subtracted (the comb)
    Tap tap[kMaxTaps], old[kMaxTaps];   // the loop's reads, and those it crossfades from
    float gp, gn;   // pulse and burst, with velocity
    float vel, hard, pitchMul, place;
    float let0, let1;   // k0 and k1 under LET GO, found at the hit: release() has no patch
    float s1, s2, top;   // the box
    float k0, k1;   // the loss filter's outer and centre weights times the loop gain
    float r1, r2;   // its history
    uint32_t w, hist;   // the next sample's index; samples written in this voice's life (at most kLine)
    int32_t pickWait, period, quiet, fade, ctl;
    float blockPeak;
    struct {
        uint32_t at, n;
    } lower[2 * kMaxTaps];   // stretches of the line the envelope has still to bring down, to `lowTo`
    float lowTo;
    dsp::Level lv;
    amp::State hand;
    uint8_t nt, ont, lane, active, fresh, exciting, slow, let, lowering;
    uint8_t points;   // this hit's: Hermite weights read as linear ones, after a shed, make the loop grow
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "String patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "String voice over the cap");

// At f cycles a sample: weights p, 1 - 2p, p, so one sample of delay at every f and gain 1 at DC.
inline float lossGain(float p, float f) { return 1.0f - 2.0f * p + 2.0f * p * lean::fastSinCycles(f + 0.25f); }

// Samples, held where the line and the reads allow; f0 in cycles a sample.
inline float periodOf(float f0) {
    const float L = f0 > 1e-9f ? 1.0f / f0 : kMaxPeriod;
    return lean::fclamp(L, kMinPeriod, kMaxPeriod);
}

// The gain and loss with which period L rings to -60 dB in decayS. A: the decay a period must give; u = A^-1/2. The
// string's tap returns once a period, the tube's twice: g H(f0) ((1 - t) u^2 + t u) = 1. On high notes DAMP backs off
// until DECAY holds with g under kGMax.
struct Loop {
    float g, loss;
};
inline Loop loopFor(const Patch& P, float L, float decayS, float loss) {
    const float A = lean::fastExp2(kLog2Of1e3 * L * P.invSr / decayS);
    const float mix = (1.0f - P.tube) + P.tube * sqrtf(A);
    const float need = A / (kGMax * mix);   // the least H(f0) that keeps g under kGMax
    const float slope = 2.0f * (1.0f - lean::fastSinCycles(1.0f / L + 0.25f));   // H(f0) = 1 - p * slope
    if (slope > 1e-9f && 1.0f - loss * slope < need) loss = need < 1.0f ? (1.0f - need) / slope : 0.0f;
    const float g = A / (lossGain(loss, 1.0f / L) * mix);
    return {g < kGMax ? g : kGMax, loss};
}

// Log2 a sample, from the root u of g H(fk) ((1 - t) u^2 + s t u) = 1; s is +1 for an odd harmonic, -1 for an even one.
// 0: gone (an even one near TUBE 1000), and the caller must give it amp 0.
inline float harmonicRate(const Patch& P, const Loop& lp, float L, int k) {
    const float c = 1.0f / (lp.g * lossGain(lp.loss, (float)k / L));
    const float t = P.tube, a = 1.0f - t, s = (k & 1) ? t : -t;
    float u;
    if (a < 1e-4f) {
        if (s <= 0.0f) return 0.0f;
        u = c / s;
    } else {
        const float disc = sqrtf(s * s + 4.0f * a * c);
        u = s > 0.0f ? 2.0f * c / (s + disc) : (disc - s) / (2.0f * a);
    }
    if (u <= 1.0f) u = 1.0f + 1e-6f;
    return -2.0f * lean::fastLog2(u) / L;
}

// Samples: the middle is half a period, the bridge 4%.
inline int32_t pickOf(float pos, float L) {
    const int32_t k = (int32_t)(L * (0.5f - 0.46f * pos) + 0.5f);
    return k > 1 ? k : 1;
}

// Per unit of the exciter's height: two half-sines of width w, P apart, opposite in sign, peak at sin(pi P / w) where
// they overlap (P < w/2).
inline float combPeak(float w, int32_t P) {
    return (float)P * 2.0f >= w ? 1.0f : lean::fastSinCycles(0.5f * (float)P / w);
}

// How high the loop piles a pulse longer than the period, per unit of its area: at most sin(pi P / 2w) / L. The tube's
// inverted return takes that away: the loop's DC gain is 1 - 2 TUBE.
inline float pileUp(float w, float L, int32_t pick, float tube) {
    const float keep = 1.0f - 2.0f * tube;
    if (keep <= 0.0f) return 0.0f;
    const float p = (float)pick < w ? (float)pick : w;
    return keep * lean::fastSinCycles(0.25f * p / w) / L;
}

// Per unit of velocity: the larger of the comb peak (plus TUBE's return, where it overlaps the comb's copy) and the
// pile-up, so no pluck starts hotter than another. Out of line to save flash.
__attribute__((noinline)) float pulsePeak(float height, float w, float L, int32_t pick, float tube) {
    const float apart = fabsf((float)pick - 0.5f * L) / w;
    const float unit = height * combPeak(w, pick) * (1.0f + tube * (apart < 1.0f ? 1.0f - apart : 0.0f));
    const float piled = pileUp(w, L, pick, tube);
    return piled > unit ? piled : unit;
}

// D >= 2 samples.
Tap tapAt(float D, float mix, int points) {
    Tap t;
    t.d = (int32_t)D;
    if ((float)t.d < D) ++t.d;
    const float f = (float)t.d - D;   // from the point of age d toward the newer one
    if (points == 2) {
        t.c[0] = 0.0f;
        t.c[1] = mix * (1.0f - f);
        t.c[2] = mix * f;
        t.c[3] = 0.0f;
    } else {
        const float f2 = f * f, f3 = f2 * f;
        t.c[0] = mix * 0.5f * (-f3 + 2.0f * f2 - f);
        t.c[1] = mix * 0.5f * (3.0f * f3 - 5.0f * f2 + 2.0f);
        t.c[2] = mix * 0.5f * (-3.0f * f3 + 4.0f * f2 + f);
        t.c[3] = mix * 0.5f * (f3 - f2);
    }
    return t;
}

// The string's tap a period back (the loss filter adds the last sample), the tube's half a period with the sign
// flipped, which keeps the odd harmonics. Returns how many.
int tapsFor(const Patch& P, float L, Tap* out) {
    float t = P.tube;
    if (P.taps < 2) t = t < 0.5f ? 0.0f : 1.0f;
    int n = 0;
    if (t < 1.0f) out[n++] = tapAt(L - 1.0f, 1.0f - t, P.points);
    if (t > 0.0f) out[n++] = tapAt(0.5f * L - 1.0f, -t, P.points);
    return n;
}

// Seconds until the harmonics' summed envelope falls to 1e-3 of the peak. About 23,000 instructions: never in
// compile().
DBOY_COLD float tailFor(const Patch& P, float L, float w, int32_t pick, const Loop& lp) {
    const float f0 = 1.0f / L;
    const float unit = 1.57079633f / w * combPeak(w, pick);
    const float gain = kLevel / unit;
    float amp[kTailHarmonics + 1], rate[kTailHarmonics + 1];
    float sum = 0.0f;
    int n = 0;
    for (int k = 1; k <= kTailHarmonics + 1; ++k) {
        const float fk = f0 * (float)k;
        if (fk >= 0.5f) break;
        rate[n] = harmonicRate(P, lp, L, k);   // log2 a sample
        if (rate[n] == 0.0f) {
            amp[n++] = 0.0f;
            continue;
        }
        if (k <= kTailHarmonics) {
            amp[n] = gain * 2.0f * f0 * exciter::pulseGain(w, fk) * 2.0f *
                fabsf(lean::fastSinCycles(0.5f * fk * (float)pick));
            sum += amp[n];
        } else {
            amp[n] = kLevel - sum > 0.0f ? kLevel - sum : 0.0f;   // the higher harmonics
        }
        ++n;
    }
    if (n == 0) return 0.0f;
    const float target = 1e-3f * kLevel;
    float lo = 0.0f, hi = 30.0f * P.sr;
    for (int it = 0; it < kBisect; ++it) {
        const float t = 0.5f * (lo + hi);
        float e = 0.0f;
        for (int k = 0; k < n; ++k) e += amp[k] * lean::fastExp2(rate[k] * t);
        if (e > target) lo = t;
        else hi = t;
    }
    return lo * P.invSr;
}

int16_t asKnob(const int16_t* v, int i);

void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.line = static_cast<float*>(ctx.arena);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    amp::compile(v + ATTACK, P.sr, P.hand);
    P.baseHz = dsp::hzOfTune(v[TUNE]);
    P.decayS = (float)(v[DECAY] > 1 ? v[DECAY] : 1) * 0.001f;
    P.loss = lean::fclamp((float)v[DAMP] * 0.00025f, 0.0f, 0.25f);
    P.pos = lean::fclamp((float)v[POSITION] * 0.001f, 0.0f, 1.0f);
    P.tube = lean::fclamp((float)v[TUBE] * 0.001f, 0.0f, 1.0f);
    P.burstN = (float)(v[BURST] > 1 ? v[BURST] : 1) * 0.001f * P.sr;
    P.taps = 2;
    P.points = 4;
    exciter::compile({v[HARDNESS], v[NOISE], v[BURST], v[VEL_HARD], v[BOUNCE], v[RISE], v[SCATTER], v[NOISE_TONE]},
                     P.sr, P.ex);
    const float paw = lean::fclamp((float)v[LET_GO] * 0.001f, 0.0f, 1.0f);
    P.letGoS = paw > 0.0f ? kPawS * lean::fastExp2(kPawOct * (1.0f - paw)) : 0.0f;
    P.letGoLoss = kPawLoss * paw;
    P.boxed = v[WOOD] > 0;
    if (P.boxed) {
        // the bump makes a note under it louder
        const float much = (float)asKnob(v, WOOD) * 0.001f, trim = lean::fastExp2(-0.5f * much);
        // held: out of range its filters never settle
        P.box = wood::of(much, (float)asKnob(v, BOX) * 0.001f, P.invSr);
        P.box.bump.b0 *= trim;
        P.box.bump.b1 *= trim;
        P.box.bump.b2 *= trim;
    }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const bool sounding = v.active;
    if (!v.active) memset(&v, 0, sizeof v);   // a re-strike adds to the ringing string
    v.vel = dsp::velGain(ev.vel);
    v.hard = dsp::hardOf(ev.vel);
    v.pitchMul = ev.note >= 0 || ev.detune
        ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f))
        : 1.0f;
    v.lane = ev.lane;
    v.place = exciter::landing(ev.lane, ev.tick);
    v.let = 0;
    v.lv = dsp::Level{};   // reads at least the velocity until measured
    amp::start(v.hand, static_cast<const Patch*>(patch)->hand, sounding, ev.gate);
    v.active = 1;
    v.fresh = 1;   // only render() has the listens
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    v.let = 1;   // LET GO
    amp::release(v.hand);
}   // without either DECAY ends the hit

float level(const void* voice) {
    const Voice& v = *static_cast<const Voice*>(voice);
    return v.active ? v.lv.rising(v.hand.stage == amp::kRising, v.vel) : 0.0f;
}

inline bool sameTaps(const Tap* a, int na, const Tap* b, int nb) {
    if (na != nb) return false;
    for (int i = 0; i < na; ++i)
        if (a[i].d != b[i].d || memcmp(a[i].c, b[i].c, sizeof a[i].c) != 0) return false;
    return true;
}

// The next m samples of each stretch.
void lowerLine(Voice& v, float* line, uint32_t m) {
    uint32_t left = 0;
    for (auto& s : v.lower) {
        const uint32_t k = m < s.n ? m : s.n;
        for (uint32_t j = 0; j < k; ++j) line[(s.at + j) & kMask] *= v.lowTo;
        s.at += k;
        left |= s.n -= k;
    }
    v.lowering = left != 0;
}
// A period at once is too much for one block, so each read has a stretch, from its oldest point to the next read's,
// and lowerLine() goes ahead of all of them.
void lowerFrom(Voice& v, float* line, float to) {
    uint32_t age[2 * kMaxTaps] = {};
    int n = 0;
    const auto add = [&](const Tap* t, int nt) {
        for (int k = 0; k < nt; ++k) {
            uint32_t a = (uint32_t)t[k].d + 1u;
            if (a > v.hist) a = v.hist;
            int i = n++;
            for (; i > 0 && age[i - 1] < a; --i) age[i] = age[i - 1];
            age[i] = a;
        }
    };
    add(v.tap, v.nt);
    if (v.fade > 0) add(v.old, v.ont);
    for (int i = 0; i < 2 * kMaxTaps; ++i) {
        v.lower[i].at = v.w - age[i];
        v.lower[i].n = age[i] - (i + 1 < 2 * kMaxTaps ? age[i + 1] : 0u);
    }
    v.lowTo = to;
    lowerLine(v, line, kPoints - 1);
}

// Reads the listens, once a hit.
void strike(Voice& v, const Patch& P, const ModIn& mod) {
    const float decayS = P.decayS * lean::fastExp2(2.0f * mod.listen[0]);
    const float pos = lean::fclamp(P.pos + mod.listen[1] + P.ex.scatter * v.place, 0.0f, 1.0f);
    const float L = periodOf(P.baseHz * v.pitchMul * lean::fastExp2(mod.listen[3]) * P.invSr);
    exciter::strike(v.a, P.ex, v.hard, mod.listen[2], mod.listen[4], v.lane);
    if (P.ex.rise > 0.0f) exciter::rub(v.a, P.ex, L, decayS);
    v.b = v.a;
    v.pickWait = pickOf(pos, L);
    // Pulse and burst give way together, so full NOISE peaks no hotter than a pluck.
    const float yield = 1.0f - kNoiseYield * P.ex.noise * (1.0f / exciter::kNoiseGain);   // the knob squared, 0..1
    // A harder pluck is narrower and carries less at one peak: without this accents lose half their loudness.
    const float even = sqrtf(exciter::strikeWidth(P.ex, dsp::hardOf(100.0f), mod.listen[2], P.sr) * v.a.invW);
    const float key = lean::fastExp2(keyGain(lean::fastLog2(v.pitchMul) + mod.listen[3]));
    v.gp = v.vel * even * key * kLevel * yield / pulsePeak(v.a.height, v.a.w, L, v.pickWait, P.tube);
    // White noise has a variance of 1/3. A burst longer than a period builds up in the loop, so it is turned down.
    const float lpA = v.a.lpA > 1e-6f ? v.a.lpA : 1e-6f;
    const float rms = exciter::kNoiseGain *
        sqrtf(lpA / (3.0f * (2.0f - lpA)) * (P.ex.thin > 0.0f ? exciter::thinned(P.ex.thin, lpA) : 1.0f));
    const float burstLen = P.burstN * (1.0f / 13.8f);   // its energy's length
    v.gn = v.vel * key * yield * kNoiseLevel / rms * (burstLen > L ? sqrtf(L / burstLen) : 1.0f);
    v.exciting = 1;
    Tap t[kMaxTaps];
    const int nt = tapsFor(P, L, t);
    if (v.lowering) lowerLine(v, P.line, kLine);   // two hits within a period
    if (v.hist > 0 && !sameTaps(t, nt, v.tap, v.nt)) {   // a new pitch on a ringing string
        memcpy(v.old, v.tap, sizeof v.old);
        v.ont = v.nt;
        v.fade = kFade;
    }
    memcpy(v.tap, t, sizeof t);
    v.nt = (uint8_t)nt;
    if (v.hand.was < 1.0f) {   // a note its envelope had brought down stays there under the new one
        lowerFrom(v, P.line, v.hand.was);
        for (float* const s : {&v.r1, &v.r2, &v.s1, &v.s2, &v.top}) *s *= v.hand.was;
        v.hand.was = 1.0f;
    }
    v.points = P.points;
    const Loop lp = loopFor(P, L, decayS, P.loss);
    v.k0 = lp.g * lp.loss;
    v.k1 = lp.g * (1.0f - 2.0f * lp.loss);
    const Loop held =
        P.letGoS > 0.0f && P.letGoS < decayS ? loopFor(P, L, P.letGoS, fminf(P.loss + P.letGoLoss, 0.25f)) : lp;
    v.let0 = held.g * held.loss;
    v.let1 = held.g * (1.0f - 2.0f * held.loss);
    v.period = (int32_t)L + 1;
    v.quiet = 0;
    v.slow = 1;   // until the next control block decides: a hit can land inside one
    if (v.ctl == 0) v.ctl = kCtl;
}

// Reads the settled loop, one new point a sample. `at`: the newest point, always written already (the shortest loop is
// longer than the points).
template <int kPoints>
struct Slide {
    float p0, p1, p2;
    const float c0, c1, c2, c3;
    uint32_t at;
    Slide(const float* line, const Tap& t, uint32_t w)
        : c0(t.c[0]), c1(t.c[1]), c2(t.c[2]), c3(t.c[3]), at((w - (uint32_t)t.d + (kPoints == 4 ? 2u : 1u)) & kMask) {
        p0 = kPoints == 4 ? line[(at - 3u) & kMask] : 0.0f;
        p1 = kPoints == 4 ? line[(at - 2u) & kMask] : 0.0f;
        p2 = line[(at - 1u) & kMask];
    }
    inline float read(const float* q) {
        const float p = *q;
        const float r = kPoints == 4 ? c0 * p0 + c1 * p1 + c2 * p2 + c3 * p : c1 * p2 + c2 * p;
        if (kPoints == 4) {
            p0 = p1;
            p1 = p2;
        }
        p2 = p;
        return r;
    }
};
// A point older than the voice's life reads 0.
inline float readChecked(const float* line, const Tap& t, uint32_t w, uint32_t hist) {
    float r = 0.0f;
    for (int j = 0; j < kPoints; ++j) {
        const uint32_t age = (uint32_t)t.d + 1u - (uint32_t)j;
        if (age <= hist) r += t.c[j] * line[(w - age) & kMask];
    }
    return r;
}

// x null: no excitation. Adds into y.
template <int kTaps, int kPoints>
void loop(Voice& v, float* line, const float* x, float* y, int m, float& peak) {
    const float k0 = v.k0, k1 = v.k1;
    float r1 = v.r1, r2 = v.r2, pk = peak;
    uint32_t w = v.w;
    Slide<kPoints> t0(line, v.tap[0], w), t1(line, v.tap[kTaps > 1 ? 1 : 0], w);
    for (int j = 0; j < m;) {
        // up to the next wrap: plain pointers
        const uint32_t to = w & kMask, last = to > t0.at ? to : t0.at, end = kTaps > 1 && t1.at > last ? t1.at : last;
        const int room = (int)(kMask + 1u - end), run = m - j < room ? m - j : room;
        const float *q0 = line + t0.at, *q1 = line + t1.at;
        float* out = line + to;
        for (const int stop = j + run; j < stop; ++j) {
            float r = t0.read(q0++);
            if (kTaps > 1) r += t1.read(q1++);
            const float yj = (((x ? x[j] : 0.0f) + (k0 * (r + r2) + k1 * r1)) + kFlush) - kFlush;
            r2 = r1;
            r1 = r;
            *out++ = yj;
            y[j] += yj;
            pk = fmaxf(pk, fabsf(yj));
        }
        w += (uint32_t)run;
        t0.at = (t0.at + (uint32_t)run) & kMask;
        t1.at = (t1.at + (uint32_t)run) & kMask;
    }
    v.r1 = r1;
    v.r2 = r2;
    v.w = w;
    peak = pk;
}

// With readChecked and the crossfade: a hit's first period, and 1.5 ms after a new pitch.
void loopSlow(Voice& v, float* line, const float* x, float* y, int m, float& peak) {
    float r1 = v.r1, r2 = v.r2, pk = peak;
    uint32_t w = v.w, hist = v.hist;
    for (int j = 0; j < m; ++j) {
        float r = 0.0f;
        for (int k = 0; k < v.nt; ++k) r += readChecked(line, v.tap[k], w, hist);
        if (v.fade > 0) {
            float ro = 0.0f;
            for (int k = 0; k < v.ont; ++k) ro += readChecked(line, v.old[k], w, hist);
            const float a = (float)v.fade * (1.0f / (float)kFade);
            r += a * (ro - r);
            --v.fade;
        }
        const float yj = (((x ? x[j] : 0.0f) + (v.k0 * (r + r2) + v.k1 * r1)) + kFlush) - kFlush;
        r2 = r1;
        r1 = r;
        line[w & kMask] = yj;
        ++w;
        if (hist < (uint32_t)kLine) ++hist;
        y[j] += yj;
        pk = fmaxf(pk, fabsf(yj));
    }
    v.r1 = r1;
    v.r2 = r2;
    v.w = w;
    v.hist = hist;
    peak = pk;
}

// In place.
void box(Voice& v, const wood::Wood& b, float* y, int m) {
    const wood::Biquad q = b.bump;
    float s1 = v.s1, s2 = v.s2, top = v.top;
    for (int j = 0; j < m; ++j) {
        const float in = y[j], o = dsp::mulAdd(q.b0, in, s1);
        s1 = dsp::mulAdd(q.b1, in, s2) - q.a1 * o;
        s2 = q.b2 * in - q.a2 * o;
        top += (o - top) * b.topK;
        y[j] = top;
    }
    v.s1 = s1;
    v.s2 = s2;
    v.top = top;
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float*, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (!P.line) {
            memset(&v, 0, sizeof v);
            continue;
        }
        if (v.fresh) {
            v.fresh = 0;
            strike(v, P, mod);
        }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on this grid, so segment sizes never move a sample
                if (v.exciting && !exciter::active(v.a) && v.pickWait == 0 && !exciter::active(v.b)) v.exciting = 0;
                // the line holds nothing louder
                v.quiet = v.blockPeak < kIdle && !v.exciting ? v.quiet + kCtl : 0;
                v.blockPeak = 0.0f;
                if (v.quiet > v.period && v.fade == 0) {
                    v.active = 0;
                    break;
                }
                uint32_t need = 0;
                for (int k = 0; k < v.nt; ++k)
                    if ((uint32_t)v.tap[k].d + 1u > need) need = (uint32_t)v.tap[k].d + 1u;
                if (v.let) {
                    v.k0 += kPawLands * (v.let0 - v.k0);
                    v.k1 += kPawLands * (v.let1 - v.k1);
                }
                v.slow = v.hist < need || v.fade > 0;
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float x[kCtl], xb[kCtl], y[kCtl];
            for (int j = 0; j < m; ++j) y[j] = 0.0f;
            const float* in = nullptr;
            if (v.exciting) {   // ends on the control grid (above), for the same reason
                exciter::fill(v.a, P.ex, v.gp, x, m, v.gn);
                if (v.pickWait >= m) {
                    v.pickWait -= m;
                } else {
                    const int s = v.pickWait;
                    v.pickWait = 0;
                    if (exciter::fill(v.b, P.ex, v.gp, xb, m - s, v.gn))
                        for (int j = s; j < m; ++j) x[j] -= xb[j - s];
                }
                in = x;
            }
            float pk = 0.0f;
            if (v.lowering) lowerLine(v, P.line, (uint32_t)m);
            if (v.slow) loopSlow(v, P.line, in, y, m, pk);
            else {
                if (v.nt > 1) {
                    if (v.points == 4) loop<2, 4>(v, P.line, in, y, m, pk);
                    else loop<2, 2>(v, P.line, in, y, m, pk);
                } else {
                    if (v.points == 4) loop<1, 4>(v, P.line, in, y, m, pk);
                    else loop<1, 2>(v, P.line, in, y, m, pk);
                }
                v.hist = v.hist + (uint32_t)m < (uint32_t)kLine ? v.hist + (uint32_t)m : (uint32_t)kLine;
            }
            if (pk > v.blockPeak) v.blockPeak = pk;
            if (P.boxed) box(v, P.box, y, m);
            const bool over = amp::runs(v.hand, P.hand) && !amp::run(v.hand, P.hand, y, m);
            v.lv.add(lean::add(l + i, y, m), m);
            if (over) {
                v.active = 0;
                break;
            }
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice), re-struck every 16th (tests/qemu/costs.cpp).
DBOY_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool two = P.taps > 1 && P.tube > 0.0f && P.tube < 1.0f;
    const float burst = P.ex.noise > 0.0f ? lean::fclamp(P.burstN * P.invSr * 25.0f, 0.0f, 1.0f) : 0.0f;
    return amp::cost(P.hand) + 0.32f + (two ? 0.15f : 0.0f) + (P.points == 4 ? 0.06f : 0.0f) +
        (P.ex.rise > 0.0f ? 0.2f : 0.375f * burst) + (P.ex.bounce > 0.0f ? 0.1f : 0.0f) + (P.boxed ? 0.11f : 0.0f);
}

// Rung 0: one tap. Rung 1: linear reads. Both from the next hit on.
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    if (mask & 1u) P.taps = 1;
    if (mask & 2u) P.points = 2;
}

DBOY_COLD float tail(const void* patch) {   // at velocity 127, note 60, no listens
    const Patch& P = *static_cast<const Patch*>(patch);
    const float L = periodOf(P.baseHz * P.invSr), w = exciter::widthOf(P.ex.hardness, P.sr);
    return amp::tail(
        P.hand,
        exciter::lasts(P.ex, tailFor(P, L, w < 1.0f ? 1.0f : w, pickOf(P.pos, L), loopFor(P, L, P.decayS, P.loss))));
}

void init(void* arena, const HitCtx&) {
    if (arena) memset(arena, 0, kArenaBytes);   // only for a readable dump: a voice reads only what it wrote
}

using core::Display;
constexpr uint8_t kLv = core::kLive;
constexpr ParamDef kParamDefs[kParams] = {
    {"HARDNESS", 0, 1000, 600, Display::Permille, kLv, nullptr},
    {"NOISE", 0, 1000, 100, Display::Permille, kLv | kLowCoarse, nullptr},
    {"BURST", 1, 500, 8, Display::Ms, kLv, nullptr},
    {"VEL HARD", 0, 1000, 300, Display::Permille, 0, nullptr},
    {"TUNE", 240, 1080, 570, Display::Pitch, kLv, nullptr},
    {"DECAY", 20, 10000, 1500, Display::Ms, kLv, nullptr},
    {"DAMP", 0, 1000, 500, Display::Permille, kLv | kLowFine, nullptr},
    {"POSITION", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"TUBE", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},
    {"BOUNCE", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"RISE", 0, 1000, 0, Display::Ms, kLv, nullptr},
    {"SCATTER", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"NOISE TONE", -1000, 1000, 0, Display::Bipolar, kLv, nullptr},
    {"LET GO", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"WOOD", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"BOX", 0, 1000, 400, Display::Permille, kLv, nullptr},
    amp::attackDef(),
    amp::decayDef("AMP DECAY"),
    amp::sustainDef(),
    amp::releaseDef(),
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {HARDNESS, NOISE, BURST, NOISE_TONE, BOUNCE, RISE, SCATTER, VEL_HARD}},
    {"BODY", Group::Body, {TUNE, DECAY, DAMP, POSITION, TUBE, LET_GO, WOOD, BOX}},
    {"ENVELOPE", Group::Body, {kNoParam, kNoParam, kNoParam, kNoParam, ATTACK, AMP_DECAY, SUSTAIN, RELEASE}},
};

const char* needs(const int16_t* v, int p) {
    if (p >= ATTACK) return amp::needs(v + ATTACK, p - ATTACK);
    if (p == BOX) return v[WOOD] <= 0 ? "WOOD" : nullptr;
    return (p == BURST || p == NOISE_TONE) && v[NOISE] <= 0 ? "NOISE" : nullptr;
}
// Under its page's name it needs no prefix.
DBOY_COLD const char* nameNow(const int16_t*, int p) { return p == AMP_DECAY ? "DECAY" : nullptr; }

}   // namespace

// The kernel tests use these presets (tests/engines/test_string.cpp).
//              HARD NOISE BURST VELH | TUNE DECAY DAMP  POS  TUBE
const Preset kPresets[] = {
    {"PLUCK", {700, 80, 4, 300, 570, 1800, 450, 650, 0, 0, 0, 0, 0, 0, 0, 0, 0, 400, 1000, amp::kRings}},
    {"BASS", {320, 60, 6, 300, 400, 1400, 650, 500, 0, 0, 0, 0, 0, 0, 0, 0, 0, 400, 1000, amp::kRings}},
    {"PIPE", {550, 500, 40, 200, 600, 420, 350, 300, 1000, 0, 0, 0, 0, 0, 0, 0, 0, 400, 1000, amp::kRings}},
    {"MUTE", {480, 40, 4, 300, 520, 240, 900, 450, 0, 0, 0, 0, 0, 0, 0, 0, 0, 400, 1000, amp::kRings}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::String,
    "STRING",
    kParamDefs,
    kParams,
    kPages,
    (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch),
    sizeof(Voice),
    kArenaBytes,
    kOneObject | kMono | kDecaysHeld,
    {{"DECAY", kPerHit | kPerBar, {DECAY, kNoParam}, ListenLaw::Octaves, 2},
     {"POSITION", kPerHit | kPerBar, {POSITION, kNoParam}, ListenLaw::Add, 1000},
     {"HARDNESS", kPerHit | kPerBar, {HARDNESS, kNoParam}, ListenLaw::Add, 1000},
     {"TUNE", kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120},
     {"BOUNCE", kPerHit | kPerBar, {BOUNCE, kNoParam}, ListenLaw::Add, 1000}},
    init,
    compile,
    start,
    release,
    render,
    cost,
    shed,
    tail,
    level,
    presetRows(kPresets),
    needs,
    nameNow,
};

}   // namespace string
}   // namespace engines
