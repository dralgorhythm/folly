#include <math.h>
#include <string.h>

#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Match.h"
#include "fx/lane/Shortwave.h"
#include "lean/LeanDsp.h"

// SHORTWAVE: the lane's own sound is a voice, heard in eleven bands; four saws on a chord go through the same bands,
// each as strong as the voice is there. At half the rate. The chord is the song's, or the notes the lane struck last.
// With no voice (hum and hiss are none) it is silent.
namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { CHORD = kOwn, VALVES, VOICE, STATIC, AFTERGLOW, kParams };
enum Whose : uint8_t { OfSong, OfLane };
const char* const kModelNames[] = {"SET"};
const char* const kChordNames[] = {"SONG", "THIS LANE"};
const char* const kMouthNames[] = {"BIGGEST", "BIG", "YOURS", "SMALL", "SMALLEST"};
constexpr int kMouths = (int)(sizeof(kMouthNames) / sizeof(kMouthNames[0]));
constexpr float kMouthStep = 1.5f;   // bands
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"CHORD", 0, 1, OfSong, core::Display::List, core::kLive, kChordNames},
    {"VALVES", 3, kVoiceBands, kVoiceBands, core::Display::Plain, core::kLive, nullptr},
    {"VOICE", 0, kMouths - 1, kMouths / 2, core::Display::List, core::kLive, kMouthNames},
    {"STATIC", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"AFTERGLOW", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{CHORD, VALVES, VOICE, STATIC, AFTERGLOW, kNoValue, kNoValue, WET}};

// Two band passes in a row at half of 44,100 Hz, a fifth apart: tests/fx/lane_shortwave.cpp works them out again.
// over: what both together weigh, under: 1 / over. loud: what a band weighs, more the higher it is, as a voice and a
// saw both fall off
struct Pass {
    float b1, b2, over, under, loud;
};
constexpr Pass kPass[kVoiceBands] = {
    {-1.97672851f, 0.97830251f, 0.000389075282f, 2570.19669f, 2.465978f},   // 140 Hz, twice as wide
    {-1.97519563f, 0.978727861f, 0.000872885635f, 1145.62545f, 0.565301f},   // 210
    {-1.96044358f, 0.96832533f, 0.00193534862f, 516.702773f, 0.706011f},   // 314
    {-1.93546464f, 0.952999029f, 0.00426136427f, 234.666632f, 0.881745f},   // 471
    {-1.89183288f, 0.930657514f, 0.00927542499f, 107.811771f, 1.101221f},   // 705
    {-1.81337687f, 0.898699284f, 0.0197952065f, 50.5172807f, 1.375327f},   // 1056
    {-1.66930158f, 0.854563071f, 0.0408022769f, 24.5084362f, 1.717661f},   // 1582
    {-1.403181f, 0.797719765f, 0.0789299641f, 12.6694597f, 2.145206f},   // 2370
    {-0.920604247f, 0.735238407f, 0.135221259f, 7.39528684f, 2.679171f},   // 3550
    {-0.0939939744f, 0.695313036f, 0.179078214f, 5.58415219f, 3.346046f},   // 5318
    {1.1312925f, 0.757826083f, 0.113133113f, 8.83914506f, 4.178914f},   // 7966
};
struct Two {
    float a, b, c, d;
};
struct Band {
    Two voice, saws;
    float loud;   // how strong the voice is there
};
struct State {
    Band band[kVoiceBands];
    float phase[Place::kNotes], inc[Place::kNotes];
    float all, high, last, lastOut, floor, open, sib;
    float turn, shift, hiss, fall;   // turn: 0 to 1, from bandsWas to bands
    uint32_t noise;
    Match match;
    uint8_t struck[Place::kNotes], song[Place::kNotes];
    uint8_t bands, bandsWas, bandsNext;   // the knob's: waits until a turn is done, so that none starts half way
    int8_t mouth;   // from YOURS
    bool own, set, quiet, lite : 1, rests : 1;   // rests: every second band is still, its filters empty
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "SHORTWAVE's state");

constexpr int kHalf = 32;   // samples at half the rate, at most
constexpr float kLoud = 0.1f;   // about as loud as what came in, before Match
// A line's own hum and hiss, found where it is quietest: from -63 dB, so that a gap can't let the hiss in, to -48
constexpr float kFloorLo = 0.0007f, kFloorHi = 0.004f;

