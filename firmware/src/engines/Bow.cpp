// The Bow engine (engines/Bow.h). Written natively from public techniques: the digital waveguide with a junction where it is driven (Smith), the
// bow's friction as a memoryless table (McIntyre, Schumacher and Woodhouse), the reed as a pressure-controlled reflection, the flute's jet as a
// saturating cubic; a one-pole at the end of the string for its losses, whose delay comes off the length so the pitch holds.
#include "engines/Bow.h"

#if DBOY_BOW

#include <math.h>
#include <string.h>

#include "core/Cold.h"
#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace bow {
namespace {

constexpr int kCtl = 32;                // samples: every coefficient moves once in so many, a block; the reads, the stroke and the gain slide between
constexpr uint32_t kMask = kNeck - 1, kBridgeMask = kBridge - 1;
static_assert((kNeck & kMask) == 0 && (kBridge & kBridgeMask) == 0 && kBridge % kCtl == 0 && kGuard == 2 * kCtl, "a control block never wraps, and the guard is the last two");
constexpr float kLongest = 0.96f * (float)(kNeck - kCtl - 4), kLongestBridge = 0.96f * (float)(kBridge - kCtl - 4);   // samples: the block being written and the read's four points fit behind it
constexpr float kShortest = 2.0f;       // samples: the newest of a read's four points is written by then
constexpr float kStill = 0.05f;          // samples: a line that changes by less in a control block is read as if it stood still
constexpr int kPuff = 4;                // samples from one value of the breath's noise to the next: a line between them
constexpr int kFracBits = 16;           // the lines' reading places: 16.16 samples
constexpr float kFrac = 65536.0f;
constexpr float kLog2Of1e3 = -9.96578428f;
constexpr float kTau = 6.28318531f;
constexpr float kIdle = dsp::kTailEnd;
constexpr float kLeast[kHands] = {0.25f, 0.7f, 0.9f};   // the hand never drives with less than this share: under it a note only fades, so its pitch and its tone
                                        // hold to the end (a pipe blown any more softly falls silent at once)
constexpr float kAgain = 0.3f;          // a new note on a moving string: the stroke starts over from here
constexpr float kSlowMs = 150.0f;       // an ATTACK this long leaves the string all its own time to begin
constexpr float kBrightOct = 4.2f;       // octaves BRIGHT moves the string's end
constexpr float kReedAir = 1.5f, kFluteAir = 4.0f;   // the breath that goes past the pipe and is heard as it is: inside it the pipe rings and hides it
constexpr float kPipePrime = 0.6f;
constexpr float kSlideMs = 3.0f;        // the least a pitch takes to its new place: a jump of the lines' reading places would click
constexpr int kLeave = 4;               // control blocks (3 ms): HAND turned under a note lets the old hand fade in these, then the new one begins on a string of its own
constexpr float kTurned = 0.7f;          // the bow taking over from a pipe finds this much of its string's motion: with no stroke to soften it, all of it would click
constexpr float kVibAfter = 0.25f, kVibIn = 0.5f;   // seconds: vibrato waits, then comes in
constexpr float kVibOct = 0.6f / 12.0f; // VIBRATO at 1000: octaves either way
constexpr float kGrabBow = 5.0f, kGrabPipe = 12.0f;  // periods a new note is helped to speak: hair that grips harder, a pipe that loses less

struct Biquad { float b0, b1, b2, a1, a2; };
struct Patch {
    float* line;                        // the neck's line in the lane's arena, past its guard; the bridge's is kNeck + kGuard on
    float sr, invSr, tune;              // tune: octaves from the note
    float press, velPress, place, air, vib, vibInc, glide, bright, brightUp;
    float attackN, decayK, releaseK, sus, tail;
    float ready;                        // how much of the string's motion a short attack finds there already
    float topK;                         // the wood's top: a one-pole
    Biquad wood;
    uint8_t hand;
};

struct Laid {                           // what a line held when the note began, laid down only as far as it is read (lay, below)
    int32_t lo, hi;                     // laid so far, in places before the note's first; hi 0: nothing yet
    float off, amp;                     // where in the turn the place before the first stands, and how far the string is out
};
struct Voice {                          // all-zero is idle
    float pitch, to;                    // octaves from A4: now, and where it slides to
    float vel, velNow, hard, env, attackLeft, age, vibPh;
    float lp, hiss, dcX, dcY;           // the string's end, the breath's low-pass, the flute's DC blocker
    float dA, dB, drive, gain;          // the lines' lengths, the bow's speed and the gain at the end of the last control block
    float hx, hy, w1, w2, top;          // what takes out all that lies under the note, and the wood
    float turn;                         // the note's cycles a sample at its start, for what was laid
    Laid laid[2];                       // count-ok: the bridge's line and the neck's
    uint32_t w, born, rng;              // the next sample's place, and the first one's
    int32_t age32;                      // samples since that, counted no further than the lines are long
    int32_t ctl;                        // samples of this control block still to hand out
    float out[kCtl];
    dsp::Level lv;
    uint8_t active, stage, oneShot, fresh, hand, leave;   // hand: the one that moves this string, so the lines hold what it put there; leave: blocks of its fade done
};
enum Stage : uint8_t { kDone, kAttack, kDecay, kRelease };
static_assert(kArenaBytes <= 8192, "Bow asks for no more SDRAM a lane than STRING does");
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "Bow patch over the cap");
static_assert(sizeof(Voice) <= (size_t)cap::kVoiceBytes, "Bow voice over the cap");

