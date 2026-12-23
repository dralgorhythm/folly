#include "gfx/PrismFace.h"

#include <math.h>
#include <string.h>

#include "app/Fmt.h"
#include "app/KnobTravel.h"
#include "audio/WaveBanks.h"
#include "engines/Prism.h"
#include "gfx/ArtPixel.h"
#include "gfx/Cast.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {

Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
uint32_t waveKey(uint32_t salt, const int16_t* v, int n, uint32_t more) {
    uint32_t h = 2166136261u ^ salt;
    auto add = [&](uint32_t x) { h = (h ^ x) * 16777619u; };
    for (int i = 0; i < n; ++i) add((uint16_t)v[i]);
    add(more);
    return h ? h : 1;
}

namespace {

namespace F = fonts;
namespace px = engines::prism;
using art::kPx;

constexpr uint32_t kInk = 0xf0e8d8, kDim = 0xc8bca8, kOff = 0x4f463c, kHot = 0xfff6e6;
constexpr uint32_t kTwo = 0x5cb8b0, kSubC = 0x9a87c8, kOne = 0x8496ac;   // OSC 2, the sub and what they are held against (osc 1, the sound before GRIT), wherever a PRISM page shows them
constexpr int kTop = 87, kH = 366, kBase = kTop + kH - 48;   // the picture's floor, over the footer line
constexpr int kFootY = kTop + kH - 35;                       // that line, clear of the side capsules
constexpr int kMid = kTop + 176, kAmp = 114;                // a wave's centre line and full swing
constexpr int kCols = kWaveCols;
constexpr float kRate = 48000.0f;

float u01(int v) { return (float)v * 0.001f; }
int driveSeen(const int16_t* v) { return app::travelSeen(px::kDesc.params[px::DRIVE], v[px::DRIVE]); }
int iround(float x) { return (int)floorf(x + 0.5f); }
float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
float cutHz(float oct) { return 20.0f * powf(2.0f, clampf(oct, 0.0f, 9.965784f)); }   // octaves over 20 Hz, held at 20 kHz

void line(Canvas& cv, int x, const char* s, uint32_t c, Align a = Align::Left) {   // the footer line
    cv.text(F::kDisplay600_16, x, kFootY, s, c, a);
}

// ---- the sound's wave, played by the engine itself: one voice, held, its filter open. Two cycles of the note fill the width.
constexpr int kLead = 960;          // samples played first: the DC blocker settles

enum Layer { kFull, kOsc, kTwoAlone, kSubAlone, kClean };

void play(const int16_t* v, Layer what, const audio::WaveBanks* banks, float gain, Wave& out) {
    int16_t e[px::kParams];
    memcpy(e, v, sizeof e);
    static constexpr struct { uint8_t param; int16_t value; } kBare[] = {   // the rest of the patch out of the way
        {px::CUTOFF, 1000}, {px::RESO, 0}, {px::FTYPE, px::kLp}, {px::FENV, 0}, {px::KEYTRK, 0}, {px::DRIVE, 0}, {px::VEL_CUT, 0},
        {px::F2_TYPE, 0}, {px::LOW_CUT, 0}, {px::HI_CUT, 0}, {px::ENV_TIMB, 0}, {px::VEL_TIMB, 0}, {px::LFO_DEPTH, 0},
        {px::ATTACK, 0}, {px::SUSTAIN, 1000}, {px::GAIN, 0}, {px::TUNE, 600}, {px::FINE, 0}};
    for (const auto& k : kBare) e[k.param] = k.value;
    if (what != kFull) { e[px::GRIT_MIX] = 0; e[px::CLIP] = 0; }
    if (what == kOsc || what == kTwoAlone) { e[px::O2_LEVEL] = 0; e[px::SUB] = 0; e[px::NOISE] = 0; e[px::OSC_LEVEL] = 0; }
    if (what == kTwoAlone) {   // OSC 2 is VA's wave, or a card bank's frame
        const bool bank = v[px::MODEL] != px::kVa && v[px::O2_BANK] >= 0;
        e[px::MODEL] = bank ? px::kWavetable : px::kVa;
        e[px::BANK] = v[px::O2_BANK];
        e[px::SHAPE] = v[px::O2_SHAPE] > 0 ? v[px::O2_SHAPE] : 0;
        e[px::TIMBRE] = bank ? e[px::SHAPE] : 0;
        e[px::MORPH] = 0;
        e[px::TUNE] = (int16_t)(600 + v[px::O2_TUNE]);
        e[px::FINE] = v[px::O2_FINE];
    }
    if (what == kSubAlone) { e[px::O2_LEVEL] = 0; e[px::NOISE] = 0; e[px::OSC_LEVEL] = -600; e[px::SUB] = 1000; }

    uint8_t *const patch = gPictureVoice.patch, *const voice = gPictureVoice.voice;
    memset(voice, 0, sizeof gPictureVoice.voice);
    const engines::HitCtx ctx{kRate, nullptr, nullptr, nullptr, banks};
    px::kDesc.compile(e, ctx, patch);
    core::NoteEvent ev{};
    ev.gate = 0xFFFF; ev.note = 62; ev.detune = 37; ev.vel = 127;   // 300 Hz: 160 samples a cycle, so a column a sample
    px::kDesc.start(voice, patch, ev, ctx);
    void* const voices[1] = {voice};
    engines::ModIn mod{};
    static float buf[kCols + 16];
    constexpr int kSeg = 16;   // the most render() takes
    float peak = 1e-4f;
    for (int at = -kLead; at < kCols; at += kSeg) {
        float seg[kSeg] = {};
        px::kDesc.render(voices, 1, patch, mod, seg, nullptr, kSeg);
        mod.t += kSeg;
        for (int i = 0; i < kSeg && at >= 0; ++i) {
            buf[at + i] = seg[i];
            if (at + i < kCols && fabsf(seg[i]) > peak) peak = fabsf(seg[i]);
        }
    }
    const float k = (peak > 1e-3f ? 127.0f / peak : 0.0f) * gain;
    const float sine = what == kTwoAlone && v[px::O2_SHAPE] < 0 && !(v[px::MODEL] != px::kVa && v[px::O2_BANK] >= 0) ? -u01(v[px::O2_SHAPE]) : 0.0f;
    for (int i = 0; i < kCols; ++i) {
        float y = clampf(buf[i] * k, -127.0f, 127.0f);
        if (sine > 0.0f) y += sine * (127.0f * gain * sinf(1.5707963f * y / (127.0f * gain)) - y);   // O2 SHAPE under 0: the triangle, rounded into the sine
        out.y[i] = (int8_t)iround(y);
    }
}

// Where the LFO has what it moves now, -1..1 of its whole reach, for `dest`; 0 while nothing sounds.
float lfoNow(const PrismFaceIn& in, int dest) {
    static_assert((int)px::kSine == (int)scenes::Lfo::Sine && (int)px::kTri == (int)scenes::Lfo::Tri && (int)px::kSaw == (int)scenes::Lfo::Saw && (int)px::kHold == (int)scenes::Lfo::Hold && (int)px::kSquare == (int)scenes::Lfo::Square);
    const int16_t* v = in.v;
    if (v[px::LFO_DEST] != dest || v[px::LFO_DEPTH] <= 0) return 0.0f;
    return u01(v[px::LFO_DEPTH]) * scenes::swung(in.moves, (scenes::Lfo)v[px::LFO_SHAPE], 0.01f * (float)v[px::LFO_RATE], v[px::LFO_FREE] ? &in.clockMs : nullptr);
}
// The filter's envelope, 1..0, as each note throws it: ENV and ENV>TIMBRE go by it.
float filterEnv(const PrismFaceIn& in) {
    const float d = (float)in.v[px::FDECAY];
    return in.playing ? scenes::ringing(in.moves, 200.0f, sqrtf(d * d + 250.0f * 250.0f) / scenes::kDb60) : 0.0f;
}

uint32_t keyOf(const PrismFaceIn& in, uint32_t page) { return waveKey(page, in.v, px::kParams, in.banks ? in.banks->gen() + 1 : 0); }

// The waves on show are on their way to those the knobs make: a knob's click (another MODEL, a finer RATE) melts one wave into the next, a third of
// what is left a picture. Another page's, and any that no hand is turning, are there at once.
Waves gTo;
uint8_t gMelts = 0;   // pictures left of it
bool stale(const PrismFaceIn& in, uint32_t key) {   // true: make gTo again
    constexpr uint32_t kTurnedMs = 1500;   // (a list knob's picture comes after the hand has rested: UiFrameState::late)
    if (gTo.key == key) return false;
    gTo.key = key;
    gMelts = in.turnMs < kTurnedMs ? 12 : 0;
    return true;
}
void melt(uint32_t page) {
    const bool melts = gWaves.key == page && gMelts > 0;
    if (gMelts) --gMelts;
    int8_t* const at = gWaves.a.y;
    const int8_t* const goal = gTo.a.y;
    static_assert(sizeof(Waves) == sizeof(uint32_t) + 3 * kCols + (sizeof(uint32_t) - 3 * kCols % sizeof(uint32_t)) % sizeof(uint32_t), "a, b and c lie side by side");   // count-ok: the three
    for (int i = 0; i < 3 * kCols; ++i) {   // count-ok: the three
        const int d = goal[i] - at[i];
        at[i] = (int8_t)(melts ? at[i] + (d + 2 * ((d > 0) - (d < 0))) / 3 : goal[i]);
    }
    gWaves.key = page;
}

// How hard the last note still sounds, 0..1: its attack, then its decay toward SUSTAIN (60 dB over DECAY), and out when it is over.
float level(const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float t = (float)in.ageMs, a = (float)v[px::ATTACK];
    if (t < a) return in.moves.heard * t / a;
    const float s = u01(v[px::SUSTAIN]);
    return in.moves.heard * (s + (1.0f - s) * expf(-6.9078f * (t - a) / (float)(v[px::DECAY] > 0 ? v[px::DECAY] : 1)));
}

void trace(Canvas& cv, const Wave& w, float amp, uint32_t c, int thickness) {
    int16_t* const ys = gColumns.a;
    for (int i = 0; i < kCols; ++i) {
        const int y = kMid - iround((float)w.y[i] * amp * (float)kAmp / 127.0f);
        for (int j = 0; j < kPx; ++j) ys[i * kPx + j] = (int16_t)y;
    }
    cv.curve(0, ys, kWidth, thickness, c);
}

// The wave swells with each note while the lane plays (it comes up over a tenth of a second and a new hit adds to the last, so it never jumps), breathes
// while the note is held, and stands at full size when it stops.
constexpr float kLeast = 0.7f;
float swellOf(const PrismFaceIn& in) {
    if (!in.playing) return 1.0f;
    const float d = (float)in.v[px::DECAY], s = u01(in.v[px::SUSTAIN]);
    const float x = in.moves.heard * (s + (1.0f - s) * scenes::ringing(in.moves, 100.0f, sqrtf(d * d + 250.0f * 250.0f) / scenes::kDb60));
    return kLeast + (1.0f - kLeast) * x + 0.05f * in.moves.heard * scenes::swaying(in.moves.runMs, 1100);
}
void struck(Canvas& cv, const Wave& w, const PrismFaceIn& in, float amp = 1.0f) {
    const int lit = in.playing ? iround(4.0f * scenes::struckFor((float)in.ageMs)) : 0;   // the hit's light, in fourths: long enough to see
    trace(cv, w, amp * swellOf(in), lit ? mix(in.acc, kHot, 255 * lit / 4) : in.acc, 4);
}

void legend(Canvas& cv, int& x, const char* name, uint32_t c) {
    cv.fill(x, kFootY + 4, 4 * kPx, 4 * kPx, c);
    x += 5 * kPx + 3;
    x += cv.text(F::kDisplay600_16, x, kFootY, name, kDim) + 24;
}

// ---- OSC as a scene: the sound's wave is the hem of the northern lights over a frozen bay (tools/art/north_ice.py), and its rays stand tallest where
// it is steep, so a bright sound burns high and a round one lies low and calm. OSC 2 is a second curtain behind it, the sub a wide low glow, NOISE the
// snow. The lights are a fox's doing: it runs across the ice with each note and its tail throws them up; between notes it sits and looks at them. A
// knob's turn runs through the whole curtain.
constexpr int kSkyMid = 236, kSkyAmp = 78, kIce = 402;
constexpr uint32_t kNight = 0x101a30, kIceDark = 0x16283a, kMidGreen = 0x38b48c, kHighViolet = 0x6a48b4;
int hemOf(const Wave& w, int col, float amp) { return kSkyMid - iround((float)w.y[col] * amp * (float)kSkyAmp / 127.0f); }
uint32_t scatter(int i) { return (uint32_t)(i * 7919 ^ i << 5) * 2654435761u >> 24; }   // 0..255, a column's own

// A curtain of rays standing on a hem, one an art pixel wide: `hem` and `tall` a row and a height for each of kCols, in bands[n] from the foot up.
struct Band { float to; uint32_t c, dark; };
void rays(Canvas& cv, const int16_t* hem, const int16_t* tall, const Band* bands, int n) {
    int16_t *const lo = gColumns.b, *const hi = gColumns.b + kCols;
    uint8_t* const pick = gColumns.pick;
    for (int i = 0; i < kCols; ++i) pick[i] = scatter(i / 2) & 1;
    float from = 0.0f;
    for (int b = 0; b < n; from = bands[b++].to) {
        for (int i = 0; i < kCols; ++i) {
            lo[i] = (int16_t)(hem[i] - art::snap(iround((float)tall[i] * bands[b].to)));
            hi[i] = (int16_t)(hem[i] - art::snap(iround((float)tall[i] * from)));
        }
        cv.columns(0, lo, hi, pick, kCols, bands[b].c, bands[b].dark, kPx);
    }
}
// What makes rays of heights: each its own, a wave across them from a knob's turn, and those round column `at`, where a note's light is, leap as
// far as it is `loud`.
void burn(int16_t* tall, const scenes::Turn& turn, int at, float loud) {
    const float gone = (float)turn.ms * 0.8f, crest = turn.way > 0 ? gone : (float)kCols - gone;   // the turn's wave, going the knob's way
    for (int i = 0; i < kCols; ++i) {
        float k = 0.72f + (float)scatter(i / 2) * 0.0022f;
        const float d = (float)(i - at) / 32.0f;
        if (loud > 0.0f && d > -1.0f && d < 1.0f) k += 0.9f * loud * (1.0f - d * d);
        const float e = ((float)i - crest) / 34.0f;
        if (turn.live() && e > -1.0f && e < 1.0f) k += 0.8f * (1.0f - e * e);
        tall[i] = (int16_t)iround((float)tall[i] * (k > 0.1f ? k : 0.1f));
    }
}
void curtain(Canvas& cv, const Wave& w, const Band* bands, int n, int least, int most, const scenes::Turn& turn, int at = -1000, float loud = 0.0f, int mid = kSkyMid, float amp = (float)kSkyAmp) {
    int16_t *const hem = gColumns.a, *const tall = gColumns.a + kCols;
    for (int i = 0; i < kCols; ++i) {
        const int a = i > 1 ? i - 2 : 0, b = i < kCols - 2 ? i + 2 : kCols - 1, steep = w.y[b] > w.y[a] ? w.y[b] - w.y[a] : w.y[a] - w.y[b];
        hem[i] = (int16_t)(mid - iround((float)w.y[i] * amp / 127.0f));
        tall[i] = (int16_t)(least + (steep * 3 < most ? steep * 3 : most));
    }
    constexpr int kEases = 5;   // px a column: a tall ray's neighbours come down from it by this
    for (int i = 1; i < kCols; ++i) if (tall[i] < tall[i - 1] - kEases) tall[i] = (int16_t)(tall[i - 1] - kEases);
    for (int i = kCols - 2; i >= 0; --i) if (tall[i] < tall[i + 1] - kEases) tall[i] = (int16_t)(tall[i + 1] - kEases);
    burn(tall, turn, at, loud);
    rays(cv, hem, tall, bands, n);
}
void lightsOf(uint32_t c, Band* b) {
    b[0] = {0.3f, mix(c, kHot, 225), mix(c, kNight, 215)};
    b[1] = {0.62f, mix(kMidGreen, kNight, 165), mix(kMidGreen, kNight, 110)};
    b[2] = {1.0f, mix(kHighViolet, kNight, 130), mix(kHighViolet, kNight, 80)};
}
void nightLightsOf(uint32_t c, Band* b) {   // on the pages behind the first, where the curve itself is the brightest thing
    lightsOf(c, b);
    b[0] = {0.3f, mix(c, kNight, 190), mix(c, kNight, 145)};
}
// The lights on such a page: they stand on its curve, `yOf` a screen column in [x0, x0 + w), a `share` of its height over `foot`.
template <class YOf> void lightsOn(Canvas& cv, uint32_t c, const scenes::Turn& turn, int x0, int w, int foot, float share, YOf yOf) {
    int16_t *const hem = gColumns.a, *const tall = gColumns.a + kCols;
    for (int i = 0; i < kCols; ++i) {
        const int x = i * kPx - x0;
        const bool in = x >= 0 && x < w;
        hem[i] = (int16_t)(in ? yOf(x) : foot);
        tall[i] = (int16_t)(in ? 12 + iround((float)(foot - hem[i]) * share) : 0);
    }
    burn(tall, turn, -1000, 0.0f);
    Band b[3];   // count-ok: the page's colour, green, violet
    nightLightsOf(c, b);
    rays(cv, hem, tall, b, 3);
}
constexpr Figure kRun = {8, 8, 40, 18}, kSit = {8, 32, 23, 16}, kLookUp = {36, 32, 23, 16};
constexpr int kGaits = 6, kGait = 44;   // a stride's drawings, and how far apart they lie on the sheet
// The fox in its gallop with its left side at x, `gone` px into its run: the legs go by the way made, so they never slide.
void gallop(Canvas& cv, const PrismFaceIn& in, int x, int gone, bool left, uint32_t lit) {
    constexpr int kReach = 38;   // px a drawing carries it: a stride is twice its length
    cv.figure(x, kIce + 6 - kRun.h * kPx, kRun.w, kRun.h, *in.cast, kRun.x + kGait * (gone / kReach % kGaits), kRun.y, in.acc, lit, left ? Canvas::kMirror : 0);
}
// The two cycles of `w` drawn `ratio` times as close, from the middle out: a pitch that bends.
void squeeze(Wave& w, float ratio) {
    const Wave was = w;
    for (int i = 0; i < kCols; ++i) {
        const int from = iround((float)(i - kCols / 2) * ratio) + kCols / 2;
        w.y[i] = was.y[(from + kCols) % kCols];
    }
}
void lightsFace(Canvas& cv, const PrismFaceIn& at0) {
    // the sound as it is this moment: the LFO and the envelope on the macros they reach, in steps too small to see
    int16_t v[px::kParams];
    memcpy(v, at0.v, sizeof v);
    auto push = [&](int param, float by) { v[param] = (int16_t)iround(clampf((float)(v[param] + iround(by * 125.0f) * 8), 0.0f, 1000.0f)); };
    push(px::TIMBRE, 0.5f * lfoNow(at0, px::kToTimbre) + u01(v[px::ENV_TIMB]) * filterEnv(at0));
    push(px::MORPH, 0.5f * lfoNow(at0, px::kToMorph));
    const int bend = iround(24.0f * lfoNow(at0, px::kToPitch));   // in twelfths of a semitone
    const float swell = 1.0f + 0.5f * lfoNow(at0, px::kToLevel);
    const bool stirred = v[px::LFO_DEPTH] > 0 && v[px::LFO_DEST] != px::kToCutoff;
    const int least = 48 - iround(12.0f * at0.moves.heard * (float)stirred), most = 78 - iround(24.0f * at0.moves.heard * (float)stirred);   // while the LFO moves the whole curtain its rays draw in, or a picture would take longer than its 33 ms
    PrismFaceIn in = at0;
    in.v = v;
    const scenes::Turn turn{in.turnMs, in.turnWay};
    const float o2 = fabsf(u01(v[px::O2_LEVEL])), sub = u01(v[px::SUB]);
    const uint32_t key = keyOf(in, 1u + ((uint32_t)(bend + 32) << 8));
    if (stale(in, key)) {
        Waves& w = gTo;
        play(v, kFull, in.banks, 1.0f, w.a);
        if (o2 > 0.0f) play(v, kTwoAlone, in.banks, o2, w.b);
        if (sub > 0.0f) play(v, kSubAlone, in.banks, sub, w.c);
        if (bend) {
            const float ratio = powf(2.0f, (float)bend / 144.0f);
            squeeze(w.a, ratio);
            if (o2 > 0.0f) squeeze(w.b, ratio);
            if (sub > 0.0f) squeeze(w.c, ratio);
        }
    }
    melt(1);
    // the run: from one side to the other and back while the lane sounds, on from where the last note left it
    constexpr int kWay = kWidth - kRun.w * kPx;
    const int gone = (int)((in.moves.runMs * 3 / 4) % (uint32_t)(2 * kWay * kGaits)), leg = gone % (2 * kWay), foxX = leg < kWay ? leg : 2 * kWay - leg;
    const bool left = leg >= kWay;
    const float loud = 0.25f * in.moves.heard + 0.75f * level(in);
    const int at = foxX / kPx + kRun.w / 2;
    if (sub > 0.0f) {
        const Band glow[] = {{0.35f, mix(kSubC, kNight, 150), mix(kSubC, kNight, 130)}, {1.0f, mix(kSubC, kNight, 70), mix(kSubC, kNight, 55)}};
        curtain(cv, gWaves.c, glow, 2, 30 + iround(130.0f * sub), 0, turn, -1000, 0.0f, kSkyMid, swell * (float)kSkyAmp);
    }
    if (o2 > 0.0f) {
        const Band second[] = {{0.4f, mix(kTwo, kNight, 170), mix(kTwo, kNight, 130)}, {1.0f, mix(kTwo, kNight, 80), mix(kTwo, kNight, 50)}};
        curtain(cv, gWaves.b, second, 2, 20 + iround(50.0f * o2), 60, turn, -1000, 0.0f, kSkyMid, swell * (float)kSkyAmp);
    }
    Band lights[3];   // count-ok: the lane's colour, green, violet
    lightsOf(in.acc, lights);
    curtain(cv, gWaves.a, lights, 3, iround((float)least * swell), most, turn, at, loud, kSkyMid, swell * (float)kSkyAmp);
    int16_t* const ys = gColumns.a;
    for (int i = 0; i < kWidth; ++i) ys[i] = (int16_t)hemOf(gWaves.a, i / kPx, swell);
    cv.curve(0, ys, kWidth, 5, mix(in.acc, kHot, 120));
    // on the ice: what of them it gives back
    constexpr int kPools = 40;
    for (int i = 0; i < kPools; ++i) {
        const int col = i * kCols / kPools + 4, lift = kSkyMid - hemOf(gWaves.a, col, swell), long_ = 9 + (lift + kSkyAmp) / 27 * 3;
        const bool lit = loud > 0.0f && col > at - 20 && col < at + 20;
        for (int k = 0; k < 3; ++k) cv.fill(col * kPx - 12 + k * 3, kIce + 9 + k * 12 + (int)(scatter(i) & 3) * 3, long_ + (2 - k) * 3, kPx, mix(lit ? kHot : in.acc, kIceDark, lit ? 200 : 150 - 40 * k));   // count-ok: three ripples
    }
    if (loud > 0.0f) {   // the light on the hem, over the fox
        const int from = at - 16 < 0 ? 0 : at - 16, to = at + 16 > kCols ? kCols : at + 16;
        if (to > from) cv.curve(from * kPx, ys + from * kPx, (to - from) * kPx, 9, kHot);
    }
    if (in.cast) {
        const uint32_t lit = mix(in.acc, kHot, 130);
        if (in.moves.running) {
            const int tail = left ? foxX / kPx + kRun.w - 3 : foxX / kPx + 2, back = left ? 2 : -2, y = kIce - 36;
            for (int k = 0; k < 7 && loud > 0.0f; ++k) {   // count-ok: the sparks its tail throws up to the hem
                const int col = tail + k * back, up = y - k * k * 4 - 6;
                if (col > 0 && col < kCols && up > hemOf(gWaves.a, col, swell)) cv.fill(col * kPx, up, kPx + (k < 3) * 3, kPx + (k < 3) * 3, k & 1 ? lit : kHot);
            }
            gallop(cv, in, foxX, gone, left, lit);
        } else {   // it sits down where it is
            const Figure& s = turn.live() ? kLookUp : kSit;
            cv.figure(foxX + (kRun.w - s.w) / 2 * kPx, kIce + 6 - s.h * kPx - iround(9.0f * fabsf(turn.spring())), s.w, s.h, *in.cast, s.x, s.y, in.acc, lit, left ? Canvas::kMirror : 0);
        }
    }
    constexpr int kFlakes = 44;
    for (int i = 0; i < kFlakes; ++i) {
        const int size = (v[px::NOISE] * 3 / 8 + i) / kFlakes;   // each click grows three of them
        if (size <= 0) continue;
        const int fall = (int)(in.moves.runMs / 16 % 10880u) * (2 + (i & 1));   // (after that many both are back where they were)
        cv.fill(12 + (i * 367 + fall / 2) % 936, 70 + (i * 151 + fall) % 340, size, size, i & 1 ? 0xe4ecf4 : 0xa8bccc);
    }
    int x = 24;   // their names along the foot, as on OSC 2's page: on the curtains the waves ran through them
    if (o2 > 0.0f) legend(cv, x, "OSC 2", kTwo);
    if (sub > 0.0f) legend(cv, x, "SUB", kSubC);
}

// OSC 2 over osc 1. RING folds osc 1 into its product with OSC 2; OSC1 LEVEL is the height of both, in dB, beside a sub that keeps its own.
void osc2Face(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float o2 = fabsf(u01(v[px::O2_LEVEL])), sub = u01(v[px::SUB]);
    const uint32_t key = keyOf(in, 2);
    if (stale(in, key)) {
        Waves& w = gTo;
        play(v, kOsc, in.banks, 1.0f, w.a);
        play(v, kTwoAlone, in.banks, 1.0f, w.b);
        if (sub > 0.0f) play(v, kSubAlone, in.banks, sub, w.c);
        if (v[px::RING] > 0 && !px::needs(v, px::RING))
            for (int i = 0; i < kCols; ++i) w.a.y[i] = (int8_t)iround((float)w.a.y[i] * (1.0f + u01(v[px::RING]) * ((float)w.b.y[i] / 127.0f - 1.0f)));
    }
    melt(2);
    const float tall = 1.0f + (float)v[px::OSC_LEVEL] / 600.0f;   // -60 dB: off
    const float swell = tall * swellOf(in);
    const scenes::Turn turn{in.turnMs, in.turnWay};
    int x = 24;
    if (sub > 0.0f) {
        const Band glow[] = {{0.35f, mix(kSubC, kNight, 105), mix(kSubC, kNight, 90)}, {1.0f, mix(kSubC, kNight, 50), mix(kSubC, kNight, 38)}};
        curtain(cv, gWaves.c, glow, 2, 18 + iround(42.0f * sub), 0, turn, -1000, 0.0f, kMid, (float)kAmp);
        trace(cv, gWaves.c, 1.0f, kSubC, 3);
    }
    if (o2 > 0.0f) {
        const Band lights[] = {{0.3f, mix(kTwo, kNight, 215), mix(kTwo, kNight, 170)}, {0.62f, mix(kTwo, kNight, 120), mix(kTwo, kNight, 85)}, {1.0f, mix(kHighViolet, kNight, 120), mix(kHighViolet, kNight, 75)}};
        curtain(cv, gWaves.b, lights, 3, 30 + iround(40.0f * o2), 78, turn, -1000, 0.0f, kMid, swell * (float)kAmp);
    }
    trace(cv, gWaves.a, swell, kOne, 3);
    if (o2 > 0.0f) struck(cv, gWaves.b, PrismFaceIn{v, in.cutoff, in.clockMs, in.banks, in.playing, in.sounding, in.ageMs, in.turning, kTwo, in.turnMs, in.turnWay, in.moves, in.chase, in.chaseWay, in.cast}, tall);
    else trace(cv, gWaves.b, tall, mix(kTwo, 0x14110e, 90), 3);
    legend(cv, x, o2 > 0.0f ? "OSC 2" : "OSC 2 (LEVEL 0)", kTwo);
    legend(cv, x, "OSC 1", kOne);
    if (sub > 0.0f) legend(cv, x, "SUB", kSubC);
}

// ---- VOICE: the keyboard C1..C8 with the pitches one played middle C sounds, each a string standing on its key with a bead at its top. GAIN is
// the size of the beads; SUB INV stands the sub's string on its head.
constexpr int kKeysLo = 24, kKeysOct = 7;
constexpr int kKeyW = 18, kKeysX = (kWidth - (7 * kKeysOct + 1) * kKeyW) / 2;
constexpr uint8_t kHalf[13] = {1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15};   // a key's middle from C's edge, in half white keys
bool blackKey(int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
int keyX(float note) {   // where a pitch stands: a key's middle, and between keys by its cents
    const float n = note - (float)kKeysLo;
    const int o = (int)floorf(n / 12.0f), k = (int)floorf(n) - 12 * o;
    const float f = n - floorf(n);
    return kKeysX + 7 * o * kKeyW + iround(((float)kHalf[k] + f * (float)(kHalf[k + 1] - kHalf[k])) * (float)kKeyW * 0.5f);
}
void string(Canvas& cv, const PrismFaceIn& in, float note, int h, uint32_t c, int i, int bead, bool onHead = false) {
    const float spring = scenes::Turn{in.turnMs, in.turnWay}.spring(), heard = in.moves.heard, struck = scenes::ringing(in.moves, 60.0f, 220.0f);
    const int x = keyX(note), y = kBase - 57 - h;
    bead += iround(5.0f * struck);
    if (x < 6 || x > kWidth - 6) return;
    for (int k = 0; k < 5; ++k) {   // count-ok: the light it throws up into the sky, five rays, the tallest in the middle; a turn stirs them
        const int off = k - 2, away = off < 0 ? -off : off, up = iround((float)(72 - 18 * away + (int)(scatter(iround(note) + k) >> 4)) * (1.0f + 0.5f * spring * (k & 1 ? 1.0f : -1.0f)) * (1.0f + 0.25f * heard + 0.12f * heard * scenes::swaying(in.moves.runMs, 700u + 90u * (uint32_t)k, (float)k)));
        cv.fill(x - 1 + off * kPx, y - up, kPx, up * 5 / 8, mix(kHighViolet, kNight, 95));
        cv.fill(x - 1 + off * kPx, y - up * 3 / 8, kPx, up * 3 / 8 + 2 * kPx, mix(c, kNight, k & 1 ? 120 : 150));
    }
    constexpr int kPieces = 12;   // it swings between its ends, wide at a hit and less as it is held, each string at a pace of its own
    const float wide = (4.0f * heard + 7.0f * struck) * sinf((float)(in.moves.runMs % 100000u) * (0.021f + 0.0023f * (float)i) + (float)i);
    for (int k = 0; k < kPieces; ++k) {
        const int from = h * k / kPieces;
        cv.fill(x - 1 + iround(wide * sinf(scenes::kPi * ((float)k + 0.5f) / (float)kPieces)), y + from, kPx, h * (k + 1) / kPieces - from, c);
    }
    art::disc(cv, x + 1, onHead ? y + h - bead : y, bead, c);
}
void voiceFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float note = (float)v[px::TUNE] * 0.1f + (float)v[px::FINE] * 0.01f;
    const int lit = iround(note) - kKeysLo, bead = 6 + v[px::GAIN] / 8;
    for (int black = 0; black < 2; ++black)   // count-ok: two colours of key, the black over the white
        for (int k = 0; k <= 12 * kKeysOct; ++k) {
            if (blackKey(k % 12) != (black == 1)) continue;
            const int w = black ? 12 : kKeyW - 1;
            cv.fill(keyX((float)(kKeysLo + k)) - w / 2, kBase - 51, w, black ? 30 : 51, k == lit ? in.acc : black ? 0x241e19 : 0xcdbd9c);
        }
    if (v[px::SUB] > 0) string(cv, in, note - 12.0f * (float)(1 + v[px::SUB_OCT]) + (float)v[px::SUB_TUNE] * 0.1f, 90, kSubC, 1, bead, v[px::SUB_INV] > 0);
    if (v[px::O2_LEVEL]) string(cv, in, note + (float)v[px::O2_TUNE] * 0.1f + (float)v[px::O2_FINE] * 0.01f, 150, kTwo, 2, bead);
    const bool saws = v[px::MODEL] == px::kSupersaw, stack = (saws || v[px::MODEL] == px::kWavetable) && v[px::STACK] >= 2;
    if (stack) {   // the members, their detune drawn 12 times wide; SUPERSAW's macros set what WAVETABLE has knobs for
        const int n = v[px::STACK], det = v[saws ? px::SHAPE : px::STACK_DET], side = v[saws ? px::MORPH : px::STACK_MIX];
        for (int i = 0; i < n; ++i) {
            const float off = u01(det) * ((float)i / (float)(n - 1) - 0.5f);
            const bool centre = (n & 1) ? i == n / 2 : (i == n / 2 - 1 || i == n / 2);
            string(cv, in, note + 12.0f * off, centre ? 210 : 60 + iround(150.0f * u01(side)), in.acc, i, bead);
        }
    } else {
        string(cv, in, note, 210, in.acc, 0, bead);
    }
    app::Text t;
    int x = 24;
    legend(cv, x, stack ? "STACK" : "OSC 1", in.acc);
    if (v[px::O2_LEVEL]) legend(cv, x, "OSC 2", kTwo);
    if (v[px::SUB] > 0) legend(cv, x, "SUB", kSubC);
}

// ---- the filters: magnitude at f for a cutoff fc, from the patch's formulas
struct C { float re, im; };
C mul(C a, C b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
C inv(C a) { const float d = a.re * a.re + a.im * a.im + 1e-12f; return {a.re / d, -a.im / d}; }
C svf(float r, float k, int kind) {   // r = f / fc; 0 low, 1 band (peak 1 / k), 2 high
    const C d = inv({1.0f - r * r, k * r});
    return kind == 0 ? d : kind == 1 ? mul({0.0f, r}, d) : mul({-r * r, 0.0f}, d);
}
C one(const int16_t* v, float f, float fc) {
    const float reso = u01(v[px::RESO]);
    const int type = v[px::FTYPE];
    if (type < px::kLadder) return svf(f / fc, 2.0f - 1.96f * reso, type == px::kLp ? 0 : type == px::kBp ? 1 : 2);
    const bool acid = type == px::kAcid;   // three poles a sixth under the cutoff, or four; the feedback setBlock gives each
    const C p = inv({1.0f, f / (acid ? fc * 0.57735f : fc)});
    C h = mul(mul(p, p), acid ? C{1.0f, 0.0f} : p);
    h = mul(h, p);
    const float k = (acid ? 7.8f : type == px::kClassic ? 3.9f : 3.99f) * reso;
    return mul(h, inv({1.0f + k * h.re, k * h.im}));
}
C two(const int16_t* v, float f, float fc) {   // F2 TYPE 1..4
    const float k = 2.0f - 1.96f * u01(v[px::F2_RESO]);
    const int t = v[px::F2_TYPE];
    const C h = svf(f / fc, k, t == 2 ? 1 : t == 3 ? 2 : 0);
    return t == 4 ? mul(h, h) : h;
}
int dbY(C h) {
    const float m = sqrtf(h.re * h.re + h.im * h.im), db = 20.0f * log10f(m > 1e-4f ? m : 1e-4f);
    return iround(clampf((float)(kTop + 130) - db * 4.6f, (float)(kTop + 40), (float)kBase));
}
// The curves at a column, on the way from the last TYPE to this one: each kind's own, and the picture between the two.
struct Kinds {
    const int16_t* v;
    int16_t old[px::kParams];   // the patch with the TYPE it had
    float part = 1.0f;
    Kinds(const PrismFaceIn& in, int knob) : v(in.v), part(in.swap.part(knob)) {
        if (part >= 1.0f) return;
        memcpy(old, v, sizeof old);
        old[knob] = (int16_t)in.swap.was;
    }
    template <class Y> int y(Y&& of) const { return part < 1.0f ? iround(scenes::between((float)of(old), (float)of(v), part)) : of(v); }
    int firstY(float f, float fc) const { return y([&](const int16_t* p) { return dbY(one(p, f, fc)); }); }
};
// The first filter page as a scene, on the bay's ice: the curve is a ridge of light, and what the other knobs do to it stands round it.
//   ENV      the dotted ridge: where a hit throws it open (or shut; while playing, the curve goes there itself), and the pennant on the pole; DECAY the pole its lantern hangs from: how long until it is back
//   VEL>CUT  the faint ridge, and the small lantern where a soft hit has the cutoff
//   KEYTRACK the lamps on the ice: where five notes, an octave apart, have it
//   DRIVE    the harmonics it adds, standing on the curve, and the hut's smoke
int xOfHz(float hz) { return iround(logf(hz / 20.0f) / logf(1000.0f) * (float)kWidth); }
void ridge(Canvas& cv, const Kinds& kinds, float oct, int gap, uint32_t c) {   // dots along the curve for a cutoff `oct`
    const float fc = cutHz(oct);
    for (int x = gap / 2; x < kWidth; x += gap) cv.fill(x, kinds.firstY(20.0f * powf(1000.0f, (float)x / (float)kWidth), fc), 2 * kPx, 2 * kPx, c);
}
void bayFace(Canvas& cv, const Kinds& kinds, float base) {
    const int16_t* v = kinds.v;
    constexpr uint32_t kSteel = 0x8ab0c4, kLamp = 0xf0c070;
    if (v[px::VEL_CUT]) ridge(cv, kinds, base - 1.5f * u01(v[px::VEL_CUT]), 9, kSteel);   // where a hit half as hard has it: 3 octaves at the top, times a half
    const int at = xOfHz(cutHz(base)), x = at < 24 ? 24 : at > kWidth - 24 ? kWidth - 24 : at;   // the lantern on its pole, at the cutoff
    cv.fill(x - 1, kIce - 66, kPx, 66, kSteel);
    cv.fill(x - 9, kIce - 63, 18, 21, kLamp);
    cv.fill(x - 4, kIce - 58, 9, 12, kHot);
}
// ENV's flag, on a pole of its own at the side: it flies as far as ENV throws the filter, to the left when that is down; DECAY is how high it is
// hoisted. A hit blows it out, and it sags again as the envelope falls (`wind`, 0..1).
void flag(Canvas& cv, const PrismFaceIn& in, float wind) {
    constexpr int kPole = 123, kDeep = 66, kFold = 6;
    constexpr uint32_t kRed = 0xe06a3c, kRedDark = 0xa8442c, kPole1 = 0x9cb4c4;
    const int env = in.v[px::FENV], top = kIce - 69 - iround(16.0f * scenes::root4((float)in.v[px::FDECAY]));
    cv.fill(kPole - 3, top - 9, 6, kIce - top + 9, kPole1);
    cv.fill(kPole - 6, top - 15, 12, 9, kHot);
    cv.fill(kPole - 21, kIce - 3, 42, 6, 0x5c7080);
    const int wide = iround(3.6f * sqrtf((float)(env < 0 ? -env : env)) * (0.8f + 0.2f * wind));
    const float blown = (float)(in.moves.runMs % 60000u) * 0.012f - scenes::turns((float)in.v[px::FDECAY]) * 9.0f;
    for (int i = 0; i < wide; i += kFold) {
        const int w = wide - i < kFold ? wide - i : kFold, y = top + art::snap(iround((1.0f - wind) * (float)i * 0.9f + 5.0f * wind * sinf((float)i * 0.07f - blown) * (float)i / 60.0f));
        const int x = env < 0 ? kPole - 3 - i - w : kPole + 3 + i;
        cv.fill(x, y, w, kDeep, i / 18 & 1 ? kRedDark : kRed);
        cv.fill(x, y + 24, w, 18, kHot);
    }
}
void puffs(Canvas& cv, const int16_t* v) {   // DRIVE: the hut's chimney
    constexpr int kPuffs = 7;
    for (int i = 0; i < kPuffs; ++i) {
        const int size = (driveSeen(v) / 8 + i) / kPuffs;   // each click grows one of them
        if (size > 0) scenes::round(cv, 861 + i * 6 - (i & 1) * 9, 336 - i * 21, 2.0f + (float)size, 2.0f + 0.8f * (float)size, 0x70808e);
    }
}
// Filter 2's own two: the dotted curve is where a hit throws it (ENV), and the posts are where five notes, an octave apart, have it, middle C the
// tallest (KEY TRACK).
void secondMarks(Canvas& cv, const Kinds& kinds, float oct2, bool playing) {
    const int16_t* v = kinds.v;
    if (v[px::F2_ENV] && !playing) {
        const float fc = cutHz(oct2 + 7.0f * (u01(v[px::FENV]) + u01(v[px::F2_ENV])));
        for (int x = 6; x < kWidth; x += 12) cv.fill(x, kinds.y([&](const int16_t* p) { return dbY(two(p, 20.0f * powf(1000.0f, (float)x / (float)kWidth), fc)); }), kPx, kPx, kTwo);
    }
    for (int k = -2; k <= 2; ++k) {   // count-ok: C2 to C6
        const int tall = k ? 21 : 36;
        cv.fill(xOfHz(cutHz(oct2 + (u01(v[px::KEYTRK]) + u01(v[px::F2_KEYT])) * (float)k)) - 1, kBase + 6 - tall, 2 * kPx, tall, k ? kTwo : kInk);
    }
}
void filterFace(Canvas& cv, const PrismFaceIn& in, bool second) {
    const int16_t* v = in.v;
    // the filter's envelope opens it with each note, by ENV's seven octaves at the top
    const float env = filterEnv(in);
    const float base = 9.965784f * u01(in.cutoff);   // as it is set: the lantern and the marks stay there
    const float oct1 = 9.965784f * u01(v[px::CUTOFF]) + 7.0f * u01(v[px::FENV]) * env + 3.0f * lfoNow(in, px::kToCutoff);   // ... and the lights go where it sounds
    auto stepped = [](float oct) { return cutHz((float)iround(oct * 24.0f) / 24.0f); };   // half semitones: a slow fall doesn't redraw every frame
    const float fc1 = stepped(oct1);
    const bool on2 = v[px::F2_TYPE] > 0;
    const float fc2 = stepped(oct1 + (float)v[px::F2_CUT] / 120.0f + 7.0f * u01(v[px::F2_ENV]) * env);
    const bool par = v[px::F2_ROUTE] > 0;
    const scenes::Turn turn{in.turnMs, in.turnWay};
    const Kinds kinds(in, second ? px::F2_TYPE : px::FTYPE);
    int16_t *const ys = gColumns.a, *const y1 = ys + kCols, *const tall = y1 + kCols;   // an art pixel each; laid out in gColumns.b to be drawn
    auto across = [&](const int16_t* y) { for (int i = 0; i < kWidth; ++i) gColumns.b[i] = y[i / kPx]; return gColumns.b; };
    for (int i = 0; i < kCols; ++i) {
        const float f = 20.0f * powf(1000.0f, (float)i / (float)kCols);
        ys[i] = (int16_t)kinds.y([&](const int16_t* p) {
            const C a = one(p, f, fc1);
            if (p[px::F2_TYPE] <= 0) return dbY(a);
            const C b = two(p, f, fc2);
            const float g1 = 1.0f - u01(v[px::F2_BAL]);
            return dbY(par ? C{a.re * g1 + b.re, a.im * g1 + b.im} : mul(a, b));
        });
        y1[i] = (int16_t)kinds.y([&](const int16_t* p) { return dbY(second && p[px::F2_TYPE] > 0 ? two(p, f, fc2) : one(p, f, fc1)); });   // the thin curve: the other filter alone
    }
    constexpr float kNote = 110.0f;   // A2: a note whose harmonics fill the picture
    const scenes::Passing light(xOfHz(kNote), in.moves.runMs, level(in));   // the note on its way through, from its fundamental up
    // the sound's harmonics standing in the filter, lit as high as they get through, and brighter as the note passes them
    constexpr int kHarmonics = 48, kStep = 2 * kPx, kTall = 250;   // to 5 kHz, where a bar still has an art pixel to itself
    const uint32_t key = keyOf(in, 3);
    if (!second && gWaves.key != key) {   // their levels, kept as bar steps in the second wave's room
        gWaves.key = key;
        play(v, kFull, in.banks, 1.0f, gWaves.a);
        for (int n = 1; n <= kHarmonics; ++n) {
            const float c = 2.0f * cosf(6.2831853f * (float)n / 160.0f);   // Goertzel over the wave's two cycles of 160 columns
            float s1 = 0.0f, s2 = 0.0f;
            for (int i = 0; i < kCols; ++i) { const float s = (float)gWaves.a.y[i] + c * s1 - s2; s2 = s1; s1 = s; }
            const float m = sqrtf(fabsf(s1 * s1 + s2 * s2 - c * s1 * s2)) / (127.0f * (float)kCols * 0.5f);
            gWaves.b.y[n - 1] = (int8_t)(iround(clampf(200.0f + 92.0f * log10f(m > 1e-4f ? m : 1e-4f), 0.0f, (float)kTall)) / kStep);   // 4.6 px a dB, the curve's scale
        }
    }
    if (!second) {
        constexpr int kNotch = 3 * kStep;   // a bar goes up and down by this much, so a small move of the curve redraws few of them
        for (int n = 1; n <= kHarmonics; ++n) {
            const int x = art::snap(iround(logf(kNote * (float)n / 20.0f) / logf(1000.0f) * (float)kWidth));
            const int full = gWaves.b.y[n - 1] * kStep, thru = full - (ys[x / kPx] - (kTop + 130)) / kNotch * kNotch;
            if (full <= 0) continue;
            cv.fill(x, kBase - full, kStep, full, 0x24384c);
            const int lit = thru < kTall ? thru : kTall;
            if (lit > 0) cv.fill(x, kBase - lit, kStep, lit, light.lights(x) ? mix(in.acc, kHot, 170) : mix(in.acc, kNight, 150));
        }
    }
    if (!second) {
        // the lights stand on the curve: what gets through burns, the louder the higher, and what is cut is night
        for (int i = 0; i < kCols; ++i) {
            const int over = kTop + 130 - ys[i];   // what RESO lifts over the rest burns highest
            tall[i] = (int16_t)((kBase - ys[i]) * 2 / 5 + (over > 0 ? over * 2 : 0));
        }
        if (v[px::FENV] && !in.playing) {   // where a hit throws the curve: the same lights, faint, waiting there
            const float fc = cutHz(base + 7.0f * u01(v[px::FENV]));
            int16_t* const then = gColumns.b + 2 * kCols;   // (rays() lays out in the two before it)
            for (int i = 0; i < kCols; ++i) then[i] = (int16_t)kinds.firstY(20.0f * powf(1000.0f, (float)i / (float)kCols), fc);
            for (int i = 0; i < kCols; ++i) tall[i] = (int16_t)((kBase - then[i]) * 2 / 5);
            const Band ghost[] = {{0.5f, mix(kHighViolet, kNight, 95), mix(kHighViolet, kNight, 70)}, {1.0f, mix(kHighViolet, kNight, 55), mix(kHighViolet, kNight, 35)}};
            rays(cv, then, tall, ghost, 2);
            for (int i = 0; i < kCols; ++i) tall[i] = (int16_t)((kBase - ys[i]) * 2 / 5 + (ys[i] < kTop + 130 ? (kTop + 130 - ys[i]) * 2 : 0));
        }
        burn(tall, turn, light.lights(light.from) ? (light.from + light.to) / 2 / kPx : -1000, (float)(light.to - light.from) / 144.0f);
        Band lights[3];   // count-ok: the lane's colour, green, violet
        lightsOf(in.acc, lights);
        const float hot = u01(driveSeen(v));   // DRIVE: the lane's own colour burns up through the others
        lights[0].to += 0.4f * hot;
        lights[1].to += 0.26f * hot;
        for (int i = 0; i < kCols; ++i) tall[i] = (int16_t)((float)tall[i] * (1.0f + 0.5f * hot));
        rays(cv, ys, tall, lights, 3);
        if (v[px::KEYTRK]) for (int o = -2; o <= 2; o += 4) {   // count-ok: KEY TRACK, the same curve for the lowest key and the highest
            int16_t* const far = gColumns.b;
            const float fc = cutHz(base + u01(v[px::KEYTRK]) * (float)o);
            for (int i = 0; i < kWidth; ++i) far[i] = (int16_t)kinds.firstY(20.0f * powf(1000.0f, (float)(i / kPx) / (float)kCols), fc);
            cv.curve(0, far, kWidth, 3, o < 0 ? 0x8a7a58 : 0xc8a868);
        }
        bayFace(cv, kinds, base);
    }
    else {
        for (int i = 0; i < kCols; ++i) tall[i] = (int16_t)(12 + (kBase - ys[i]) * 2 / 5);
        burn(tall, turn, -1000, 0.0f);
        Band lights[3];   // count-ok: the page's colour, green, violet
        nightLightsOf(in.acc, lights);
        rays(cv, ys, tall, lights, 3);
        if (on2) secondMarks(cv, kinds, base + (float)v[px::F2_CUT] / 120.0f, in.playing);
    }
    if (on2 || second) cv.curve(0, across(y1), kWidth, 2, second && on2 ? kTwo : kOff);
    cv.curve(0, across(ys), kWidth, 5, mix(in.acc, kHot, 120));
    light.draw(cv, gColumns.b, kBase, kHot);
    constexpr int kAdded = 14;
    for (int n = 0; n < kAdded && !second; ++n) {
        const int h = (driveSeen(v) / 4 + n) / kAdded, x = 90 + n * 60;   // each click but a few raises one of them
        if (h > 0) cv.fill(x, ys[x / kPx] - h, kPx, h, kHot);
    }
    if (!second) flag(cv, in, in.playing ? 0.55f + 0.45f * env : 1.0f);
    if (!second && in.cast) {   // the fox sits by the lantern and looks up at what a note lights; when CUTOFF moves the lantern it runs after it
        constexpr int kHalf = kRun.w * kPx / 2, kStride = 3000;
        const int to = xOfHz(cutHz(9.965784f * in.chase)) - kHalf - 12, mid = to < kHalf ? kHalf : to;
        const bool left = in.chaseWay < 0;
        const uint32_t lit = mix(in.acc, kHot, 130);
        if (in.chaseWay) gallop(cv, in, mid - kHalf, left ? kStride - mid : mid, left, lit);
        else {
            const Figure& f = in.moves.running ? kLookUp : kSit;
            cv.figure(mid - f.w * kPx / 2, kIce + 6 - f.h * kPx, f.w, f.h, *in.cast, f.x, f.y, in.acc, lit);
        }
    }
    if (!second) puffs(cv, v);   // (last: they take the curve's columns)
    if (!second && !on2) return;   // the curve and CUTOFF's own capsule say the rest
    int x = 24;
    app::Text t;
    if (second && !on2) {
        legend(cv, x, "FILTER 1 ALONE: TURN TYPE TO ADD FILTER 2", in.acc);
        return;
    }
    legend(cv, x, par ? "BOTH, SIDE BY SIDE" : "BOTH, ONE INTO THE OTHER", in.acc);
    legend(cv, x, second ? "FILTER 2" : "FILTER 1", second ? kTwo : kOff);
    if (!second) return;
    t.num(iround(fc2)).add(" Hz");
    line(cv, kWidth - 24, t.c_str(), kDim, Align::Right);
}

// ---- AMP: the note's shape over time, a bead on it where the last note is now; under it, the band the two cuts leave
void ampFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float a = (float)v[px::ATTACK], d = (float)v[px::DECAY], r = (float)v[px::RELEASE], s = u01(v[px::SUSTAIN]);
    const bool ring = v[px::SUSTAIN] <= 0 && !v[px::GATE];   // no release: the decay is the whole note
    const float hold = ring ? a + d : a + d * 0.6f + 200.0f, total = hold + (ring ? 0.0f : r * 0.7f);
    const int floorY = kBase - 42, ceilY = kTop + 48;
    auto at = [&](float t) {
        if (t < a) {
            const float q = t / a;
            return v[px::ATK_CURVE] > 0 ? 1.3f * (1.0f - powf(1.0f - 1.0f / 1.3f, q)) : q;
        }
        const float x = s + (1.0f - s) * expf(-6.9078f * (t - a) / d);
        if (ring || t < hold) return x;
        return (s + (1.0f - s) * expf(-6.9078f * (hold - a) / d)) * expf(-6.9078f * (t - hold) / r);
    };
    auto yOf = [&](float e) { return floorY - art::snap(iround(powf(clampf(e, 0.0f, 1.0f), 0.6f) * (float)(floorY - ceilY))); };
    constexpr int x0 = 24, w = kWidth - 2 * x0;
    auto yAt = [&](int x) { return yOf(at((float)(x / kPx * kPx) * total / (float)w)); };
    lightsOn(cv, in.acc, scenes::Turn{in.turnMs, in.turnWay}, x0, w, floorY, 0.35f, yAt);
    int16_t* const ys = gColumns.a;
    for (int x = 0; x < w; ++x) ys[x] = (int16_t)yAt(x);
    cv.curve(x0, ys, w, 4, in.acc, floorY, in.acc, 0x26);
    if (!ring) {
        const int hx = x0 + iround(hold / total * (float)w);
        art::dots(cv, hx, ceilY, hx, floorY, 12, kDim);
        const bool left = hx + 9 + Canvas::measure(F::kDisplay600_16, "KEY UP") > kWidth - x0;   // over the line (beside it where the page's name is), on the side with room
        cv.text(F::kDisplay600_16, left ? hx - 4 : hx + 4, hx < 190 ? ceilY + 3 : ceilY - 25, "KEY UP", kInk, left ? Align::Right : Align::Left);
    }
    if (in.playing && (float)in.ageMs < total) {
        const int bx = (int)((float)in.ageMs / total * (float)w);
        art::disc(cv, x0 + bx, ys[bx < w ? bx : w - 1], 9, kHot);
    }
    // 20 Hz .. 20 kHz
    auto fx = [&](int hz) { return x0 + art::snap(iround(logf((float)(hz < 20 ? 20 : hz) / 20.0f) / logf(1000.0f) * (float)w)); };
    const int lo = v[px::LOW_CUT] > 20 ? fx(v[px::LOW_CUT]) : x0, hi = v[px::HI_CUT] > 0 ? fx(v[px::HI_CUT]) : x0 + w;
    const int by = kBase - 18;
    cv.fill(x0, by, w, 12, 0x2e2721);
    if (hi > lo) cv.fill(lo, by, hi - lo, 12, kSubC);
    if (v[px::LOW_CUT] > 0) cv.fill(lo, by - 15, kPx, 27, kInk);   // a cut that is on stands up as a post
    if (v[px::HI_CUT] > 0) cv.fill(hi - kPx, by - 15, kPx, 27, kInk);
    line(cv, x0, "THE BAND THE CUTS LET INTO THE FILTER", kDim);
}

// ---- MOD: two seconds of the LFO, as tall as its depth, a bead riding it from the note. FREE: the note finds it anywhere, so the wave starts off its
// beginning. Under it, TIMBRE's travel: from where the knob stands, ENV>TIMBRE throws it along the upper bar and a hit half as hard starts it down the lower.
void modFace(Canvas& cv, const PrismFaceIn& in) {
    const int16_t* v = in.v;
    const float hz = 0.01f * (float)v[px::LFO_RATE], depth = u01(v[px::LFO_DEPTH]);
    constexpr float kSecs = 2.0f;
    constexpr int x0 = 24, w = 672;
    const float from = v[px::LFO_FREE] ? 0.35f : 0.0f;
    auto wave = [&](float c) { return scenes::lfoWave((scenes::Lfo)v[px::LFO_SHAPE], c + from); };
    const float show = depth > 0.0f ? 0.12f + 0.88f * depth : 0.5f;
    auto yAt = [&](int x) { return kMid - art::snap(iround(wave((float)(x / kPx * kPx) / (float)w * kSecs * hz) * show * (float)kAmp)); };
    if (depth > 0.0f) lightsOn(cv, in.acc, scenes::Turn{in.turnMs, in.turnWay}, x0, w, kMid + kAmp, 0.3f, yAt);
    int16_t* const ys = gColumns.a;
    for (int x = 0; x < w; ++x) ys[x] = (int16_t)yAt(x);
    cv.curve(x0, ys, w, 4, depth > 0.0f ? in.acc : kOff);
    if (in.sounding && depth > 0.0f) {
        const int bx = (int)((float)(in.ageMs % 2000u) * 0.001f / kSecs * (float)w) / 6 * 6;
        art::disc(cv, x0 + bx, ys[bx], 9, kHot);
    }
    constexpr int kRailX = x0 + 84, kRailW = x0 + w - kRailX, kThick = 15, kRailY = kBase - 24;   // clear of the ice
    const float timb = u01(v[px::TIMBRE]);
    auto railX = [&](float t) { return kRailX + iround(clampf(t, 0.0f, 1.0f) * (float)kRailW); };
    auto bar = [&](float to, int y, uint32_t c) {
        const int a = railX(timb), b = railX(to);
        if (a != b) cv.fill(a < b ? a : b, y, a < b ? b - a : a - b, kThick, c, 255, 3);
    };
    cv.text(F::kDisplay600_16, x0, kRailY - 10, "TIMBRE", kDim);
    cv.fill(kRailX, kRailY, kRailW, 1, kOff);
    bar(timb + u01(v[px::ENV_TIMB]), kRailY - kThick - 1, in.acc);
    bar(timb - 0.5f * u01(v[px::VEL_TIMB]), kRailY + 2, kTwo);
    cv.fill(railX(timb) - 1, kRailY - kThick - 1, kPx, 2 * kThick + 3, kInk);
    // what it moves: a jack each, the lead patched into one
    const core::ParamDef& dest = px::kDesc.params[px::LFO_DEST];
    const int jx = 768;
    for (int i = 0; i < px::kLfoDests; ++i) {
        const int y = kTop + 60 + i * 57;
        const bool on = i == v[px::LFO_DEST] && depth > 0.0f;
        art::disc(cv, jx, y, 15, on ? in.acc : 0x3a3129);
        art::disc(cv, jx, y, 6, 0x0f0b08);
        cv.text(F::kDisplay600_16, jx + 30, y - 10, dest.list[i], on ? kInk : kDim);
        if (i == v[px::LFO_DEST]) art::dots(cv, x0 + w + 6, kMid, jx - 15, y, 9, on ? in.acc : kOff);
    }
    app::Text t;
    if (depth > 0.0f) t.add(v[px::LFO_FREE] ? "RUNS FREE, NOTES DON'T RESTART IT" : "STARTS AGAIN WITH EACH NOTE");
    else t.add("LFO AT REST: TURN DEPTH UP");
    line(cv, x0, t.c_str(), kDim);
}

void gritFace(Canvas& cv, const PrismFaceIn& in) {
    const uint32_t key = keyOf(in, 4);
    if (stale(in, key)) {
        Waves& w = gTo;
        play(in.v, kClean, in.banks, 1.0f, w.b);
        play(in.v, kFull, in.banks, 1.0f, w.a);
    }
    melt(4);
    Band lights[3];   // count-ok: the page's colour, green, violet
    nightLightsOf(in.acc, lights);
    curtain(cv, gWaves.a, lights, 3, 30, 78, scenes::Turn{in.turnMs, in.turnWay}, -1000, 0.0f, kMid, swellOf(in) * (float)kAmp);
    trace(cv, gWaves.b, 1.0f, kOne, 3);
    struck(cv, gWaves.a, in);
    int x = 24;
    legend(cv, x, "AFTER THE GRIT", in.acc);
    legend(cv, x, "BEFORE", kOne);
}

}  // namespace

void drawPrismFace(Canvas& cv, const engines::PageDef& page, const PrismFaceIn& in) {
    switch (page.knob[0]) {   // a page is known by its first knob
        case px::MODEL: lightsFace(cv, in); break;
        case px::O2_SHAPE: osc2Face(cv, in); break;
        case px::TUNE: voiceFace(cv, in); break;
        case px::CUTOFF: filterFace(cv, in, false); break;
        case px::F2_TYPE: filterFace(cv, in, true); break;
        case px::ATTACK: ampFace(cv, in); break;
        case px::LFO_RATE: modFace(cv, in); break;
        case px::BITS: gritFace(cv, in); break;
        default: break;
    }
    const uint8_t p = in.turning >= 0 && in.turning < cap::kPageKnobs ? page.knob[in.turning] : engines::kNoParam;
    if (const char* why = p < px::kParams ? px::needs(in.v, p) : nullptr) {
        app::Text t;
        t.add("NEEDS ").add(why);
        cv.text(F::kDisplay600_16, kWidth - 24, 95, t.c_str(), in.acc, Align::Right);
    }
}

}  // namespace gfx