// Where the saws, the noise and their bands stand decides how a short hit sounds, so each hit after a silence finds
// them the same.
DBOY_COLD void tune(State& s) {
    s.noise = 22222;
    for (int k = 0; k < Place::kNotes; ++k) s.phase[k] = 0.23f * (float)k;
    for (Band& b : s.band) b.saws = {};
}
DBOY_COLD void start(void* p, void*, float) {
    State& s = *(State*)p;
    s.floor = 0.003f;
    s.match.start();
    tune(s);
}
DBOY_COLD Real real(const int16_t* v, int k) {
    return k == AFTERGLOW ? Real{expo(v[AFTERGLOW], 10.0f, 1000.0f), In::Ms} : Real{};
}
DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    s.own = v[CHORD] == OfLane;
    s.bandsNext = (uint8_t)v[VALVES];
    if (!s.set) {
        s.bands = s.bandsNext;
        s.turn = 1.0f;
    }
    s.mouth = (int8_t)(v[VOICE] - kMouths / 2);
    s.hiss = (float)v[STATIC] * 0.001f;
    s.fall = 1.0f - lean::fastExp2(-1.4427f * 2000.0f / (real(v, AFTERGLOW).x * 44100.0f));
    if (!s.set) s.shift = (float)s.mouth * kMouthStep;
    s.set = true;
}
void lite(void* p, bool on) { ((State*)p)->lite = on; }
void place(void* p, const Place& at) {
    State& s = *(State*)p;
    memcpy(s.struck, at.notes, sizeof s.struck);
    memcpy(s.song, at.chord, sizeof s.song);
}
// The lane's own notes as they are. The song's chord as a hand would lay it: the root low, the rest in the octave above
// middle C's, a voice left over on the root again.
int sung(const State& s, int k) {
    const bool own = s.own && s.struck[0];
    const uint8_t* const from = own ? s.struck : s.song;
    if (own) {
        int n = 1;
        while (n < Place::kNotes && s.struck[n]) ++n;
        return from[k % n] - 12 * (k / n & 1);
    }
    const int note = from[k] ? from[k] : from[0] ? from[0] : 48;
    return k ? 55 + (note + 5) % 12 : 43 + (note + 5) % 12;   // from G2, and from G3
}

__attribute__((noinline)) void saw(float& phase, float inc, float* out, int n) {   // as SINGER's, added
    const float inv = 1.0f / inc, before = 1.0f - inc;
    float t = phase;
    for (int i = 0; i < n; ++i) {
        t += inc;
        float y;
        if (t >= 1.0f) {
            t -= 1.0f;
            const float x = t * inv;
            y = 2.0f * t - (x + x - x * x);
        } else {
            y = 2.0f * t - 1.0f;
            if (t > before) {
                const float x = (t - 1.0f) * inv;
                y -= x * (x + 2.0f) + 1.0f;
            }
        }
        out[i] += y;
    }
    phase = t;
}
// Both passes of a band. t holds its last two poles' sums, a and c the later ones; two samples a turn swap the pairs in
// place of moving them.
inline __attribute__((always_inline)) float pass(float x, const float& a, float& b, const float& c, float& d,
                                                 const Pass& q) {
    const float w = x - q.b1 * a - q.b2 * b, v = w - b - q.b1 * c - q.b2 * d, y = v - d;
    b = w;
    d = v;
    return y;
}
// Two loops and not one: both bands' numbers together are more than the registers hold.
__attribute__((noinline)) void hear(Band& b, const Pass& pass_, const float* x, int n, float fall) {
    const Pass q = pass_;
    Two t = b.voice;
    float loud = b.loud * q.under;
    for (int i = 0; i < n; i += 2) {
        const float y = fabsf(pass(x[i], t.a, t.b, t.c, t.d, q));
        loud += (y > loud ? 0.20f : fall) * (y - loud);
        const float z = fabsf(pass(x[i + 1], t.b, t.a, t.d, t.c, q));
        loud += (z > loud ? 0.20f : fall) * (z - loud);
    }
    b.voice = t;
    b.loud = loud * q.over;
}
__attribute__((noinline)) void sing(Band& b, const Pass& pass_, const float* x, float* out, int n, float from,
                                    float to) {
    const Pass q = pass_;
    Two t = b.saws;
    from *= q.over;
    const float by = (to * q.over - from) / (float)n;
    for (int i = 0; i < n; i += 2) {
        from += by;
        out[i] += pass(x[i], t.a, t.b, t.c, t.d, q) * from;
        from += by;
        out[i + 1] += pass(x[i + 1], t.b, t.a, t.d, t.c, q) * from;
    }
    b.saws = t;
}
// VALVES: neighbours share one strength, and all together are as loud as they were. VOICE: a band sings what the voice
// has `shift` bands below it, so a smaller mouth's vowels lie higher.
__attribute__((noinline)) void share(const float* loud, float* out, int bands, float shift) {
    constexpr int kTop = kVoiceBands - 1;
    float even[kVoiceBands], level = 1.0f;
    if (bands == kVoiceBands) memcpy(even, loud, sizeof even);
    else {
        float was = 1e-12f, is = 1e-12f;
        for (int k = 0; k < kVoiceBands;) {
            const int group = k * bands / kVoiceBands, from = k;
            float sum = 0.0f, all = 0.0f;
            for (; k < kVoiceBands && k * bands / kVoiceBands == group; ++k) {
                const float w = kPass[k].loud, v = loud[k] * w;
                was += v * v;
                all += w * w;
                sum += loud[k];
            }
            sum /= (float)(k - from);
            is += sum * sum * all;
            for (int i = from; i < k; ++i) even[i] = sum;
        }
        level = sqrtf(was / is);
    }
    const int down = (int)(shift + (float)kVoiceBands) - kVoiceBands;   // rounded down, under 0 too
    const float part = shift - (float)down;
    const auto at = [&](int k) { return even[k < 0 ? 0 : k > kTop ? kTop : k]; };
    for (int k = 0; k < kVoiceBands; ++k) {
        const float below = at(k - down - 1), above = at(k - down);
        out[k] = (above + part * (below - above)) * kPass[k].loud * level;
    }
}

