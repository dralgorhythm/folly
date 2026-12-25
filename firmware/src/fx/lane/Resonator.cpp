#include "app/Theory.h"
#include "core/Cold.h"
#include "fx/lane/Resonator.h"
#include "lean/LeanDsp.h"

// RESONATOR for one lane: four strings tuned to a chord of the song's key, and what the lane plays strikes them all. A hat, a snare or a noise sings the
// chord. Each string is a short echo that feeds itself: its length is the note, how much comes back is RING, and a one-pole in the way back is TONE.
// STRINGS come back as they were, all harmonics; PIPES come back turned over at half the length: the odd ones alone, hollow.
//
// NOTE and CHORD are steps of the scale, so nothing they reach is out of key. A string that changes its note is read at both lengths while one fades into
// the other: what rings goes on, at the new note.
namespace fx {
namespace lane {
static constexpr int kSeven = 7;
// How many semitones over the key `step` steps of its scale are. No scale is set: MAJOR's, as its chords are. A scale of five or six has no step for every
// one of a chord's seven, so a step in the chord takes the next one up
static constexpr int kMajor = 1;   // app/Theory.h kScales' row
int scaleRow(const Song& song) { return song.scale > 0 && song.scale < app::kScaleCount ? song.scale : kMajor; }
static int stepsIn(int row) { return app::kScales[row].count; }
int semis(int row, int step) {
    const int n = stepsIn(row);
    int oct = 0;
    while (step < 0) { step += n; --oct; }
    while (step >= n) { step -= n; ++oct; }
    return 12 * oct + app::kScales[row].deg[step];
}
int chordStep(int row, int seventh) { return (seventh / kSeven) * stepsIn(row) + ((seventh % kSeven) * stepsIn(row) + kSeven - 1) / kSeven; }

namespace {

enum Param : uint8_t { NOTE = kOwn, CHORD, RING, TONE, WIDTH, LOW_CUT, kParams };
enum Model { STRINGS, PIPES, kModels };
const char* const kModelNames[] = {"STRINGS", "PIPES"};
const char* const kChordNames[] = {"UNISON", "OCTAVES", "FIFTHS", "SUS", "TRIAD", "SEVENTH", "NINTH", "WIDE"};
constexpr int kOct = kSeven;   // steps of a scale of seven to the octave: how kSteps is written
constexpr uint8_t kSteps[][kStrings] = {{0, 0, 0, 0}, {0, 7, 14, 7}, {0, 4, 7, 11}, {0, 3, 4, 7}, {0, 2, 4, 7}, {0, 2, 4, 6}, {0, 4, 6, 8}, {0, 4, 9, 14}};   // count-ok: the chords
constexpr int kChords = (int)(sizeof(kSteps) / sizeof(kSteps[0]));
static_assert(kChords == (int)(sizeof(kChordNames) / sizeof(kChordNames[0])), "a name for every chord");
constexpr int kNotes = 21;   // three octaves of seven steps
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, kModels - 1, STRINGS, core::Display::List, 0, kModelNames},
    {"NOTE", -kOct, kNotes - kOct, 0, core::Display::Plain, core::kLive, nullptr},
    {"CHORD", 0, kChords - 1, 4, core::Display::List, core::kLive, kChordNames},   // count-ok: TRIAD
    {"RING", 0, 1000, 550, core::Display::Permille, core::kLive, nullptr},
    {"TONE", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
    {"WIDTH", 0, 1000, 600, core::Display::Permille, 0, nullptr},
    {"LOW CUT", 0, 1000, 400, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[kModels][cap::kPageKnobs] = {{NOTE, CHORD, RING, TONE, WIDTH, kNoValue, LOW_CUT, WET}, {NOTE, CHORD, RING, TONE, WIDTH, kNoValue, LOW_CUT, WET}};

constexpr int kRing = 1024, kMask = kRing - 1, kStep = kRing + 72;   // floats a string; the gap keeps the four off the same lines of the cache
constexpr int kFade = 128;                                           // samples from one note to the next
constexpr int kBit = 8;                                              // samples in one go while a string moves: fewer than the shortest
constexpr int kMost = 64;                                            // samples in one process()
constexpr float kPan[kStrings] = {-0.35f, 0.75f, -1.0f, 1.0f};       // at full WIDTH; the last two as far out as each other
constexpr float kDetune[kStrings] = {1.0f, 1.0029f, 0.9971f, 1.0058f};   // UNISON: 5 and 10 cents
constexpr float kStrike = 0.5f * (float)kStrings;   // the blow itself: with half of it a string stands a quarter turn from what it does not sing, and WET mixes them without a hole
constexpr float kAlone = 0.25f, kLonger = 1.4f;       // kLonger: the highs go first and the scales take a little, so the strings are set to ring longer than RING says and are heard to do what it says
constexpr float kLoud = 1.0f, kOver = 1.0f;                       // its peaks against the peaks of what strikes it
constexpr int kLook = 4;                                              // the scales look at one sample in so many
constexpr float kEar = 0.068f;                                       // a one-pole at 120 Hz, every kLook samples
constexpr float kRootHz = 130.813f;                                  // C, the octave under the middle one: where NOTE is 0

struct String {
    float len, to, g, gTo, b, bTo, lp;
    float back(float turn) const { return turn * g * (1.0f - b); }
    void glide(float ease) { g += ease * (gTo - g); b += ease * (bTo - b); }
    bool still() const { return len == to && fabsf(gTo - g) < 1e-6f && fabsf(bTo - b) < 1e-5f; }
};   // len: samples; g: what comes back; b: the one-pole
struct State {
    String s[kStrings];
    float sr, cut, cutTo, hp, soft, softTo, lp, earIn, earOut, width, widthTo, level, levelTo, loud, in, out, top, high;   // in, out: how strong it was lately, top, high: the peaks of both
    // soft: the hammer, a one-pole as TONE has it; earIn, earOut: both are weighed without their lowest notes, as an ear does, to come out as loud as it went in
    float next;            // the length the string that is changing its note goes to
    int16_t w, fade;       // fade: samples it still has to go
    int8_t changing, note;   // note: NOTE as it plays, with its mover on it
    float heard[kStrings];   // how strong each string sounds now, for its page
    bool turned, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "RESONATOR's state");

void start(void* p, void*, float sr) { ((State*)p)->sr = sr; }

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case RING: return {expo(v[RING], 0.08f, 8.0f), In::Sec};
        case LOW_CUT: return {expo(v[LOW_CUT], 20.0f, 1500.0f), In::Hz};
        default: return {};
    }
}

int semisUp(const int16_t* v, const Song& song, int k) {
    const int row = scaleRow(song);
    return song.key + semis(row, v[NOTE] + chordStep(row, kSteps[v[CHORD]][k]));
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    const float t60 = kLonger * real(v, RING).x, hf = 0.000965f / expo(v[TONE], 0.015f, 1.5f);   // (what the one-pole has to take for 4 kHz to be gone in that long)
    s.turned = v[MODEL] == PIPES;
    s.note = (int8_t)v[NOTE];
    float noise = 0.0f;
    for (int k = 0; k < kStrings; ++k) {
        String& t = s.s[k];
        const float hz = kRootHz * lean::fastExp2((float)semisUp(v, song, k) * (1.0f / 12.0f)) * (v[CHORD] == 0 ? kDetune[k] : 1.0f);
        float whole = s.sr / hz * (s.turned ? 0.5f : 1.0f);
        while (whole < 2.0f * (float)kBit) whole *= 2.0f;   // (over about 2.7 kHz: an octave down)
        // the one-pole is late by b / (1 - b) and the read between two points takes a little off the top itself
        const float q = fmaxf(hf * whole, 0.02f), b = (2.0f * q + 1.0f - sqrtf(4.0f * q + 1.0f)) / (2.0f * q);
        t.to = whole - b / (1.0f - b);
        t.bTo = b;
        t.gTo = lean::fastExp2(-9.9658f * whole / (t60 * s.sr));
        noise += 1.0f / (1.0f - t.gTo * t.gTo * (1.0f - b));
    }
    s.levelTo = lean::fastExp2(-0.5f * lean::fastLog2(noise));
    s.widthTo = (float)v[WIDTH] * 0.001f;
    s.cutTo = corner(real(v, LOW_CUT).x, s.sr);
    s.softTo = corner(expo(v[TONE], 700.0f, 20000.0f), s.sr);
    if (s.set) return;
    s.set = true;
    s.cut = s.cutTo; s.soft = s.softTo; s.width = s.widthTo; s.level = s.loud = s.levelTo;
    for (String& t : s.s) { t.len = t.to; t.g = t.gTo; t.b = t.bTo; }
    s.in = s.out = 1e-7f;
}

struct Out { const float* in; float *mid, *side; float turn, width; };
struct Head { float f, was; const float* at; };   // where a string is read: `f` of the way from `at` to the sample before it, which is `was`
inline Head headAt(const float* ring, float len, int w) {
    const int far = (int)len;
    return {len - (float)far, ring[(w - far - 1) & kMask], ring + ((w - far) & kMask)};
}

// All four strings over n samples from ring's place w, at once: one after the other, the sums would be read and written again for each.
void run(String* s, float* ring, int w, Head* from, const Out& io, int i, int n) {
    const float *x0 = from[0].at, *x1 = from[1].at, *x2 = from[2].at, *x3 = from[3].at;
    float *q0 = ring + w, *q1 = q0 + kStep, *q2 = q1 + kStep, *q3 = q2 + kStep;
    const float f0 = from[0].f, f1 = from[1].f, f2 = from[2].f, f3 = from[3].f;
    const float g0 = s[0].back(io.turn), g1 = s[1].back(io.turn), g2 = s[2].back(io.turn), g3 = s[3].back(io.turn), b0 = s[0].b, b1 = s[1].b, b2 = s[2].b, b3 = s[3].b;
    const float p0 = kPan[0] * io.width, p1 = kPan[1] * io.width, p2 = kPan[2] * io.width;
    float lp0 = s[0].lp, lp1 = s[1].lp, lp2 = s[2].lp, lp3 = s[3].lp, a0 = from[0].was, a1 = from[1].was, a2 = from[2].was, a3 = from[3].was;
    const auto read = [](const float*& x, float& was, float f) { const float d = *x++, v = d + f * (was - d); was = d; return v; };
    for (n += i; i < n; ++i) {
        const float in = io.in[i];
        lp0 = g0 * read(x0, a0, f0) + b0 * lp0;
        lp1 = g1 * read(x1, a1, f1) + b1 * lp1;
        lp2 = g2 * read(x2, a2, f2) + b2 * lp2;
        lp3 = g3 * read(x3, a3, f3) + b3 * lp3;
        *q0++ = in + lp0; *q1++ = in + lp1; *q2++ = in + lp2; *q3++ = in + lp3;
        io.mid[i] = kStrike * in + (lp0 + lp1) + (lp2 + lp3);
        io.side[i] = p0 * lp0 + p1 * lp1 + p2 * (lp2 - lp3);
    }
    s[0].lp = lp0; s[1].lp = lp1; s[2].lp = lp2; s[3].lp = lp3;
    from[0].at = x0; from[1].at = x1; from[2].at = x2; from[3].at = x3;
    from[0].was = a0; from[1].was = a1; from[2].was = a2; from[3].was = a3;
}

// A string on its way to another note, read ahead of the block: both lengths, one fading into the other
void cross(const float* ring, int w, float len, float to, float fade, float* out, int n) {
    Head a = headAt(ring, len, w), b = headAt(ring, to, w);
    for (int i = 0; i < n; ++i) {
        const float x = *a.at++, z = *b.at++, y = x + a.f * (a.was - x);
        out[i] = y + fade * fade * (3.0f - 2.0f * fade) * (z + b.f * (b.was - z) - y);
        a.was = x;
        b.was = z;
        fade += 1.0f / (float)kFade;
    }
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float in[kMost], mid[kMost], side[kMost], e = 0.0f, o = 0.0f, high = 0.0f, top = 0.0f;
    float hp = s.hp, lp = s.lp, ei = s.earIn, eo = s.earOut;
    const float ease = (float)n * (1.0f / 1024.0f), inv = 1.0f / (float)n;
    s.cut += ease * (s.cutTo - s.cut);
    s.level += ease * (s.levelTo - s.level);
    const float dsoft = ease * (s.softTo - s.soft) * inv, cut = s.cut;
    float soft = s.soft;
    s.soft += ease * (s.softTo - s.soft);
    for (int i = 0; i < n; ++i) {
        const float v = 0.5f * (l[i] + r[i]);
        hp += cut * (v - hp);
        soft += dsoft;
        lp += soft * (v - hp - lp);
        in[i] = lp;
        if (i % kLook) continue;
        ei += kEar * (v - ei);
        e += (v - ei) * (v - ei);
        top = fmaxf(top, fabsf(v));
    }
    s.hp = hp; s.lp = lp; s.earIn = ei;
    bool moving = s.fade || fabsf(s.widthTo - s.width) > 1e-4f;   // (a fade is mixed in `mixed`, a piece at a time, also when its string is still again)
    for (const String& t : s.s) moving = moving || !t.still();
    Out io = {in, mid, side, s.turned ? -1.0f : 1.0f, s.width};
    for (int i = 0, m; i < n; i += m) {
        float* const ring = (float*)line;
        Head from[kStrings];
        float mixed[kBit];
        m = kRing - s.w < n - i ? kRing - s.w : n - i;   // up to here nothing goes round
        if (moving) m = m < kBit ? m : kBit;
        const auto upTo = [&](const float* at, int k) { const int left = (int)(ring + k * kStep + kRing - at); m = m < left ? m : left; };
        for (int k = 0; k < kStrings; ++k) {
            String& t = s.s[k];
            if (s.fade == 0 && t.len != t.to) { s.fade = kFade; s.changing = (int8_t)k; s.next = t.to; }   // one after another, as a strum
            from[k] = headAt(ring + k * kStep, t.len, s.w);
            upTo(from[k].at, k);
            if (s.fade && s.changing == k) upTo(headAt(ring + k * kStep, s.next, s.w).at, k);
        }
        if (moving) {
            const float by = (float)m * (1.0f / 1024.0f);
            for (String& t : s.s) t.glide(by);
            io.width = s.width += 0.25f * by * (s.widthTo - s.width);
        }
        if (s.fade) {
            const int k = s.changing;
            cross(ring + k * kStep, s.w, s.s[k].len, s.next, 1.0f - (float)s.fade * (1.0f / (float)kFade), mixed, m);
            from[k] = {0.0f, 0.0f, mixed};
        }
        run(s.s, ring, s.w, from, io, i, m);
        s.w = (int16_t)((s.w + m) & kMask);
        if (s.fade && (s.fade = (int16_t)(s.fade - m)) <= 0) { s.fade = 0; s.s[s.changing].len = s.next; }
    }
    for (int i = 0; i < n; i += kLook) {
        const float m = mid[i], d = side[i];
        eo += kEar * (m - eo);
        o += (m - eo) * (m - eo) + d * d;
        high = fmaxf(high, fabsf(m) + fabsf(d));
    }
    s.earOut = eo;
    // What rings on alone counts for less, and nothing is forgotten while it does: the next hit is weighed the same whenever it comes
    const float slow = (float)n * (1.0f / 22050.0f), now = o * (float)kLook * s.level * s.level * inv, came = e * (float)kLook * inv;
    if (came > 3e-3f * s.in) {
        s.out += slow * (now - s.out);
        s.in += slow * (came - s.in);
    } else {
        s.out += kAlone * slow * now;
    }
    s.top = fmaxf(top, s.top * (1.0f - (float)n * (1.0f / 44100.0f)));
    s.high = fmaxf(high, s.high * (1.0f - (float)n * (1.0f / 8820.0f)));
    const float to = fminf(kLoud * s.level * lean::fclamp(sqrtf((s.in + 1e-9f) / (s.out + 1e-9f)), 0.1f, 4.0f), kOver * s.top / (s.high + 1e-9f));
    const float by = (to - s.loud) * (1.0f / 128.0f);
    float loud = s.loud;
    s.loud += by * (float)n;
    for (int i = 0; i < n; ++i) {
        loud += by;
        const float m = loud * mid[i], d = loud * side[i];
        ol[i] = m - d;
        or_[i] = m + d;
    }
    for (int k = 0; k < kStrings; ++k) s.heard[k] = fmaxf(fabsf(s.s[k].lp) * loud, 0.97f * s.heard[k]);   // (one sample a block is enough for a picture)
    return fmaxf(loud, s.loud) * high + 0.0f * (o + hp);
}

float level(const void* p, int k) { return k >= 0 && k < kStrings ? ((const State*)p)->heard[k] : 0.0f; }

float noteAt(const void* p) { return (float)(((const State*)p)->note + kOct) * (1.0f / (float)kNotes); }   // NOTE on its travel

float cost(const int16_t*) { return 0.93f; }   // 0.89 to 1.00 on the emulator with its slow memory counted (tests/qemu/lane_costs.cpp), until the board has timed it (#1239)

const Preset kPresets[] = {
    // WET, MODEL, NOTE, CHORD, RING, TONE, WIDTH, LOW CUT
    {"SINGING HATS", {600, STRINGS, 7, 4, 600, 550, 700, 500}},   // count-ok: values, as the rows below
    {"HOLLOW PIPES", {550, PIPES, 0, 2, 450, 450, 400, 400}},
    {"GLASS NINTH", {600, STRINGS, 7, 6, 700, 900, 1000, 600}},
    {"LOW DRONE", {500, STRINGS, -7, 1, 850, 350, 500, 300}},
};

}  // namespace

DBOY_COLD void stringNotes(const int16_t* v, const Song& song, uint8_t* notes) {
    for (int k = 0; k < kStrings; ++k) notes[k] = (uint8_t)(kRootNote + semisUp(v, song, k));
}

extern const EffectDesc kResonator;
constexpr EffectDesc kResonator = {
    core::unit::LaneResonator, "RESONATOR", kDefs, kParams, kPages, kModels, Mix::Power, sizeof(State), kStrings * kStep * sizeof(float), 0.1f,
    {{NOTE, kOct}, {RING, 1000}, {TONE, 1000}, {CHORD, kChords - 1}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, noteAt, real, nullptr, level};
static_assert(fitsCaps(kResonator), "RESONATOR fits its unit");

}  // namespace lane
}  // namespace fx