inline float unit(int16_t v) { return (float)v * 0.001f; }
inline float atanSmall(float x) {       // for |x| <= 1, to 1e-5
    const float x2 = x * x;
    return x * (0.9998660f + x2 * (-0.3302995f + x2 * (0.1801410f + x2 * (-0.0851330f + x2 * 0.0208351f))));
}

// 2^x, one copy of it: a control block asks a few times, and flash is short.
__attribute__((noinline)) float exp2(float x) { return lean::fastExp2(x); }

float perBlock(float ms, float sr) { return exp2(kLog2Of1e3 * (float)kCtl / ((ms > 1.0f ? ms : 1.0f) * 0.001f * sr)); }

// A bump of the wood round hz.
DBOY_COLD Biquad bump(float hz, float q, float db, float invSr) {
    const float a = exp2(db * (0.5f / 6.0206f)), p = hz * invSr;
    const float al = lean::fastSinCycles(p) / (2.0f * q), k = -2.0f * lean::fastSinCycles(p + 0.25f), n = 1.0f / (1.0f + al / a);
    return {(1.0f + al * a) * n, k * n, (1.0f - al * a) * n, k * n, (1.0f - al / a) * n};
}

// How loud each hand comes off the string, so one level fits the three.
constexpr float kHandGain[kHands] = {0.09f, 0.36f, 0.4f};

void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    const float sr = ctx.sampleRate;
    P.line = ctx.arena ? static_cast<float*>(ctx.arena) + kGuard : nullptr;
    P.sr = sr;
    P.invSr = 1.0f / sr;
    P.hand = (uint8_t)(v[HAND] < 0 ? 0 : v[HAND] >= kHands ? kHands - 1 : v[HAND]);
    P.press = unit(v[PRESS]);
    P.velPress = unit(v[VEL_PRESS]);
    P.place = unit(v[PLACE]);
    P.air = unit(v[AIR]);
    P.vib = kVibOct * unit(v[VIBRATO]);
    P.vibInc = (float)v[SPEED] * 0.01f * (float)kCtl * P.invSr;
    P.glide = 1.0f - perBlock((float)v[GLIDE] > 4.0f * kSlideMs ? (float)v[GLIDE] : 4.0f * kSlideMs, sr);
    P.tune = ((float)v[TUNE] * 0.1f + 60.0f - 69.0f) * (1.0f / 12.0f);
    P.bright = unit(v[BRIGHT]);
    P.brightUp = exp2(kBrightOct * P.bright);
    P.attackN = (float)v[ATTACK] * 0.001f * sr;
    P.ready = lean::fclamp(1.0f - (float)v[ATTACK] * (1.0f / kSlowMs), 0.0f, 1.0f);
    P.decayK = perBlock((float)v[DECAY], sr);
    P.releaseK = perBlock((float)v[RELEASE], sr);
    P.sus = unit(v[SUSTAIN]);
    P.tail = (float)(v[ATTACK] + v[DECAY]) * 0.001f;
    // the wood: a violin at SIZE 0, a double bass at 1000; the pipes have less of it
    const float body = unit(v[BODY]), size = exp2(0.15f - 1.6f * unit(v[SIZE]));
    P.wood = bump(230.0f * size, 2.0f, 9.0f * body, P.invSr);
    P.topK = 1.0f - exp2(-9.0647f * lean::fclamp(16000.0f * exp2(-2.2f * body) * P.invSr, 0.0f, 0.45f));   // 2 pi / ln 2
}

