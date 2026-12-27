#include "core/Cold.h"
#include "core/Random.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// STUTTER for one lane: the end of every EVERY is caught. Its first SIZE plays as it comes, then comes again and again until EVERY is over; the rest of
// the time the lane goes through untouched. LUCK is how often a catch comes off: the dice fall the same way after every PLAY. A catch that finds nothing repeats the lane's last hit. While the song stands still, a hit is caught at once.
//
// The line is a stereo ring of the lane. It stands still while a slice of it repeats, so a long catch never writes over what it plays. Every seam is one
// crossfade of kFade samples that ends where the new part begins, so a hit on the line keeps its attack.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { SIZE = kOwn, EVERY, LENGTH, SPEED, FADE, TONE, LUCK, kParams };
enum Speed { AS_IT_IS, HALF, BACK, FALL, RISE };

const char* const kModelNames[] = {"STUTTER"};
const char* const kSizes[] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/64"};
const float kSizeBeats[] = {1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 0.0625f};
const char* const kEverys[] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS", "4 BARS"};
const float kEveryBeats[] = {1, 2, 4, 8, 16};   // each goes into kPlaceBeats
const char* const kLengths[] = {"1/2 BEAT", "1 BEAT", "2 BEATS", "3 BEATS", "1 BAR"};
const float kLengthBeats[] = {0.5f, 1, 2, 3, 4};
const char* const kSpeeds[] = {"1X", "HALF", "BACK", "FALL", "RISE"};
template <class T, int N> constexpr int last(const T (&)[N]) { return N - 1; }

const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"SIZE", 0, last(kSizes), 3, core::Display::List, core::kLive, kSizes},   // count-ok: rows of the lists, here and below
    {"EVERY", 0, last(kEverys), 2, core::Display::List, 0, kEverys},
    {"LENGTH", 0, last(kLengths), 1, core::Display::List, core::kLive, kLengths},
    {"SPEED", 0, last(kSpeeds), AS_IT_IS, core::Display::List, 0, kSpeeds},
    {"FADE", 0, 1000, 150, core::Display::Permille, core::kLive, nullptr},
    {"TONE", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"LUCK", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{SIZE, EVERY, LENGTH, SPEED, FADE, TONE, LUCK, WET}};

constexpr uint32_t kRing = 32768, kMask = kRing - 1;   // frames of two int16
constexpr int kFade = 64;                 // samples
constexpr float kFaded = 0.65f;           // what FADE at full takes from each repeat
constexpr float kOnset = 3.0f, kLeast = 1e-3f, kNothing = 0.25f;   // a hit is this far over what was there, and no less than kNothing of the hits before it; a slice as far under the last hit holds nothing
constexpr float kHush = 0.01f;            // the ring takes nothing this far under the last hit: it holds what sounds, and so reaches further back
constexpr int kNever = 1 << 30, kMostRun = 64;   // samples: no time soon; the longest process()

struct Head { uint32_t from; float pos, rate, gain; };   // it reads the ring at from + pos
enum Mode : uint8_t { OPEN, FIRST, LOOP };
struct State {
    float sr, beatsEach;                  // beats a sample
    float size, every, length;            // beats
    float fade, tone, toneTo;
    int32_t speed;
    uint32_t rec, mark, from;             // frames recorded; the last hit's first; the slice's first
    float markPeak, env, firstPeak;
    Head head, old;
    float lp[2];   // count-ok: both sides
    float next;                           // samples from the catch's start to the next repeat's
    int32_t at, end, len;                 // samples: since the catch's start, its whole length, the slice's
    int32_t xf, tail;                     // samples left of the crossfade; of recording, once a slice is caught
    float beat, expect;                   // where this block starts, and where the last one said it would
    int8_t done;                          // the EVERY whose catch has been, -1: none
    Mode mode;
    bool oldDry, marked, hush, playing, set;
    int16_t luck;                         // of 1000
    uint16_t rolls;                       // the catches there might have been since PLAY
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "STUTTER's state");

void start(void* p, void*, float sr) { State& s = *(State*)p; s.sr = sr; s.done = -1; }

