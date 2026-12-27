// The String engine (engines/String.h). Written natively from public techniques: the Karplus-Strong plucked-string loop and its digital-waveguide
// reading (Jaffe and Smith's extensions: the pick-position comb, a loss filter, fractional delay for tuning), a tube as the loop with an
// inverting reflection at half the length, the 4-point cubic Hermite (Catmull-Rom) interpolator, the lean voice's polynomials for every exp2 and
// sine. Rings' string model (MIT) was read for reference only.
#include "core/Cold.h"
#include "engines/String.h"

#include <math.h>
#include <string.h>

#include "engines/EngineDsp.h"
#include "engines/Exciter.h"
#include "engines/Wood.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace string {
namespace {

using lean::kCtl;                       // the idle check and the choice of loop move every kCtl samples
constexpr uint32_t kMask = kLine - 1;
static_assert((kLine & kMask) == 0, "the line wraps with a mask");
constexpr float kLevel = 0.5f;          // the pulse's peak into the loop at velocity 127: room for a pluck onto a ringing string
constexpr float kNoiseLevel = 0.25f;    // NOISE 1000: the burst's RMS into the loop, before the string builds it up
constexpr float kNoiseYield = 0.3f;     // NOISE 1000 takes this share off the excitation (3 dB): the pulse and the burst peak together
constexpr float kIdle = dsp::kTailEnd * kLevel;   // a period whose every sample is under this (-60 dB under kLevel, engines/EngineDsp.h) ends the hit
constexpr float kGMax = 0.99995f;       // the loop's gain per pass at most: DECAY's top on a high note is held under a self-oscillating loop
constexpr float kLog2Of1e3 = -9.96578428f;
constexpr float kMinPeriod = 8.0f;      // samples: the tube's tap, half a period back, still has its interpolator's four points behind it
constexpr float kMaxPeriod = (float)(kLine - 4);
constexpr int kFade = 64;               // samples (1.5 ms): a hit at a new pitch crossfades the loop's taps instead of jumping them
constexpr float kFlush = 1e-18f;        // (y + kFlush) - kFlush is y to 1e-25 and exactly 0 under it: the loss filter's smear of a pulse
                                        // shrinks by p each pass at its edges and would reach denormals there long before the hit ends
constexpr float kPawS = 0.04f, kPawOct = 5.5f, kPawLoss = 0.12f;   // LET GO 1000: a palm that stops the string in 40 ms, and takes its top first
constexpr float kPawLands = 0.25f;      // of the way there every control block: 3 ms, so the paw lands without a click
constexpr int kTailHarmonics = 12;      // harmonics the descriptor's tail weighs one by one (the rest decay together at the 13th's rate)

// One read of the line: four points at ages d+1, d, d-1, d-2 samples (the oldest first), each with its weight. The weights carry the
// fractional delay (Hermite or linear) and the tap's share of the loop (1 - TUBE for the string's, -TUBE for the tube's).
constexpr int kPoints = 4;    // the interpolator's points per read
constexpr int kMaxTaps = 2;   // the string's tap and the tube's
constexpr int kBisect = 40;   // the tail's bisection steps: 30 s halved 40 times is under a sample
struct Tap { int32_t d; float c[kPoints]; };

struct Patch {
    float* line;          // the lane's arena: kLine floats
    float baseHz, decayS, loss, tube, pos;   // loss: the loss filter's outer weight, 0..0.25; tube 0..1; pos 0..1 (middle to bridge)
    float sr, invSr, burstN;           // burstN: the noise burst's -60 dB length in samples
    float letGoS, letGoLoss;           // LET GO: the ring's -60 dB time once the note ends (0: it rings on), and what the paw adds to the loss
    wood::Wood box;                    // WOOD and BOX
    uint8_t boxed, taps, points;             // shed: 1 tap (the tube knob snaps to its nearer end), 2 points (linear reads)
    exciter::Patch ex;
};

// All-zero bytes are an idle voice: the pool zeroes a voice once when it binds it to a lane, and w = hist = 0 means no sample of the line is
// read before it is written in this voice's life (so the arena never needs clearing).
struct Voice {
    exciter::State a, b;  // the strike, and the same strike P samples late (subtracted: the pick-position comb)
    Tap tap[kMaxTaps], old[kMaxTaps];   // the loop's reads, and the ones it crossfades from after a hit at a new pitch
    float gp, gn;         // this hit's pulse and burst gains, velocity included
    float vel, hard, pitchMul, place;
    float let0, let1;     // k0 and k1 under the paw (LET GO), found at the hit: release() has no patch
    float s1, s2, top;    // the box
    float k0, k1;         // the loss filter's outer and centre weights times the loop gain
    float r1, r2;         // the loss filter's history
    uint32_t w, hist;     // the next sample's index; samples written in this voice's life (held at kLine)
    int32_t pickWait, period, quiet, fade, ctl;
    float blockPeak;      // the loudest sample of this control block so far
    dsp::Level lv;        // level() (W13 B)
    uint8_t nt, ont, lane, active, fresh, exciting, slow, let;
    uint8_t points;       // the reads this hit's taps were made for: a rung taken while it rings must not read Hermite weights as linear ones (over 1: the loop grows)
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "String patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "String voice over the cap");

// The loss filter's gain at f cycles per sample: p, 1 - 2p, p is linear phase (one sample of delay at every frequency) and 1 at DC.
inline float lossGain(float p, float f) { return 1.0f - 2.0f * p + 2.0f * p * lean::fastSinCycles(f + 0.25f); }

// The period in samples for a fundamental of f0 cycles per sample, held where the line and the interpolator allow.
inline float periodOf(float f0) {
    const float L = f0 > 1e-9f ? 1.0f / f0 : kMaxPeriod;
    return lean::fclamp(L, kMinPeriod, kMaxPeriod);
}

// The loop for a period L: its gain per pass and the loss filter's outer weight, so the fundamental rings to -60 dB in decayS seconds.
// At the fundamental the string's tap returns once a period and the tube's twice (each half-period pass through the loss filter and the
// gain), so with A the decay a period must give and u = A^-1/2: g H(f0) ((1 - t) u^2 + t u) = 1. A high note's fundamental sits up the
// loss filter's slope, so DAMP backs off there until the loop can still ring it as long as DECAY says (the gain stays under kGMax).
struct Loop { float g, loss; };
inline Loop loopFor(const Patch& P, float L, float decayS, float loss) {
    const float A = lean::fastExp2(kLog2Of1e3 * L * P.invSr / decayS);
    const float mix = (1.0f - P.tube) + P.tube * sqrtf(A);
    const float need = A / (kGMax * mix);   // the least H(f0) at which g stays under kGMax
    const float slope = 2.0f * (1.0f - lean::fastSinCycles(1.0f / L + 0.25f));   // H(f0) = 1 - p * slope
    if (slope > 1e-9f && 1.0f - loss * slope < need) loss = need < 1.0f ? (1.0f - need) / slope : 0.0f;
    const float g = A / (lossGain(loss, 1.0f / L) * mix);
    return {g < kGMax ? g : kGMax, loss};
}

// The decay per sample (log2) of harmonic k of a period L: the root u (the inverse square root of what a period keeps) of
// g H(fk) ((1 - t) u^2 + s t u) = 1, where s is +1 for an odd harmonic and -1 for an even one (the tube's tap meets it in phase). An even
// harmonic with no root has left its place (TUBE near 1000): it rings nowhere, so it counts as gone (returns 0, and amp 0 by the caller).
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

// The pick position's delay in samples (the middle is half a period, the bridge 4% of it).
inline int32_t pickOf(float pos, float L) {
    const int32_t k = (int32_t)(L * (0.5f - 0.46f * pos) + 0.5f);
    return k > 1 ? k : 1;
}

// The pulse's peak after the comb, per unit of the exciter's height: two half-sines of width w, P apart and opposite in sign, overlap when
// P < w/2 and peak at sin(pi P / w) of one.
inline float combPeak(float w, int32_t P) { return (float)P * 2.0f >= w ? 1.0f : lean::fastSinCycles(0.5f * (float)P / w); }

// What the loop piles a wide pulse up to (a soft exciter, a high note: the pulse outlasts the period), per unit of its area. The comb'd pulse
// x(t) - x(t - P) has no DC, but while it lasts the string's loop sums it once a period, and that running sum is the pulse's integral over
// the last P samples over the period: at most sin(pi P / 2w) / L for the unit-area half-sine (P under w). The tube's inverted half-period
// return takes the sum away: the loop's DC gain is 1 - 2 TUBE (#502). The pulse is weighed by the larger of this and its comb peak, so a
// pluck the loop piles up starts no hotter than one it does not.
inline float pileUp(float w, float L, int32_t pick, float tube) {
    const float keep = 1.0f - 2.0f * tube;
    if (keep <= 0.0f) return 0.0f;
    const float p = (float)pick < w ? (float)pick : w;
    return keep * lean::fastSinCycles(0.25f * p / w) / L;
}

// The struck pulse's peak in the loop, per unit of velocity: its comb peak (the tube's inverted return lands half a period on, on top of the
// comb's inverted copy when the pick is near the middle: TUBE more of the pulse, as much as the two overlap within a pulse width), or what
// the loop piles it up to, whichever is larger (#502). Once a hit, out of line: flash.
__attribute__((noinline)) float pulsePeak(float height, float w, float L, int32_t pick, float tube) {
    const float apart = fabsf((float)pick - 0.5f * L) / w;
    const float unit = height * combPeak(w, pick) * (1.0f + tube * (apart < 1.0f ? 1.0f - apart : 0.0f));
    const float piled = pileUp(w, L, pick, tube);
    return piled > unit ? piled : unit;
}

// A tap reading D samples back (D >= 2), weighted by mix.
Tap tapAt(float D, float mix, int points) {
    Tap t;
    t.d = (int32_t)D;
    if ((float)t.d < D) ++t.d;   // ceil
    const float f = (float)t.d - D;   // the read sits f past the point of age d, toward the newer one
    if (points == 2) {
        t.c[0] = 0.0f; t.c[1] = mix * (1.0f - f); t.c[2] = mix * f; t.c[3] = 0.0f;
    } else {
        const float f2 = f * f, f3 = f2 * f;
        t.c[0] = mix * 0.5f * (-f3 + 2.0f * f2 - f);
        t.c[1] = mix * 0.5f * (3.0f * f3 - 5.0f * f2 + 2.0f);
        t.c[2] = mix * 0.5f * (-3.0f * f3 + 4.0f * f2 + f);
        t.c[3] = mix * 0.5f * (f3 - f2);
    }
    return t;
}

// The loop's taps for a period L: the string's one period back (the loss filter adds the last sample), the tube's half a period back with
// the sign flipped (its round trip is the period, and the flip keeps the odd harmonics only). Returns how many.
int tapsFor(const Patch& P, float L, Tap* out) {
    float t = P.tube;
    if (P.taps < 2) t = t < 0.5f ? 0.0f : 1.0f;
    int n = 0;
    if (t < 1.0f) out[n++] = tapAt(L - 1.0f, 1.0f - t, P.points);
    if (t > 0.0f) out[n++] = tapAt(0.5f * L - 1.0f, -t, P.points);
    return n;
}

// The descriptor's tail for a hit of period L and pulse width w: the time the summed envelope of the harmonics (each at its own decay through
// the loss filter and, for the even ones, the tube's crossfade) falls to 1e-3 of the pulse's peak. Bisection, about 23,000 instructions: worked out when asked, never in compile().
DBOY_COLD float tailFor(const Patch& P, float L, float w, int32_t pick, const Loop& lp) {
    const float f0 = 1.0f / L;
    const float unit = 1.57079633f / w * combPeak(w, pick);   // the comb's peak for the exciter's unit-area pulse
    const float gain = kLevel / unit;
    float amp[kTailHarmonics + 1], rate[kTailHarmonics + 1];
    float sum = 0.0f;
    int n = 0;
    for (int k = 1; k <= kTailHarmonics + 1; ++k) {
        const float fk = f0 * (float)k;
        if (fk >= 0.5f) break;
        rate[n] = harmonicRate(P, lp, L, k);   // log2 per sample
        if (rate[n] == 0.0f) { amp[n++] = 0.0f; continue; }
        if (k <= kTailHarmonics) {
            amp[n] = gain * 2.0f * f0 * exciter::pulseGain(w, fk) * 2.0f * fabsf(lean::fastSinCycles(0.5f * fk * (float)pick));
            sum += amp[n];
        } else {
            amp[n] = kLevel - sum > 0.0f ? kLevel - sum : 0.0f;   // every higher harmonic, at the 13th's decay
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
        if (e > target) lo = t; else hi = t;
    }
    return lo * P.invSr;
}

int16_t asKnob(const int16_t* v, int i);   // v[i] as its knob could hold it (under the knobs, below)

void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.line = static_cast<float*>(ctx.arena);
    P.sr = ctx.sampleRate;
    P.invSr = 1.0f / P.sr;
    P.baseHz = dsp::hzOfTune(v[TUNE]);
    P.decayS = (float)(v[DECAY] > 1 ? v[DECAY] : 1) * 0.001f;
    P.loss = lean::fclamp((float)v[DAMP] * 0.00025f, 0.0f, 0.25f);
    P.pos = lean::fclamp((float)v[POSITION] * 0.001f, 0.0f, 1.0f);
    P.tube = lean::fclamp((float)v[TUBE] * 0.001f, 0.0f, 1.0f);
    P.burstN = (float)(v[BURST] > 1 ? v[BURST] : 1) * 0.001f * P.sr;
    P.taps = 2;
    P.points = 4;
    exciter::compile({v[HARDNESS], v[NOISE], v[BURST], v[VEL_HARD], v[BOUNCE], v[RISE], v[SCATTER], v[NOISE_TONE]}, P.sr, P.ex);
    const float paw = lean::fclamp((float)v[LET_GO] * 0.001f, 0.0f, 1.0f);
    P.letGoS = paw > 0.0f ? kPawS * lean::fastExp2(kPawOct * (1.0f - paw)) : 0.0f;
    P.letGoLoss = kPawLoss * paw;
    P.boxed = v[WOOD] > 0;
    if (P.boxed) {
        const float much = (float)asKnob(v, WOOD) * 0.001f, trim = lean::fastExp2(-0.5f * much);   // (3 dB: the bump makes a note under it louder)
        P.box = wood::of(much, (float)asKnob(v, BOX) * 0.001f, P.invSr);   // (held: outside their ranges its filters never settle)
        P.box.bump.b0 *= trim; P.box.bump.b1 *= trim; P.box.bump.b2 *= trim;
    }
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    (void)patch;
    if (!v.active) memset(&v, 0, sizeof v);   // a re-strike keeps the string ringing: the pluck adds to it as it is
    v.vel = dsp::velGain(ev.vel);
    v.hard = dsp::hardOf(ev.vel);
    v.pitchMul = ev.note >= 0 || ev.detune ? lean::fastExp2(((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f)) : 1.0f;   // detune: cents (design L22)
    v.lane = ev.lane;
    v.place = exciter::landing(ev.lane, ev.tick);
    v.let = 0;
    v.lv = dsp::Level{};   // a new pluck reads at least its velocity again until its level has been measured
    v.active = 1;
    v.fresh = 1;   // the loop waits for render(), which has the listens (every point is sampled per hit)
}

void release(void* voice) { static_cast<Voice*>(voice)->let = 1; }   // the paw comes down (LET GO); without it the loop's own decay ends the hit

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.value(v.vel) : 0.0f; }

inline bool sameTaps(const Tap* a, int na, const Tap* b, int nb) {
    if (na != nb) return false;
    for (int i = 0; i < na; ++i)
        if (a[i].d != b[i].d || memcmp(a[i].c, b[i].c, sizeof a[i].c) != 0) return false;
    return true;
}

// The hit's first render: the listens are read once, the exciter struck twice (the second copy waits out the pick delay), the loop set.
void strike(Voice& v, const Patch& P, const ModIn& mod) {
    const float decayS = P.decayS * lean::fastExp2(2.0f * mod.listen[0]);   // DECAY: x4 to /4
    const float pos = lean::fclamp(P.pos + mod.listen[1] + P.ex.scatter * v.place, 0.0f, 1.0f);      // POSITION: +-the whole range
    const float L = periodOf(P.baseHz * v.pitchMul * lean::fastExp2(mod.listen[3]) * P.invSr);   // TUNE: +-1 octave
    exciter::strike(v.a, P.ex, v.hard, mod.listen[2], mod.listen[4], v.lane);          // HARDNESS: +-the whole range
    if (P.ex.rise > 0.0f) exciter::rub(v.a, P.ex, L, decayS);
    v.b = v.a;
    v.pickWait = pickOf(pos, L);
    // NOISE's burst rides on the pulse: both give way as the burst comes up (the balance kept), so full NOISE peaks no hotter than a pluck (#502)
    const float yield = 1.0f - kNoiseYield * P.ex.noise * (1.0f / exciter::kNoiseGain);   // (the knob squared, 0..1)
    // A harder pluck is a narrower pulse, and at one peak a narrower pulse carries less: weighed by its width against a normal hit's, it is
    // brighter at the loudness its velocity asks for (at one peak, half of every accent was lost)
    const float even = sqrtf(exciter::strikeWidth(P.ex, dsp::hardOf(100.0f), mod.listen[2], P.sr) * v.a.invW);
    const float key = lean::fastExp2(keyGain(lean::fastLog2(v.pitchMul) + mod.listen[3]));
    v.gp = v.vel * even * key * kLevel * yield / pulsePeak(v.a.height, v.a.w, L, v.pickWait, P.tube);
    // the burst: NOISE 1000 is kNoiseLevel RMS after its low-pass (white noise in [-1, 1) has a variance of 1/3), less what a burst longer
    // than a period builds up in the loop
    const float lpA = v.a.lpA > 1e-6f ? v.a.lpA : 1e-6f;
    const float rms = exciter::kNoiseGain * sqrtf(lpA / (3.0f * (2.0f - lpA)) * (P.ex.thin > 0.0f ? exciter::thinned(P.ex.thin, lpA) : 1.0f));
    const float burstLen = P.burstN * (1.0f / 13.8f);   // the burst's energy length: -60 dB over burstN is a power time constant of burstN/13.8
    v.gn = v.vel * key * yield * kNoiseLevel / rms * (burstLen > L ? sqrtf(L / burstLen) : 1.0f);
    v.exciting = 1;
    // the loop
    Tap t[kMaxTaps];
    const int nt = tapsFor(P, L, t);
    if (v.hist > 0 && !sameTaps(t, nt, v.tap, v.nt)) {   // a new pitch on a ringing string: crossfade the reads
        memcpy(v.old, v.tap, sizeof v.old);
        v.ont = v.nt;
        v.fade = kFade;
    }
    memcpy(v.tap, t, sizeof t);
    v.nt = (uint8_t)nt;
    v.points = P.points;
    const Loop lp = loopFor(P, L, decayS, P.loss);
    v.k0 = lp.g * lp.loss;
    v.k1 = lp.g * (1.0f - 2.0f * lp.loss);
    const Loop held = P.letGoS > 0.0f && P.letGoS < decayS ? loopFor(P, L, P.letGoS, fminf(P.loss + P.letGoLoss, 0.25f)) : lp;
    v.let0 = held.g * held.loss;
    v.let1 = held.g * (1.0f - 2.0f * held.loss);
    v.period = (int32_t)L + 1;
    v.quiet = 0;
    v.slow = 1;   // until the next control block decides (a hit can land inside one)
    if (v.ctl == 0) v.ctl = kCtl;
}

// A tap's read in the settled loop. From one sample to the next its points move up the line by one, so the ones already read are kept and one is
// loaded: `at` is the newest point's place (never one not yet written: the shortest loop is longer than the points).
template <int kPoints>
struct Slide {
    float p0, p1, p2;
    const float c0, c1, c2, c3;
    uint32_t at;
    Slide(const float* line, const Tap& t, uint32_t w) : c0(t.c[0]), c1(t.c[1]), c2(t.c[2]), c3(t.c[3]), at((w - (uint32_t)t.d + (kPoints == 4 ? 2u : 1u)) & kMask) {
        p0 = kPoints == 4 ? line[(at - 3u) & kMask] : 0.0f;
        p1 = kPoints == 4 ? line[(at - 2u) & kMask] : 0.0f;
        p2 = line[(at - 1u) & kMask];
    }
    inline float read(const float* q) {
        const float p = *q;
        const float r = kPoints == 4 ? c0 * p0 + c1 * p1 + c2 * p2 + c3 * p : c1 * p2 + c2 * p;
        if (kPoints == 4) { p0 = p1; p1 = p2; }
        p2 = p;
        return r;
    }
};
// A read in the voice's first period, or of taps from before a new pitch: a point older than the voice's life reads 0.
inline float readChecked(const float* line, const Tap& t, uint32_t w, uint32_t hist) {
    float r = 0.0f;
    for (int j = 0; j < kPoints; ++j) {
        const uint32_t age = (uint32_t)t.d + 1u - (uint32_t)j;
        if (age <= hist) r += t.c[j] * line[(w - age) & kMask];
    }
    return r;
}

// m samples of the loop, added into y, with the excitation x (or none). The settled loop: taps and points fixed per instance.
template <int kTaps, int kPoints>
void loop(Voice& v, float* line, const float* x, float* y, int m, float& peak) {
    const float k0 = v.k0, k1 = v.k1;
    float r1 = v.r1, r2 = v.r2, pk = peak;
    uint32_t w = v.w;
    Slide<kPoints> t0(line, v.tap[0], w), t1(line, v.tap[kTaps > 1 ? 1 : 0], w);
    for (int j = 0; j < m;) {
        // as far as no place on the ring wraps: plain pointers
        const uint32_t to = w & kMask, last = to > t0.at ? to : t0.at, end = kTaps > 1 && t1.at > last ? t1.at : last;
        const int room = (int)(kMask + 1u - end), run = m - j < room ? m - j : room;
        const float *q0 = line + t0.at, *q1 = line + t1.at;
        float* out = line + to;
        for (const int stop = j + run; j < stop; ++j) {
            float r = t0.read(q0++);
            if (kTaps > 1) r += t1.read(q1++);
            const float yj = (((x ? x[j] : 0.0f) + (k0 * (r + r2) + k1 * r1)) + kFlush) - kFlush;
            r2 = r1; r1 = r;
            *out++ = yj;
            y[j] += yj;
            pk = fmaxf(pk, fabsf(yj));
        }
        w += (uint32_t)run; t0.at = (t0.at + (uint32_t)run) & kMask; t1.at = (t1.at + (uint32_t)run) & kMask;
    }
    v.r1 = r1; v.r2 = r2; v.w = w;
    peak = pk;
}

// The same loop, read with the voice's life checked and the crossfade from the old taps: the first period of a hit and 1.5 ms after a new pitch.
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
        r2 = r1; r1 = r;
        line[w & kMask] = yj;
        ++w;
        if (hist < (uint32_t)kLine) ++hist;
        y[j] += yj;
        pk = fmaxf(pk, fabsf(yj));
    }
    v.r1 = r1; v.r2 = r2; v.w = w; v.hist = hist;
    peak = pk;
}