// Where the string is driven, of its length: from its bridge (the bow), near its middle (the reed), at its end (the flute).
float shareAt(uint8_t hand, float place) { return hand == kBow ? 0.1f + 0.13f * place : hand == kReed ? 0.37f + 0.12f * place : 0.0f; }
// The lowest note both lines have room for, cycles a sample.
float lowest(float share) {
    const float a = (1.0f - share) * (1.0f / kLongest), b = share * (1.0f / kLongestBridge);
    return a > b ? a : b;
}

// A note under the lowest that `hand` can play goes an octave up: in what it slides to, so a slide goes there in one line.
void fold(Voice& v, const Patch& P) {
    const float least = lowest(shareAt(P.hand, P.place));
    for (float cyc = 440.0f * exp2(v.to + P.tune) * P.invSr; cyc < least; cyc *= 2.0f) v.to += 1.0f;
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    Voice& v = *static_cast<Voice*>(voice);
    const Patch& P = *static_cast<const Patch*>(patch);
    const bool idle = !v.active;
    if (idle) {
        memset(&v, 0, sizeof v);
        v.rng = dsp::laneSeed(ev.lane, 0);
        v.fresh = 1;
        v.hand = P.hand;
    }
    v.to = ((float)(ev.note >= 0 ? ev.note - 60 : 0) + (float)ev.detune * 0.01f) * (1.0f / 12.0f);
    fold(v, P);
    v.vel = dsp::velGain(ev.vel);
    v.velNow = idle ? v.vel : v.velNow;
    v.pitch = idle ? v.to : v.pitch;
    v.hard = dsp::hardOf(ev.vel);
    v.age = 0.0f;
    if (v.env > kAgain) v.env = kAgain;
    v.attackLeft = P.attackN * (1.0f - v.env);
    v.oneShot = P.sus <= 0.0f || ev.gate == 0;   // gate 0: the engine decides, so a held patch rings as a one-shot
    v.stage = kAttack;
    v.active = 1;
    v.lv = dsp::Level{};
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (v.active && !v.oneShot && v.stage != kDone) v.stage = kRelease;
}

// The stroke at the end of the control block that starts now; false: over.
bool stroke(Voice& v, const Patch& P) {
    if (v.stage == kAttack) {
        if (P.attackN <= 0.0f) v.attackLeft = 0.0f;
        else if (v.env != 1.0f - v.attackLeft / P.attackN) v.attackLeft = P.attackN * (1.0f - v.env);   // (ATTACK turned under the note: on from where it is)
        v.attackLeft -= (float)kCtl;
        if (v.attackLeft <= 0.0f) { v.env = 1.0f; v.stage = kDecay; }
        else v.env = 1.0f - v.attackLeft / P.attackN;
        return true;
    }
    const float s = v.stage == kDecay && !v.oneShot ? P.sus : 0.0f;
    v.env = s + (v.env - s) * (v.stage == kDecay ? P.decayK : P.releaseK);
    return s > 0.0f || v.env >= kIdle;
}

// The start of a control block's reads, `back` places behind the writing one, as plain memory: into the guard, or a whole turn on.
inline const float* behind(const float* line, uint32_t mask, uint32_t at, int32_t back) { const int32_t i = (int32_t)(at & mask) - back; return line + (i < -kGuard ? i + (int32_t)mask + 1 : i); }