DBOY_COLD Real real(const int16_t* v, int k) {
    if (k == TONE) return {expo(v[TONE], 300.0f, 20000.0f), In::Hz};
    return {k == SIZE ? kSizeBeats[v[k]] : k == EVERY ? kEveryBeats[v[k]] : k == LENGTH ? kLengthBeats[v[k]] : 0.0f, In::None};   // (in beats, for the page: a knob shows its list's word)
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    s.beatsEach = fmaxf(song.bpm, 20.0f) / (60.0f * s.sr);
    s.size = kSizeBeats[v[SIZE]];
    while (s.size / s.beatsEach > (float)(kRing - 1024u)) s.size *= 0.5f;   // (a quarter under 84 BPM: an eighth, which is still in time)
    s.every = kEveryBeats[v[EVERY]];
    s.length = fminf(kLengthBeats[v[LENGTH]], s.every);
    s.speed = v[SPEED];
    s.fade = 1.0f - kFaded * 0.001f * (float)v[FADE];
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.luck = v[LUCK];
    if (!s.set) s.tone = s.toneTo;
    s.set = true;
}

// What was asked for and what was there: a slice as long as SIZE, or as much of it as was caught
float sliceOf(const State& s) { return fminf(s.size / s.beatsEach, (float)s.len); }

// Whether a catch doesn't come off: LUCK, and the dice of that one since PLAY
bool fails(const State& s, uint16_t roll) { return (int)(core::mix32(roll * 0x9e3779b9u) % 1000u) >= s.luck; }

DBOY_COLD void begin(State& s, float beats) {
    s.end = (int32_t)(beats / s.beatsEach);
    if (s.end < 8 * kFade) return;   // (it came in at the catch's very end)
    if (fails(s, ++s.rolls)) return;
    s.mode = FIRST;
    s.at = 0;
    s.from = s.rec;
    s.firstPeak = 0.0f;
    s.len = (int32_t)fminf(s.size / s.beatsEach, 0.5f * (float)s.end);   // (once more at least)
    s.next = (float)s.len;
}

// The next repeat, kFade samples ahead of its time
DBOY_COLD void again(State& s) {
    s.oldDry = s.mode == FIRST;
    if (s.oldDry) {
        s.head.gain = s.fade;
        if (s.firstPeak < kNothing * s.markPeak) {
            if (!s.marked || s.rec - s.mark > kRing - 8u * (uint32_t)kFade) { s.mode = OPEN; return; }   // nothing to repeat: what comes is let through
            s.from = s.mark;
            s.head.gain = 1.0f;
        }
        s.mode = LOOP;
        s.tail = 4 * kFade;
        s.lp[0] = s.lp[1] = 0.0f;
    } else {
        s.old = s.head;
        s.head.gain *= s.fade;
    }
    const float slice = sliceOf(s), share = s.next / (float)s.end;
    s.head.from = s.from;
    s.head.rate = s.speed == HALF ? 0.5f : s.speed == BACK ? -1.0f : s.speed == FALL ? 1.0f - 0.5f * share : s.speed == RISE ? 0.5f + 0.5f * share : 1.0f;
    s.head.pos = s.speed == BACK ? (float)((int)slice - kFade - 1) : -s.head.rate * (float)kFade;
    s.next += slice;
    s.xf = kFade;
}

DBOY_COLD void letGo(State& s) {
    if (s.mode == LOOP) { s.old = s.head; s.oldDry = false; s.xf = kFade; }
    s.mode = OPEN;
}

DBOY_COLD void place(void* p, const Place& at) {
    State& s = *(State*)p;
    float off = at.beat - s.expect;
    if (off < -0.5f * kPlaceBeats) off += kPlaceBeats;
    if (at.playing != s.playing || (at.playing && fabsf(off) > 0.05f)) {   // PLAY, STOP, or it has slept: what it knows is old
        letGo(s);
        s.marked = false;
        s.done = -1;
        s.rolls = 0;
    }
    s.playing = at.playing;
    s.beat = at.beat;
}

void read(Head& h, const int16_t* ring, float* l, float* r, int n) {
    const int whole = lean::floorInt(h.pos);
    if (h.rate == 1.0f || h.rate == -1.0f) {
        const int by = (int)h.rate;
        for (int i = 0, at = whole; i < n; ++i, at += by) {
            const int16_t* a = ring + 2 * ((h.from + (uint32_t)at) & kMask);
            l[i] = h.gain * load16(a[0]);
            r[i] = h.gain * load16(a[1]);
        }
    } else {
        float pos = h.pos;
        for (int i = 0; i < n; ++i, pos += h.rate) {
            const int k = lean::floorInt(pos);
            const float f = pos - (float)k;
            const int16_t *a = ring + 2 * ((h.from + (uint32_t)k) & kMask), *b = ring + 2 * ((h.from + (uint32_t)k + 1u) & kMask);
            l[i] = h.gain * ((1.0f - f) * load16(a[0]) + f * load16(b[0]));
            r[i] = h.gain * ((1.0f - f) * load16(a[1]) + f * load16(b[1]));
        }
    }
    h.pos += h.rate * (float)n;
}