// The string in its box (WOOD, BOX): m samples of y in place. Returns the loudest.
float box(Voice& v, const wood::Wood& b, float* y, int m) {
    const wood::Biquad q = b.bump;
    float s1 = v.s1, s2 = v.s2, top = v.top, pk = 0.0f;
    for (int j = 0; j < m; ++j) {
        const float in = y[j], o = dsp::mulAdd(q.b0, in, s1);
        s1 = dsp::mulAdd(q.b1, in, s2) - q.a1 * o;
        s2 = q.b2 * in - q.a2 * o;
        top += (o - top) * b.topK;
        y[j] = top;
        pk = fmaxf(pk, fabsf(top));
    }
    v.s1 = s1; v.s2 = s2; v.top = top;
    return pk;
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (!P.line) { memset(&v, 0, sizeof v); continue; }   // no arena: the host gave this lane none, so it stays silent
        if (v.fresh) { v.fresh = 0; strike(v, P, mod); }
        int i = 0;
        while (i < n) {
            if (v.ctl == 0) {   // on the control grid, so the segment sizes never move a sample
                if (v.exciting && !exciter::active(v.a) && v.pickWait == 0 && !exciter::active(v.b)) v.exciting = 0;
                v.quiet = v.blockPeak < kIdle && !v.exciting ? v.quiet + kCtl : 0;   // a whole period under kIdle: the line holds nothing louder
                v.blockPeak = 0.0f;
                if (v.quiet > v.period && v.fade == 0) { v.active = 0; break; }
                uint32_t need = 0;
                for (int k = 0; k < v.nt; ++k) if ((uint32_t)v.tap[k].d + 1u > need) need = (uint32_t)v.tap[k].d + 1u;
                if (v.let) { v.k0 += kPawLands * (v.let0 - v.k0); v.k1 += kPawLands * (v.let1 - v.k1); }
                v.slow = v.hist < need || v.fade > 0;
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            float x[kCtl], xb[kCtl], y[kCtl];
            for (int j = 0; j < m; ++j) y[j] = 0.0f;
            const float* in = nullptr;
            if (v.exciting) {   // ends on the control grid (above), so where a segment splits a block never moves a sample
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
            if (v.slow) loopSlow(v, P.line, in, y, m, pk);
            else {
                if (v.nt > 1) { if (v.points == 4) loop<2, 4>(v, P.line, in, y, m, pk); else loop<2, 2>(v, P.line, in, y, m, pk); }
                else { if (v.points == 4) loop<1, 4>(v, P.line, in, y, m, pk); else loop<1, 2>(v, P.line, in, y, m, pk); }
                v.hist = v.hist + (uint32_t)m < (uint32_t)kLine ? v.hist + (uint32_t)m : (uint32_t)kLine;
            }
            if (pk > v.blockPeak) v.blockPeak = pk;
            if (P.boxed) pk = box(v, P.box, y, m);
            v.lv.add(pk, m);
            for (int j = 0; j < m; ++j) l[i + j] += y[j];
            if (r) for (int j = 0; j < m; ++j) r[i + j] += y[j];   // a stereo caller gets the same signal (String is kMono)
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

// Voice units (1 u = one plain lean voice). Fitted to the M7's instructions (tests/qemu/costs.cpp), re-struck every 16th: the loop with one
// linear tap, the second tap, the Hermite reads, and the burst's share of the note, or the falls and the rise; then the box.
DBOY_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool two = P.taps > 1 && P.tube > 0.0f && P.tube < 1.0f;
    const float burst = P.ex.noise > 0.0f ? lean::fclamp(P.burstN * P.invSr * 25.0f, 0.0f, 1.0f) : 0.0f;   // 40 ms of it lasts a 16th with its tail
    return 0.32f + (two ? 0.15f : 0.0f) + (P.points == 4 ? 0.06f : 0.0f) + (P.ex.rise > 0.0f ? 0.2f : 0.375f * burst)
         + (P.ex.bounce > 0.0f ? 0.1f : 0.0f) + (P.boxed ? 0.11f : 0.0f);
}

// Rung 0: one tap (TUBE snaps to its nearer end). Rung 1: linear reads instead of Hermite. Both take hold at the next hit.
void shed(void* patch, uint16_t mask) {
    Patch& P = *static_cast<Patch*>(patch);
    if (mask & 1u) P.taps = 1;
    if (mask & 2u) P.points = 2;
}

DBOY_COLD float tail(const void* patch) {   // the falls and the rise too; the nominal hit's (velocity 127, note 60, no listens)
    const Patch& P = *static_cast<const Patch*>(patch);
    const float L = periodOf(P.baseHz * P.invSr), w = exciter::widthOf(P.ex.hardness, P.sr);
    return exciter::lasts(P.ex, tailFor(P, L, w < 1.0f ? 1.0f : w, pickOf(P.pos, L), loopFor(P, L, P.decayS, P.loss)));
}

void init(void* arena, const HitCtx&) {
    if (arena) memset(arena, 0, kArenaBytes);   // not needed for the sound (a voice reads only what it wrote); a clean arena reads better in a dump
}

using core::Display;
constexpr uint8_t kLv = core::kLive;   // a performance knob (core::kLive)
constexpr ParamDef kParamDefs[kParams] = {
    {"HARDNESS", 0, 1000, 600, Display::Permille, kLv, nullptr},   {"NOISE", 0, 1000, 100, Display::Permille, kLv | kLowCoarse, nullptr},
    {"BURST", 1, 500, 8, Display::Ms, kLv, nullptr},               {"VEL HARD", 0, 1000, 300, Display::Permille, 0, nullptr},
    {"TUNE", 240, 1080, 570, Display::Pitch, kLv, nullptr},        {"DECAY", 20, 10000, 1500, Display::Ms, kLv, nullptr},
    {"DAMP", 0, 1000, 500, Display::Permille, kLv | kLowFine, nullptr},       {"POSITION", 0, 1000, 500, Display::Permille, kLv, nullptr},
    {"TUBE", 0, 1000, 0, Display::Permille, kLv | kLowFine, nullptr},
    {"BOUNCE", 0, 1000, 0, Display::Permille, kLv, nullptr},       {"RISE", 0, 1000, 0, Display::Ms, kLv, nullptr},
    {"SCATTER", 0, 1000, 0, Display::Permille, kLv, nullptr},      {"NOISE TONE", -1000, 1000, 0, Display::Bipolar, kLv, nullptr},
    {"LET GO", 0, 1000, 0, Display::Permille, kLv, nullptr},
    {"WOOD", 0, 1000, 0, Display::Permille, kLv, nullptr},         {"BOX", 0, 1000, 400, Display::Permille, kLv, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"EXCITE", Group::Excite, {HARDNESS, NOISE, BURST, VEL_HARD, BOUNCE, RISE, SCATTER, NOISE_TONE}},
    {"BODY",   Group::Body,   {TUNE, DECAY, DAMP, POSITION, TUBE, LET_GO, WOOD, BOX}},
};

const char* needs(const int16_t* v, int p) {
    if (p == BOX) return v[WOOD] <= 0 ? "WOOD" : nullptr;
    return (p == BURST || p == NOISE_TONE) && v[NOISE] <= 0 ? "NOISE" : nullptr;
}

}  // namespace

// The presets the kernel bounds pin (tests/engines/test_string.cpp).
//              HARD NOISE BURST VELH | TUNE DECAY DAMP  POS  TUBE
const Preset kPresets[] = {
    {"PLUCK", {  700,   80,    4,  300,   570, 1800,  450, 650,    0}},
    {"BASS",  {  320,   60,    6,  300,   400, 1400,  650, 500,    0}},
    {"PIPE",  {  550,  500,   40,  200,   600,  420,  350, 300, 1000}},
    {"MUTE",  {  480,   40,    4,  300,   520,  240,  900, 450,    0}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::String, "STRING",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), kArenaBytes,
    kOneObject | kMono | kDecaysHeld,
    {{"DECAY", kPerHit | kPerBar, {DECAY, kNoParam}, ListenLaw::Octaves, 2},
     {"POSITION", kPerHit | kPerBar, {POSITION, kNoParam}, ListenLaw::Add, 1000},
     {"HARDNESS", kPerHit | kPerBar, {HARDNESS, kNoParam}, ListenLaw::Add, 1000},
     {"TUNE", kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120},
     {"BOUNCE", kPerHit | kPerBar, {BOUNCE, kNoParam}, ListenLaw::Add, 1000}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets), needs,
};

}  // namespace string
}  // namespace engines