// A line read at a place that stands still: from one sample to the next its points move along by one, so one is loaded and three are kept.
struct Still {
    const float* p;
    float c0, c1, c2, c3, x0, x1, x2;
    Still(const float* line, uint32_t mask, uint32_t at, float, float to) {
        const int32_t whole = (int32_t)to + 1;      // the second of the four points is at or before the place
        const float f = (float)whole - to, half = 0.5f * f, f2 = f * f;
        c0 = half * (2.0f * f - f2 - 1.0f);
        c3 = half * (f2 - f);
        c1 = 1.0f + f2 * (1.5f * f - 2.5f);
        c2 = 1.0f - c0 - c1 - c3;
        p = behind(line, mask, at, whole + 1);
        x0 = p[0]; x1 = p[1]; x2 = p[2];
        p += 3;                                     // count-ok: past the three just read
    }
    inline float next() {
        const float x3 = *p++, y = c0 * x0 + c1 * x1 + c2 * x2 + c3 * x3;
        x0 = x1; x1 = x2; x2 = x3;
        return y;
    }
};

// A line's reading place, sliding from one length to another over a control block: a slide may cross half the line, so each read finds its own place.
struct Moving {
    const float* line;
    uint32_t mask, at, inc;                         // at: the newest of the four points, 16.16
    Moving(const float* l, uint32_t m, uint32_t w, float from, float to)
        : line(l), mask(m), at(((w + (uint32_t)kNeck + 1u) << kFracBits) - (uint32_t)(from * kFrac)), inc((uint32_t)(int32_t)(kFrac - (to - from) * (kFrac / (float)kCtl))) {}
    inline float next() {
        const float* q = line + (at >> kFracBits & mask);
        const float f = (float)(int32_t)(at & 0xFFFFu) * (1.0f / kFrac);
        at += inc;
        const float x0 = q[-3], x1 = q[-2], x2 = q[-1], x3 = q[0];   // (the guard is there for these)
        const float c = x2 - x0, d = x1 - x2, h = x3 - x0, half = 0.5f * f;   // the cubic (Catmull-Rom): the line between the middle two, and what bends it
        return (x1 - d * f) + (half * f - half) * ((h + 3.0f * d) * f - (c + 2.0f * d));
    }
};

// What a control block's loop needs besides the voice: the lines' starts, the place written now, their lengths then and now.
struct Run {
    float *bridge, *neck;
    uint32_t at;
    float fromA, dA, fromB, dB;
    float e, de, c, slope, air, press, bias, hold, r;
};

// The breath's noise, a value every kPuff samples and a line between them.
struct Hiss {
    Voice& v;
    float air, now, step;
    inline void puff() { const float to = air * dsp::white(v.rng); now = v.hiss; step = (to - now) * (1.0f / (float)kPuff); v.hiss = to; }
    inline float next() { now += step; return now; }
};

// The hair drags the string with it until the string pulls loose: the more slowly they move past each other, the harder it grips.
template <class R> void bowed(Voice& v, const Run& u, float* y) {
    R a(u.bridge, kBridgeMask, u.at, u.fromA, u.dA), b(u.neck, kMask, u.at, u.fromB, u.dB);
    float *wa = u.bridge + (u.at & kBridgeMask), *wb = u.neck + u.at, lp = v.lp, e = u.e;
    const float de = u.de, c = u.c, slope = u.slope;
    Hiss h{v, 0.5f * u.air, 0.0f, 0.0f};
    for (int k = 0; k < kCtl; k += kPuff) {
        h.puff();
        for (int j = 0; j < kPuff; ++j) {
            e += de;
            const float bridge = a.next(), neck = b.next();
            lp += (bridge - lp) * c;
            const float r1 = lp * -0.985f, r2 = neck * -0.995f;
            const float n = h.next(), dv = e + e * n - (r1 + r2);
            const float x = fabsf(dv) * slope + 0.75f, x2 = x * x;
            const float push = dv * fminf(1.0f / (x2 * x2), 1.0f);
            *wa++ = r2 + push;
            *wb++ = r1 + push;
            *y++ = bridge + n;
        }
    }
    v.lp = lp;
}

// The reed shuts as the breath outruns what comes back down the pipe.
template <class R> void reed(Voice& v, const Run& u, float* y) {
    R a(u.bridge, kBridgeMask, u.at, u.fromA, u.dA), b(u.neck, kMask, u.at, u.fromB, u.dB);
    float *wa = u.bridge + (u.at & kBridgeMask), *wb = u.neck + u.at, lp = v.lp, e = u.e * u.press;
    const float de = u.de * u.press, c = u.c, hold = u.hold;
    Hiss h{v, 0.5f * u.air, 0.0f, 0.0f};
    for (int k = 0; k < kCtl; k += kPuff) {
        h.puff();
        for (int j = 0; j < kPuff; ++j) {
            e += de;
            const float stub = a.next(), bore = b.next();
            lp += (bore - lp) * c;
            const float r1 = lp * -hold;
            const float n = h.next(), breath = e + e * n, mouth = r1 - stub, dp = breath - mouth;
            const float t = fminf(fmaxf(0.7f + 0.3f * dp, -1.0f), 1.0f);
            *wa++ = r1;
            *wb++ = breath - dp * t - r1;
            *y++ = mouth + kReedAir * n;
        }
    }
    v.lp = lp;
}