// The ring's own seams, where it stood still for a while, are silent: `g` is the gain, `by` what it goes up or down by a sample, 0 to 1
void record(State& s, int16_t* ring, const float* l, const float* r, int n, float g, float by) {
    if (g >= 1.0f && by > 0.0f) by = 0.0f;   // all the way up, as it nearly always is
    if (by == 0.0f) for (int i = 0; i < n; ++i) {
        int16_t* const at = ring + 2 * ((s.rec + (uint32_t)i) & kMask);
        at[0] = store16(l[i]);
        at[1] = store16(r[i]);
    }
    else for (int i = 0; i < n; ++i) {
        int16_t* const at = ring + 2 * ((s.rec + (uint32_t)i) & kMask);
        const float x = fminf(g += by, 1.0f);
        at[0] = store16(x * l[i]);
        at[1] = store16(x * r[i]);
    }
    s.rec += (uint32_t)n;
}

constexpr float kStep = 1.0f / (float)kFade;
// From one part to the next, a side at a time: `x` is how far the new one has come. (`out` may be either)
__attribute__((noinline)) void cross(const float* old, const float* next, float* out, int n, float x) {
    for (int i = 0; i < n; ++i) { x += kStep; out[i] = old[i] + x * (next[i] - old[i]); }
}

// n samples with no seam to start in them. True: they are the lane's own, as they came
bool stretch(State& s, int16_t* ring, const float* l, const float* r, float* ol, float* or_, int n) {
    const bool loop = s.mode == LOOP;
    float wl[kMostRun], wr[kMostRun], bl[kMostRun], br[kMostRun];
    const int fading = s.xf < n ? s.xf : n;
    const float x0 = 1.0f - (float)s.xf * kStep;   // how far the new part has come
    if (!loop && fading == 0) {   // between two catches: it only listens
        if (s.mode != OPEN || !s.hush) record(s, ring, l, r, n, x0, kStep);
        if (ol != l) { memcpy(ol, l, sizeof(float) * (size_t)n); memcpy(or_, r, sizeof(float) * (size_t)n); }
        s.at += n;
        return true;
    }
    if (loop) {
        read(s.head, ring, wl, wr, n);
        if (fading > 0 && !s.oldDry) {
            read(s.old, ring, bl, br, fading);
            cross(bl, wl, wl, fading, x0);
            cross(br, wr, wr, fading, x0);
        }
    } else if (fading > 0) read(s.old, ring, wl, wr, fading);
    const int wet = loop ? n : fading;
    if (s.tone < 1.0f || s.toneTo < 1.0f) {
        float a = s.lp[0], b = s.lp[1];
        for (int i = 0; i < wet; ++i) { a += s.tone * (wl[i] - a); wl[i] = a; b += s.tone * (wr[i] - b); wr[i] = b; }
        s.lp[0] = a;
        s.lp[1] = b;
    }
    const int kept = loop ? (s.tail < n ? s.tail : n) : s.mode == OPEN && s.hush ? 0 : n;
    if (kept > 0) record(s, ring, l, r, kept, loop ? (float)s.tail * kStep : x0, loop ? -kStep : kStep);   // (before anything is written: the buffers may be the same)
    if (loop) s.tail -= kept;
    if (!loop) { cross(wl, l, wl, fading, x0); cross(wr, r, wr, fading, x0); }   // (`l` is the lane's own sound)
    else if (s.oldDry) { cross(l, wl, wl, fading, x0); cross(r, wr, wr, fading, x0); }
    s.xf -= fading;
    if (!loop) for (int i = fading; i < n; ++i) { wl[i] = l[i]; wr[i] = r[i]; }
    for (int i = 0; i < n; ++i) { ol[i] = wl[i]; or_[i] = wr[i]; }
    s.at += n;
    return false;
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    s.tone += (float)n * (1.0f / 1024.0f) * (s.toneTo - s.tone);
    if (fabsf(s.toneTo - s.tone) < 1e-4f) s.tone = s.toneTo;
    float pk = 0.0f, all = 0.0f;
    for (int i = 0; i < n; ++i) { pk = fmaxf(pk, fmaxf(fabsf(l[i]), fabsf(r[i]))); all += l[i] + r[i]; }
    const bool hit = s.mode == OPEN && pk > kOnset * s.env + kLeast && pk > kNothing * s.markPeak;
    if (hit) { s.mark = s.rec; s.markPeak = pk; s.marked = true; }
    else if (s.mode == OPEN) s.markPeak = fmaxf(s.markPeak * (1.0f - (float)n * (1.0f / 262144.0f)), pk);   // (forgotten in some 6 s: a lane may be turned down)
    s.hush = pk < kHush * s.markPeak;
    s.env = fmaxf(pk, s.env * (1.0f - (float)n * (1.0f / 4096.0f)));
    s.firstPeak = fmaxf(s.firstPeak, pk);

    int due = kNever;         // the sample a catch starts at
    float beats = s.length;   // and how much of it is left there
    if (s.mode == OPEN && !s.playing) due = hit ? 0 : kNever;
    if (s.mode == OPEN && s.playing) {
        const float lead = s.every - s.length, turn = s.beat - s.every * (float)(int)(s.beat / s.every);
        const int8_t now = (int8_t)(s.beat / s.every);
        if (turn < lead) s.done = -1;
        float to = lead - turn;
        if (to <= 0.0f && now != s.done) { due = 0; beats += to; s.done = now; }
        else {
            if (to <= 0.0f) to += s.every;
            const float at = to / s.beatsEach;
            if (at < (float)n) { due = (int)at; s.done = (int8_t)((s.beat + to + 0.001f) / s.every); if ((float)s.done * s.every >= kPlaceBeats) s.done = 0; }
        }
    }
    s.expect = s.beat + (float)n * s.beatsEach;
    if (s.expect >= kPlaceBeats) s.expect -= kPlaceBeats;

    bool own = true;
    for (int i = 0; i < n;) {
        if (i >= due) { begin(s, beats); due = kNever; }
        int to = s.mode == OPEN ? due - i : s.end - kFade - s.at;
        if (s.mode == LOOP || s.mode == FIRST) {
            const bool more = (int)s.next + 2 * kFade < s.end;
            const int again_ = (int)s.next - kFade - s.at;
            if (more && again_ <= 0) { again(s); continue; }
            if (to <= 0) { letGo(s); continue; }
            if (more && again_ < to) to = again_;
        }
        const int run = to < n - i ? to : n - i;
        own = stretch(s, (int16_t*)line, l + i, r + i, ol + i, or_ + i, run) && own;
        i += run;
    }
    float out = own ? pk : 0.0f;
    if (!own) for (int i = 0; i < n; ++i) out = fmaxf(out, fmaxf(fabsf(ol[i]), fabsf(or_[i])));
    return out + 0.0f * (all + s.lp[0] + s.lp[1]);   // (fmaxf drops what is not a number: this shows it)
}