// What each band sings with. Returns their sum.
float shares(const State& s, float* out) {
    float loud[kVoiceBands], sum = 0.0f;
    for (int k = 0; k < kVoiceBands; ++k) sum += loud[k] = s.band[k].loud;
    share(loud, out, s.bands, s.shift);
    if (s.turn < 1.0f) {
        float was[kVoiceBands];
        share(loud, was, s.bandsWas, s.shift);
        for (int k = 0; k < kVoiceBands; ++k) out[k] = was[k] + s.turn * (out[k] - was[k]);
    }
    return sum;
}

float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float x[kHalf], carrier[kHalf], out[kHalf];
    const int h = n >> 1;
    const float per = (float)h * (1.0f / 16.0f), inH = 1.0f / (float)h;   // glides a block of 32
    float ap = 0.0f, hp = 0.0f, last = s.last;
    for (int i = 0; i < h; ++i) {
        const float v = 0.25f * (l[2 * i] + r[2 * i] + l[2 * i + 1] + r[2 * i + 1]);
        x[i] = v;
        ap += fabsf(v);
        hp += fabsf(v - last);
        last = v;
        out[i] = 0.0f;
    }
    s.last = last;
    const float level = ap * inH;
    s.all += 0.12f * per * (level - s.all);
    s.high += 0.12f * per * (hp * inH - s.high);
    // ... climbing far slower under what is let in, so that a soft held note is no hum
    s.floor = fminf(fminf(s.floor * (s.open > 0.5f ? 1.00002f : 1.0004f) + 1e-8f, fmaxf(level, kFloorLo)), kFloorHi);
    // Before the bands, so that AFTERGLOW rings on over silence
    const bool heard = level > 3.0f * s.floor + 0.0003f;
    if (heard && s.quiet) tune(s);
    const float was = s.open;
    s.open += (heard ? 0.35f : 0.03f) * per * ((heard ? 1.0f : 0.0f) - was);
    const float dOpen = (s.open - was) * inH;
    for (int i = 0; i < h; ++i) x[i] *= was + dOpen * (float)(i + 1);
    // an s or a t: more of it above than in it
    const float want = fminf(1.0f, fmaxf(0.0f, 1.8f * s.high / (s.all + 1e-4f) - 1.1f));
    s.sib += 0.35f * per * (want - s.sib);

    for (float& c : carrier) c = 0.0f;
    for (int k = 0; k < Place::kNotes; ++k) {
        // a hair apart
        const float to = 440.0f * 2.0f / 44100.0f * (1.0f + 0.0022f * ((float)k - 1.5f)) *
            lean::fastExp2(((float)sung(s, k) - 69.0f) * (1.0f / 12.0f));
        s.inc[k] = s.inc[k] > 0.0f ? s.inc[k] + 0.08f * per * (to - s.inc[k]) : to;
        saw(s.phase[k], s.inc[k], carrier, h);
    }
    uint32_t noise = s.noise;
    const float air = (0.12f + 3.2f * s.hiss * s.sib) * (1.0f / 2147483648.0f), buzz = 0.5f * (1.0f - 0.7f * s.sib);
    for (int i = 0; i < h; ++i) {
        noise = noise * 1664525u + 1013904223u;
        carrier[i] = buzz * carrier[i] + air * (float)(int32_t)noise;
    }
    s.noise = noise;

    // the lighter way: every second band rests, as loud as its neighbours. It fades over the block in which the way
    // changes and rests with empty filters, so none comes back with an old sound
    const bool rested = s.rests;
    const int step = s.lite && rested ? 2 : 1;
    float from[kVoiceBands], to[kVoiceBands];
    if (s.turn >= 1.0f && s.bands != s.bandsNext) {
        s.bandsWas = s.bands;
        s.bands = s.bandsNext;
        s.turn = 0.0f;
    }
    shares(s, from);
    for (int k = 0; k < kVoiceBands; k += step) hear(s.band[k], kPass[k], x, h, s.fall);
    for (int k = 1; s.lite && k < kVoiceBands; k += 2)
        s.band[k].loud = 0.5f * (s.band[k - 1].loud + s.band[k + 1].loud);
    s.shift += 0.05f * per * ((float)s.mouth * kMouthStep - s.shift);
    s.turn = fminf(1.0f, s.turn + 0.02f * per);
    s.quiet = shares(s, to) < 1e-4f;
    for (int k = 1; k < kVoiceBands; k += 2) {
        if (rested) from[k] = 0.0f;
        if (s.lite) to[k] = 0.0f;
    }
    for (int k = 0; k < kVoiceBands; k += step) sing(s.band[k], kPass[k], carrier, out, h, from[k], to[k]);
    if (s.lite && !rested)
        for (int k = 1; k < kVoiceBands; k += 2) s.band[k].voice = s.band[k].saws = {};
    s.rests = s.lite;

    const float g0 = s.match.gain;
    s.match.step(n, 0.05f);
    const float dg = (s.match.gain - g0) * inH, dw = kLoud * 0.15f * (float)((int)s.lite - (int)rested) * inH;
    float pk = 0.0f, lastOut = s.lastOut, gain = g0, whole = kLoud * (rested ? 1.15f : 1.0f);
    for (int i = 0; i < h; ++i) {
        whole += dw;
        const float y = out[i] * whole;
        if (!(i & 1)) s.match.hear(x[i], y);
        gain += dg;
        const float now = y * gain;
        pk = fmaxf(pk, fabsf(now));
        ol[2 * i] = or_[2 * i] = 0.5f * (lastOut + now);
        ol[2 * i + 1] = or_[2 * i + 1] = lastOut = now;
    }
    s.lastOut = lastOut;
    return pk + 0.0f * (s.all + s.high + s.floor + s.open + s.match.in + s.match.out);
}
// k: a band's light; then how loud the voice is, how much of it hisses; then the notes sung over 128
float level(const void* p, int k) {
    const State& s = *(const State*)p;
    if (k < kVoiceBands) return s.band[k].loud * kPass[k].loud;
    if (k == kVoiceLoud) return s.all * s.open;
    if (k == kVoiceHiss) return s.sib * s.open;
    return k < kVoiceNotes + Place::kNotes ? (float)sung(s, k - kVoiceNotes) * (1.0f / 128.0f) : 0.0f;
}
float cost(const int16_t*) { return 2.1f; }
float liteCost(const int16_t*) { return 1.5f; }
const Preset kPresets[] = {
    // WET, MODEL, CHORD, VALVES, VOICE, STATIC, AFTERGLOW
    {"ON THE AIR", {1000, 0, OfSong, 11, 2, 400, 300}},     {"ROBOT", {1000, 0, OfSong, 4, 2, 200, 150}},
    {"BIG VOICE", {1000, 0, OfSong, 11, 0, 300, 400}},      {"SMALL VOICE", {900, 0, OfSong, 11, 4, 600, 250}},
    {"AFTER MIDNIGHT", {600, 0, OfSong, 9, 2, 300, 900}},   {"DRUMS THAT SING", {800, 0, OfSong, 11, 3, 700, 450}},
    {"PLAY THE WORDS", {1000, 0, OfLane, 11, 2, 500, 200}},
};
}   // namespace
extern const EffectDesc kShortwave;
constexpr EffectDesc kShortwave = {
    core::unit::LaneShortwave,
    "SHORTWAVE",
    kDefs,
    kParams,
    kPages,
    1,
    Mix::Power,
    sizeof(State),
    0,
    1.0f,
    {{VALVES, 8}, {VOICE, kMouths - 1}, {STATIC, 1000}, {AFTERGLOW, 1000}, {kNoValue, 0}},
    start,
    set,
    process,
    cost,
    kPresets,
    sizeof(kPresets) / sizeof(kPresets[0]),
    false,
    lite,
    liteCost,
    nullptr,
    nullptr,
    real,
    place,
    level,
    true};
}   // namespace lane
}   // namespace fx