// The jet tips to one side of the edge and the other: a cubic that saturates, with its DC taken out.
template <class R> void flute(Voice& v, const Run& u, float* y) {
    R b(u.neck, kMask, u.at, u.fromB, u.dB);
    float *wb = u.neck + u.at, lp = v.lp, e = u.e, dx = v.dcX, dy = v.dcY;
    const float de = u.de, c = u.c, bias = u.bias, press = u.press, r = u.r;
    Hiss h{v, 0.5f * u.air, 0.0f, 0.0f};
    for (int k = 0; k < kCtl; k += kPuff) {
        h.puff();
        for (int j = 0; j < kPuff; ++j) {
            e += de;
            const float bore = b.next();
            lp += (bore - lp) * c;
            const float n = h.next(), x = fminf(fmaxf(e * (bias + press * lp + n), -1.0f), 1.0f);
            const float s = x - x * x * x * (1.0f / 3.0f);
            dy = (s - dx) + r * dy;
            dx = s;
            *wb++ = dy;
            *y++ = bore + kFluteAir * n;
        }
    }
    v.lp = lp; v.dcX = dx; v.dcY = dy;
}

template <class R> void play(Voice& v, const Run& u, uint8_t hand, float* y) {
    if (hand == kBow) bowed<R>(v, u, y);
    else if (hand == kReed) reed<R>(v, u, y);
    else flute<R>(v, u, y);
}

// A note from silence begins on a string that already moves as this hand moves it: left to itself a low one takes ten periods to speak. The bow's
// string is a corner that runs round it, a saw; a pipe's air goes nearer a sine. A control block lays what it is about to read and no more, a line's
// next 32 places: a low note's whole string at once cost an eighth of a block, and seven lanes that began together nearly all of one.
void lay(Voice& v, float* line, int32_t size, Laid& q, float from, float to, bool saw) {
    const int32_t hi = (int32_t)(from > to ? from : to) + 4 - v.age32;
    if (hi < 1) return;                 // it reads what the note itself wrote
    int32_t lo = (int32_t)(from < to ? from : to) - 4 - kCtl - v.age32;
    if (lo < 1) lo = 1;
    const auto put = [&](int32_t back, float x) {
        const int32_t i = (int32_t)((v.born - (uint32_t)back) & (uint32_t)(size - 1));
        line[i] = x;
        if (i >= size - kGuard) line[i - size] = x;
    };
    if (!q.hi) { q.hi = hi; q.lo = hi + 1; }
    while (q.hi < hi) put(++q.hi, 0.0f);   // slid to a longer string: nothing was there
    if (q.lo <= lo) return;
    float x = q.off - v.turn * (float)(q.lo - 1);
    x -= floorf(x + 0.5f);              // the turn, -0.5 to 0.5
    while (q.lo > lo) {
        put(--q.lo, saw ? x * q.amp : x * (0.5f - fabsf(x)) * q.amp);
        x += v.turn;
        if (x >= 0.5f) x -= 1.0f;
    }
}