float sweep(const void* p) { const State& s = *(const State*)p; return s.mode == OPEN ? 0.0f : fminf((float)s.at / (float)s.end, 1.0f); }

float level(const void* p, int k) { const State& s = *(const State*)p; return k == 0 && fails(s, (uint16_t)(s.rolls + 1)) ? 1.0f : 0.0f; }   // the next one will not come off: Tiny knows

float cost(const int16_t* v) { return v[SPEED] == FALL || v[SPEED] == RISE ? 0.79f : 0.66f; }   // (counted: a speed that glides, 0.75 to 0.83)

const Preset kPresets[] = {
    // WET, MODEL, SIZE, EVERY, LENGTH, SPEED, FADE, TONE, LUCK
    {"LAST BEAT", {1000, 0, 3, 2, 1, AS_IT_IS, 150, 1000, 1000}},   // count-ok: values, as the rows below
    {"GLITCH", {1000, 0, 5, 1, 0, AS_IT_IS, 0, 1000, 1000}},
    {"TAPE FALL", {1000, 0, 3, 3, 3, FALL, 100, 800, 1000}},
    {"BACKWARDS", {1000, 0, 1, 2, 2, BACK, 0, 1000, 1000}},
    {"SOMETIMES", {1000, 0, 5, 0, 0, AS_IT_IS, 250, 1000, 450}},
};

}  // namespace

extern const EffectDesc kStutter;
constexpr EffectDesc kStutter = {
    core::unit::LaneStutter, "STUTTER", kDefs, kParams, kPages, 1, Mix::Blend, sizeof(State), kRing * 2 * sizeof(int16_t), 3.0f,
    {{SIZE, last(kSizes)}, {LENGTH, last(kLengths)}, {FADE, 1000}, {TONE, 1000}, {LUCK, 1000}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, sweep, real, place, level};
static_assert(fitsCaps(kStutter), "STUTTER fits its unit");

}  // namespace lane
}  // namespace fx