// One control block into v.out; false: the note is over.
bool control(Voice& v, const Patch& P, const ModIn& mod) {
    if (!stroke(v, P)) return false;
    bool turned = false;
    if (v.hand == P.hand) v.leave = 0;
    else if (v.leave < kLeave) ++v.leave;
    else {                                  // the old hand is silent: what it left in the lines would throw a pipe out of all bounds
        fold(v, P);
        v.hand = P.hand; v.leave = 0; v.fresh = 1;
        v.lp = v.dcX = v.dcY = v.hiss = 0.0f;
        turned = true;
    }
    const uint8_t hand = v.hand;
    const float block = (float)kCtl * P.invSr;
    v.age += block;
    v.vibPh += P.vibInc;
    if (v.vibPh >= 1.0f) v.vibPh -= 1.0f;
    const float vibIn = lean::fclamp((v.age - kVibAfter) * (1.0f / kVibIn), 0.0f, 1.0f);
    v.pitch += (v.to - v.pitch) * P.glide;
    v.velNow += (v.vel - v.velNow) * 0.36f;
    const float oct = v.pitch + P.tune + mod.bend + mod.listen[3] + P.vib * vibIn * dsp::sinCycles(v.vibPh);
    float cyc = lean::fclamp(440.0f * exp2(oct) * P.invSr, 0.0002f, 0.08f);   // the note, cycles a sample
    const float press = lean::fclamp(P.press + P.velPress * (v.hard - 0.787f) + mod.listen[0], 0.0f, 1.0f);   // (0.787: a normal hit)
    const float place = lean::fclamp(P.place + mod.listen[1], 0.0f, 1.0f), bright = lean::fclamp(P.bright + mod.listen[2], 0.0f, 1.0f);
    const bool pipe = hand != kBow;
    const float share = shareAt(hand, place), least = lowest(share);
    if (cyc < least) cyc = least;   // bent or turned to under the lowest: it stops there
    const float wn = kTau * cyc;
    // the end that swallows brightness: a one-pole, its delay at this pitch taken off the length
    const float up = mod.listen[2] == 0.0f ? P.brightUp : exp2(kBrightOct * bright);
    const float cut = hand == kFlute ? cyc * (1.2f + 4.0f * bright) : 900.0f * P.invSr * up + 3.0f * cyc;
    Run u;
    const float wc = kTau * (cut < 0.4f ? cut : 0.4f), w2 = wn * wn;
    u.c = wc / (1.0f + wc * (0.5f + wc * (1.0f / 12.0f)));          // 1 - e^-wc, to a hundredth
    const float keep = 1.0f - u.c, sn = wn * (1.0f - w2 * (1.0f / 6.0f)), cs = 1.0f - 0.5f * w2 * (1.0f - w2 * (1.0f / 12.0f));   // (wn is under a half)
    const float late = atanSmall(keep * sn / (1.0f - keep * cs)) / wn;
    const float grab = lean::fclamp(1.0f - v.age * P.sr * cyc / (pipe ? kGrabPipe : kGrabBow), 0.0f, 1.0f) * (v.stage == kRelease ? 0.0f : 1.0f);
    float T = 1.0f / cyc - late;
    u.air = u.press = u.bias = u.hold = u.slope = u.r = 0.0f;
    switch (hand) {
        case kBow: {
            const float s0 = 0.42f * (1.0f - press * (0.6565f - 0.1575f * press)) * (0.35f + 0.65f * (share < 0.16f ? share * 6.25f : 1.0f));   // 2^-press
            u.slope = s0 + (0.12f - s0) * grab;
            u.air = 0.5f * P.air;
            break;
        }
        case kReed:
            u.press = (0.62f + 0.33f * press) * (1.0f + 0.2f * grab);
            u.air = 0.6f * P.air + 0.15f * grab;
            u.hold = 0.95f + 0.045f * grab;
            break;
        default: {
            const float bias = 0.55f * place;
            const float open = sqrtf(1.0f - 2.0f * keep * cs + keep * keep) / u.c;   // what the one-pole takes at the note, given back
            u.bias = bias;
            u.press = (1.2f + 0.8f * press) * (1.0f + 1.5f * grab) * open / (1.0f - bias * bias);
            u.air = 0.35f * P.air;
            u.r = 1.0f - 0.2f * wn;
            // the DC blocker's lead (0.1974: atan 0.2), and what the jet's own saturation adds to it: fitted over PRESS, PLACE and BRIGHT, to 14 cents
            const float soft = exp2(-4.33f * press);
            T += (1.13f - 0.805f * bright + 0.1f * press - 0.07f * place + soft * (0.38f * bright - 0.085f)) * 0.1974f / wn;
        }
    }
    float dA = T * share, dB = T - dA;
    if (dA < kShortest) dA = kShortest;
    if (dB < kShortest) dB = kShortest;
    // the bow moves as the stroke says, down to its least; from there the note fades
    float drive = v.env > kLeast[hand] ? v.env : kLeast[hand];
    if (v.stage == kAttack && drive < P.ready) drive = P.ready;
    const float gain = v.velNow * kHandGain[hand] * v.env / drive * (1.0f - (float)v.leave * (1.0f / (float)kLeave));
    if (v.fresh) {
        v.fresh = 0; v.dA = dA; v.dB = dB; v.drive = drive;
        const float ready = turned ? 1.0f : P.ready;   // (a note that sounds already waits for no ATTACK)
        const bool saw = hand == kBow;
        const float amp = ready <= 0.0f ? 0.0f : saw ? drive * (turned ? kTurned : 1.0f) / share : 8.0f * kPipePrime * ready;   // (the saw's 2, the parabola's 8)
        v.turn = 1.0f / (dA + dB); v.born = v.w; v.age32 = 0;
        v.laid[0] = {0, 0, saw ? 0.5f : 0.5f - v.turn * dB, saw ? amp : -amp};   // one line is behind the other by what lies between
        v.laid[1] = {0, 0, saw ? 0.5f - v.turn * dA : 0.5f, saw ? -amp : amp};
    }
    if (v.age32 < kNeck) {
        if (hand != kFlute) lay(v, P.line + kNeck + kGuard, kBridge, v.laid[0], v.dA, dA, hand == kBow);
        lay(v, P.line, kNeck, v.laid[1], v.dB, dB, hand == kBow);
        v.age32 += kCtl;
    }
    const uint32_t at = v.w & kMask;
    u.neck = P.line; u.bridge = P.line + kNeck + kGuard; u.at = at;
    u.fromA = v.dA; u.dA = dA; u.fromB = v.dB; u.dB = dB;
    u.e = v.drive; u.de = (drive - v.drive) * (1.0f / (float)kCtl);
    float* const y = v.out;
    if (fabsf(dA - v.dA) + fabsf(dB - v.dB) < kStill) play<Still>(v, u, hand, y); else play<Moving>(v, u, hand, y);
    if (at >= (uint32_t)(kNeck - kGuard)) memcpy(u.neck + (int32_t)at - kNeck, u.neck + at, kCtl * sizeof(float));
    if (const uint32_t k = at & kBridgeMask; k >= (uint32_t)(kBridge - kGuard)) memcpy(u.bridge + (int32_t)k - kBridge, u.bridge + k, kCtl * sizeof(float));
    v.w = (at + (uint32_t)kCtl) & kMask;
    v.dA = dA; v.dB = dB; v.drive = drive;
    // off the string: what lies under the note goes (friction and breath leave a rumble), then the wood
    const float h = 1.0f - 0.35f * wn, dg = (gain - v.gain) * (1.0f / (float)kCtl);
    const Biquad q = P.wood;
    float x1 = v.hx, hp = v.hy, g = v.gain, s1 = v.w1, s2 = v.w2, top = v.top;
    for (int j = 0; j < kCtl; ++j) {
        const float x = y[j];
        hp = (x - x1) + h * hp;
        x1 = x;
        g += dg;
        const float in = hp * g, o = q.b0 * in + s1;
        s1 = (q.b1 * in - q.a1 * o) + s2;
        s2 = q.b2 * in - q.a2 * o;
        top += (o - top) * P.topK;
        y[j] = top;
    }
    v.hx = x1; v.hy = hp; v.gain = gain; v.w1 = s1; v.w2 = s2; v.top = top;
    return true;
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active) continue;
        if (!P.line) { memset(&v, 0, sizeof v); continue; }   // no arena: the host gave this lane none, so it stays silent
        for (int i = 0; i < n;) {
            if (v.ctl == 0) {
                if (!control(v, P, mod)) { v.active = 0; break; }
                v.ctl = kCtl;
            }
            const int m = n - i < v.ctl ? n - i : v.ctl;
            const float* y = v.out + (kCtl - v.ctl);
            float pk = 0.0f;
            for (int j = 0; j < m; ++j) {
                pk = fmaxf(pk, fabsf(y[j]));
                l[i + j] += y[j];
            }
            if (r) for (int j = 0; j < m; ++j) r[i + j] += y[j];   // a stereo caller gets the same signal (Bow is kMono)
            v.lv.add(pk, m);
            v.ctl -= m;
            i += m;
        }
        if (!v.active) memset(&v, 0, sizeof v);
        else alive |= 1u << vi;
    }
    return alive;
}

float level(const void* voice) { const Voice& v = *static_cast<const Voice*>(voice); return v.active ? v.lv.rising(v.stage == kAttack, v.vel) : 0.0f; }

DBOY_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    return P.hand == kFlute ? 0.5f : 0.6f;
}

void shed(void*, uint16_t) {}           // nothing in it can go and leave the note

DBOY_COLD float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

void init(void*, const HitCtx&) {}      // a note lays what it reads

using core::Display;
constexpr uint8_t kLv = core::kLive;    // a performance knob
constexpr const char* kHandNames[] = {"BOW", "REED", "FLUTE", nullptr};
constexpr ParamDef kParamDefs[kParams] = {
    {"HAND", 0, kHands - 1, 0, Display::List, 0, kHandNames},          {"PRESS", 0, 1000, 450, Display::Permille, kLv, nullptr},
    {"PLACE", 0, 1000, 400, Display::Permille, kLv, nullptr},          {"AIR", 0, 1000, 150, Display::Permille, kLv, nullptr},
    {"VIBRATO", 0, 1000, 250, Display::Permille, kLv, nullptr},        {"SPEED", 50, 900, 520, Display::CentiHz, kLv, nullptr},
    {"GLIDE", 0, 2000, 0, Display::Ms, kLv, nullptr},                  {"VEL PRESS", 0, 1000, 300, Display::Permille, 0, nullptr},
    {"TUNE", -360, 240, 0, Display::Semis, kLv, nullptr},              {"BRIGHT", 0, 1000, 600, Display::Permille, kLv, nullptr},
    {"BODY", 0, 1000, 600, Display::Permille, kLv, nullptr},           {"SIZE", 0, 1000, 400, Display::Permille, kLv, nullptr},
    {"ATTACK", 0, 8000, 40, Display::Ms, kLv, nullptr},                {"DECAY", 5, 16000, 800, Display::Ms, kLv, nullptr},
    {"SUSTAIN", 0, 1000, 1000, Display::Permille, kLv | kLowFine, nullptr},   {"RELEASE", 5, 16000, 300, Display::Ms, 0, nullptr},
};
constexpr PageDef kPages[] = {
    {"HAND", Group::Excite, {HAND, PRESS, PLACE, AIR, VIBRATO, SPEED, GLIDE, VEL_PRESS}},
    {"BODY", Group::Body,   {TUNE, BRIGHT, BODY, SIZE, ATTACK, DECAY, SUSTAIN, RELEASE}},
};

}  // namespace

// The presets the kernel bounds pin (tests/engines/test_bow.cpp).
//              HAND PRES PLAC AIR  VIB  SPD  GLID VELP | TUNE BRI  BODY SIZE ATK  DEC  SUS  REL
const Preset kPresets[] = {
    {"CELLO", {  0,  450, 400, 150, 350, 520,   60, 300,  -120, 600, 700, 700,  70, 1500, 850, 260}},
    {"GROWL", {  0,  900,  80, 150,   0, 520,    0, 600,  -240, 800, 600, 900,   4,  320,   0,  90}},
    {"REED",  {  1,  450, 350, 200, 250, 520,   20, 400,     0, 550, 300, 100,  30,  900, 900, 120}},
    {"FLUTE", {  2,  250, 400, 550, 450, 520,    0, 300,   120, 350, 250,   0,  50, 1200, 900, 160}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Bow, "BOW",
    kParamDefs, kParams,
    kPages, (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch), sizeof(Voice), kArenaBytes,
    kOneObject | kMono | kBends,
    {{"PRESS", kSmooth | kPerHit | kPerBar, {PRESS, kNoParam}, ListenLaw::Add, 1000},
     {"PLACE", kSmooth | kPerHit | kPerBar, {PLACE, kNoParam}, ListenLaw::Add, 1000},
     {"BRIGHT", kSmooth | kPerHit | kPerBar, {BRIGHT, kNoParam}, ListenLaw::Add, 1000},
     {"TUNE", kSmooth | kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120}},
    init, compile, start, release, render, cost, shed, tail, level, presetRows(kPresets),
};

}  // namespace bow
}  // namespace engines

#endif
