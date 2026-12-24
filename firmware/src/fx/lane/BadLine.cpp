#include "core/Cold.h"
#include "core/Half.h"
#include "core/Random.h"
#include "fx/lane/BadLine.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// BAD LINE for one lane: the message arrives, but not all of it. The song is cut into PIECEs and the lane's sound into eight bands, and by luck a band's piece
// goes missing (LOSS) or the last one that came through is stuck in its place (REPEAT). TOGETHER: how often all of them share one fate, a whole piece lost or stuck.
// SWIRL lets the upper bands swim between pieces, as a bad mp3 does. Under the lowest band nothing is lost: a kick keeps its floor.
//
// A band is found by a band pass and taken away from the sound, which leaves the rest in step with what came in: a lane with nothing missing comes through as it went in, nothing
// is late, and an open band costs nothing. A stuck band is the same sum with the kept piece in place of nothing. The luck is a draw for each piece
// of four bars, so a loop is broken the same way each time round, and LUCK deals again.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { LOSS = kOwn, REPEAT, PIECE, TOGETHER, SWIRL, TONE, LUCK, kParams };
const char* const kModelNames[] = {"BAD LINE"};
const char* const kPieces[] = {"1/64", "1/32", "1/16", "1/8", "1/4"};
const float kPieceBeats[] = {0.0625f, 0.125f, 0.25f, 0.5f, 1.0f};
constexpr int kLastPiece = (int)(sizeof(kPieces) / sizeof(kPieces[0])) - 1, kLucks = 16;
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"LOSS", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"REPEAT", 0, 1000, 250, core::Display::Permille, core::kLive, nullptr},
    {"PIECE", 0, kLastPiece, 2, core::Display::List, core::kLive, kPieces},   // count-ok: a sixteenth
    {"TOGETHER", 0, 1000, 250, core::Display::Permille, core::kLive, nullptr},
    {"SWIRL", 0, 1000, 350, core::Display::Permille, core::kLive, nullptr},
    {"TONE", 0, 1000, 850, core::Display::Permille, core::kLive, nullptr},
    {"LUCK", 1, kLucks, 1, core::Display::Plain, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{LOSS, REPEAT, PIECE, TOGETHER, SWIRL, TONE, LUCK, WET}};

using badline::kBands;
constexpr int kSteady = 4;   // the lowest kSteady of them don't swim
constexpr float kLowest = 175.0f, kApart = 1.78f, kWide = 0.8f;   // Hz, the middle of the first band; from one middle to the next; 1 / Q
constexpr uint32_t kRing = 65536, kMask = kRing - 1;   // samples of the lane's middle
constexpr int kFade = 256;                // samples a band takes to go or come. A piece starts so much early, and a hit on its line is whole
constexpr int kStep = 4;                  // samples the way out takes at a time
constexpr int kMostRun = 64;              // samples: the longest process()
constexpr int kHeld = 8;                  // pieces: the longest one is stuck
constexpr float kMostLost = 0.85f, kMostStuck = 0.9f;   // LOSS and REPEAT all the way up: something still comes through
constexpr float kSwim = 0.03f;            // seconds a band swims one way
constexpr float kQuiet = 1e-4f, kNewSec = 0.25f;   // while the song stands still, a hit after so much silence starts the count again: it is broken the same way each time

using badline::OPEN; using badline::STUCK; using badline::LOST;
struct Band { float a1, a2, g2, s1, s2, way, out, swim, swimTo; };   // the band pass (lean::Svf's); how far it is on its way out, and how much of it that takes, 0 to 1
struct State {
    Band band[kBands];
    float sr, beatsEach, piece, pieceTo;  // beats a sample; beats
    float beat, free, expect;
    badline::Odds odds;
    float swirl, tone, toneTo, level, levelTo, side, lp[3];   // count-ok: two one-poles on the middle, one on what the sides differ by
    uint32_t rec, mark, from;             // samples recorded; where this piece started, and the one that is stuck
    int32_t at, since, len, index, held, silent;   // samples into this piece, and since it was dealt; the stuck one's length; the piece's number; how long it is stuck, pieces; samples of silence
    int32_t swimIn;
    uint32_t swims;
    uint8_t fate[kBands];
    bool playing, known, kept, set;       // known: `mark` holds; kept: there is a piece to be stuck on
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "BAD LINE's state");

uint32_t draw(uint32_t luck, uint32_t piece, uint32_t what) { return core::mix32(core::mix32(luck * 0x9e3779b9u ^ piece) ^ what); }
float smooth(float x) { return x * x * (3.0f - 2.0f * x); }
float unit(uint32_t r) { return (float)(r >> 8) * (1.0f / 16777216.0f); }

DBOY_COLD void start(void* p, void*, float sr) {
    State& s = *(State*)p;
    s.sr = sr;
    s.index = -1;
    float hz = kLowest;
    for (Band& b : s.band) {
        const float g = lean::fastTanPi(hz / sr);
        b.a1 = 1.0f / (1.0f + g * (g + kWide));
        b.a2 = g * b.a1;
        b.g2 = 2.0f * g;
        hz *= kApart;
    }
}

DBOY_COLD Real real(const int16_t* v, int k) {
    if (k == TONE) return {expo(v[TONE], 700.0f, 20000.0f), In::Hz};
    return {k == PIECE ? kPieceBeats[v[PIECE]] : 0.0f, In::None};   // (in beats, for the page)
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    s.beatsEach = fmaxf(song.bpm, 20.0f) / (60.0f * s.sr);
    s.pieceTo = kPieceBeats[v[PIECE]];
    while (s.pieceTo / s.beatsEach > (float)(kRing / 2 - 1024)) s.pieceTo *= 0.5f;   // (a quarter under 84 BPM: an eighth, which is still in time)
    s.odds = badline::odds(v);
    s.swirl = (float)v[SWIRL] * 0.001f;
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.levelTo = 1.0f + 0.75f * s.odds.loss + 0.1f * s.swirl;   // what comes through makes up for a part of what does not
    if (s.set) return;
    s.set = true;
    s.piece = s.pieceTo;
    s.tone = s.toneTo;
    s.level = s.levelTo;
}

DBOY_COLD void place(void* p, const Place& at) {
    State& s = *(State*)p;
    if (at.playing) {
        float off = at.beat - s.expect;
        if (off < -0.5f * kPlaceBeats) off += kPlaceBeats;
        if (!s.playing || fabsf(off) > 0.05f) s.known = s.kept = false;   // PLAY, or it has slept: what it knows is old
        s.beat = at.beat;
    } else if (s.playing) { s.free = 0.0f; s.known = s.kept = false; }
    s.playing = at.playing;
}

// A piece begins
DBOY_COLD void deal(State& s, int index, int into) {
    if (!s.known) { s.swims = 0; s.swimIn = 0; }
    bool any = false;
    for (const uint8_t f : s.fate) any = any || f == STUCK;
    const uint32_t start = s.rec - (uint32_t)into;
    const int length = (int)(start - s.mark);
    if (!any || ++s.held >= kHeld || start - s.from + 2u * (uint32_t)length + kMostRun > kRing) {   // the piece that just ended is the next to be stuck on
        s.kept = s.known && length <= (int)(kRing / 2);
        s.from = s.mark;
        s.len = length;
        s.held = 0;
    }
    s.mark = start;
    s.known = true;
    s.index = index;
    s.at = into;
    s.since = 0;
    for (int k = 0; k < kBands; ++k) {
        const badline::Fate f = badline::dealt(s.odds, index, k);
        s.fate[k] = f == STUCK && !s.kept ? OPEN : f;
    }
}

// Every so often each upper band sets out for another place to swim to
DBOY_COLD void swim(State& s) {
    s.swimIn += (int32_t)(kSwim * s.sr);
    ++s.swims;
    for (int k = kSteady; k < kBands; ++k) {
        const float r = unit(draw(s.odds.luck, s.swims, 200u + (uint32_t)k));   // count-ok: away from the pieces' draws
        s.band[k].swimTo = r < 0.7f ? 0.0f : fminf(5.0f * (r - 0.7f), 1.0f);
    }
}

// Two bands at once over y, which takes half the work of one after the other. Of each, `h` goes; where `q` is 1, the kept sound's band comes in its place
struct Take { Band* b; float h, dh, q; };
template <bool kStuck>
void take(const Take& a, const Take& b, float* y, const float* kept, int n) {
    const float a1 = a.b->a1, a2 = a.b->a2, ga = a.b->g2, b1 = b.b->a1, b2 = b.b->a2, gb = b.b->g2, da = a.dh, db = b.dh, qa = a.q, qb = b.q;
    float s1 = a.b->s1, s2 = a.b->s2, t1 = b.b->s1, t2 = b.b->s2, ha = a.h, hb = b.h;
    const auto of = [](float in, float c1, float c2, float g2, float& z1, float& z2) {
        const float v = c1 * z1 + c2 * (in - z2);
        z2 += g2 * v;
        z1 = 2.0f * v - z1;
        return v;
    };
    for (int i = 0; i < n; i += 2) {
        ha += 2.0f * da;
        hb += 2.0f * db;
#pragma GCC unroll 2
        for (int j = i; j < i + 2; ++j) {
            const float k = kStuck ? kept[j] : 0.0f;
            float x = y[j];
            x -= ha * of(kStuck ? x - qa * k : x, a1, a2, ga, s1, s2);
            x -= hb * of(kStuck ? x - qb * k : x, b1, b2, gb, t1, t2);
            y[j] = x;
        }
    }
    a.b->s1 = s1; a.b->s2 = s2;
    b.b->s1 = t1; b.b->s2 = t2;
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    Half* const ring = (Half*)line;
    alignas(4) float mid[kMostRun], side[kMostRun], kept[kMostRun];
    float pk = 0.0f;
    for (int i = 0; i < n; i += 2) {
        const float a = 0.5f * (l[i] + r[i]), b = 0.5f * (l[i + 1] + r[i + 1]);
        mid[i] = a; side[i] = a - r[i];
        mid[i + 1] = b; side[i + 1] = b - r[i + 1];
        if (!s.playing) pk += a * a + b * b;
        store2(ring + ((s.rec + (uint32_t)i) & kMask), {a, b});
    }
    pk *= 1.0f / (float)n;
    if (!s.playing) {
        s.silent = pk < kQuiet * kQuiet ? s.silent + n : 0;
        if (pk >= kQuiet * kQuiet && s.free > 1e8f) { s.free = 0.0f; s.known = s.kept = false; }
        if ((float)s.silent > kNewSec * s.sr) s.free = 2e8f;   // (waits for a hit)
        s.beat = s.free > 1e8f ? 0.0f : s.free;
        s.free += (float)n * s.beatsEach;
        if (s.free >= kPlaceBeats && s.free < 1e8f) s.free -= kPlaceBeats;
    }
    float now = s.beat + (float)kFade * s.beatsEach;
    if (now >= kPlaceBeats) now -= kPlaceBeats;
    int index = (int)(now / s.piece);
    if (index != s.index && s.piece != s.pieceTo) { s.piece = s.pieceTo; index = (int)(now / s.piece); s.index = -1; }   // PIECE waits for the piece that plays
    if (index != s.index || !s.known) deal(s, index, s.known ? (int)((now - (float)index * s.piece) / s.beatsEach) & ~1 : 0);
    s.expect = s.beat + (float)n * s.beatsEach;
    if (s.expect >= kPlaceBeats) s.expect -= kPlaceBeats;
    if ((s.swimIn -= n) <= 0) swim(s);

    bool any = false;
    for (const uint8_t f : s.fate) any = any || f == STUCK;
    if (any) {
        const uint32_t from = s.from + (uint32_t)s.at;
        for (int i = 0; i < n; i += 2) { const Two t = load2(ring + ((from + (uint32_t)i) & kMask)); kept[i] = t.a; kept[i + 1] = t.b; }
        const int left = (int)(((float)(index + 1) * s.piece - now) / s.beatsEach), ends = left < s.len - s.at ? left : s.len - s.at;   // until this piece is over, or the one it is stuck on
        if (s.since < kFade || ends < n + kFade)
            for (int i = 0; i < n; ++i) { const int in = s.since + i, to = ends - i; kept[i] *= smooth(lean::fclamp((float)(in < to ? in : to) * (1.0f / (float)kFade), 0.0f, 1.0f)); }
    }
    s.at += n;
    s.since += n;

    const float most = (float)n * (1.0f / (float)kFade), swims = 0.25f * most, inv = 1.0f / (float)n, ease = (float)n * (1.0f / 512.0f);
    float open = 0.0f;
    Band none = {};
    Take two[2];   // count-ok: a pair
    int have = 0;
    const auto both = [&] {
        if (two[0].q + two[1].q > 0.0f) take<true>(two[0], two[1], mid, kept, n);
        else take<false>(two[0], two[1], mid, kept, n);
        have = 0;
    };
    for (int k = 0; k < kBands; ++k) {
        Band& b = s.band[k];
        const uint8_t f = s.fate[k];
        const float was = b.out, swim = b.swimTo * s.swirl, way = f == OPEN ? 0.0f : 1.0f;
        if (b.swim != swim || b.way != way) {
            b.swim += lean::fclamp(swim - b.swim, -swims, swims);
            b.way += lean::fclamp(way - b.way, -most, most);
            b.out = b.swim + smooth(b.way) * (1.0f - b.swim);
        }
        open += 1.0f - b.out;
        if (was == 0.0f && b.out == 0.0f) { b.s1 = b.s2 = 0.0f; continue; }
        two[have++] = {&b, kWide * was, kWide * (b.out - was) * inv, f == STUCK ? 1.0f : 0.0f};
        if (have == 2) both();   // count-ok: the two
    }
    if (have) { two[1] = {&none, 0.0f, 0.0f, 0.0f}; both(); }

    const float width0 = s.side, level0 = s.level;
    s.side = open * (1.0f / (float)kBands);
    s.level += ease * (s.levelTo - s.level);
    if (fabsf(s.levelTo - s.level) < 1e-5f) s.level = s.levelTo;
    const float tone0 = s.tone;
    s.tone += ease * (s.toneTo - s.tone);
    if (fabsf(s.toneTo - s.tone) < 1e-4f) s.tone = s.toneTo;
    const float dw = (s.side - width0) * inv, dg = (s.level - level0) * inv, dt = (s.tone - tone0) * inv;
    float w = width0, g = level0, t = tone0, out = 0.0f;
    float a = s.lp[0], b = s.lp[1], c = s.lp[2];
    for (int i = 0; i < n; i += kStep) {
        w += (float)kStep * dw; g += (float)kStep * dg; t += (float)kStep * dt;
        const float gw = g * w;
#pragma GCC unroll 8
        for (int k = i; k < i + kStep; ++k) {
            a += t * (g * mid[k] - a);
            b += t * (a - b);
            c += t * (gw * side[k] - c);
            ol[k] = b + c;
            or_[k] = b - c;
        }
        out = fmaxf(out, fabsf(b) + fabsf(c));
    }
    s.lp[0] = a; s.lp[1] = b; s.lp[2] = c;
    s.rec += (uint32_t)n;
    return out + 0.0f * (mid[0] + mid[n - 1] + s.lp[1]);   // (fmaxf drops what is not a number: this shows it)
}

// For its page: how much of band k comes through, 0 lost to 1; and from kBands on, whether it is stuck
DBOY_COLD float level(const void* p, int k) {
    const State& s = *(const State*)p;
    if (k < 0 || k >= 2 * kBands) return 0.0f;
    const bool stuck = s.fate[k % kBands] == STUCK;
    return k < kBands && !stuck ? 1.0f - s.band[k].out : stuck ? 1.0f : 0.0f;
}

float cost(const int16_t* v) { return v[REPEAT] == 0 ? 0.9f : 1.15f; }   // (counted: 0.78 and 1.07 to 1.19)

const Preset kPresets[] = {
    // WET, MODEL, LOSS, REPEAT, PIECE, TOGETHER, SWIRL, TONE, LUCK
    {"SNOW ON THE LINE", {1000, 0, 300, 250, 2, 250, 350, 850, 1}},   // count-ok: values, as the rows below
    {"SKIPPING", {1000, 0, 150, 700, 1, 1000, 0, 1000, 3}},
    {"UNDER THE SEA", {1000, 0, 500, 150, 3, 0, 1000, 620, 10}},
    {"BREAKING UP", {1000, 0, 700, 600, 1, 500, 600, 780, 13}},
};

}  // namespace

DBOY_COLD badline::Odds badline::odds(const int16_t* v) {
    return {(float)v[LOSS] * 0.001f * kMostLost, (float)v[REPEAT] * 0.001f * kMostStuck, (float)v[TOGETHER] * 0.001f, (uint32_t)v[LUCK]};
}

DBOY_COLD badline::Fate badline::dealt(const Odds& o, int piece, int band) {
    const uint32_t own = draw(o.luck, (uint32_t)piece, (uint32_t)band);
    const uint32_t r = unit(core::nth(own, 3)) < o.together ? draw(o.luck, (uint32_t)piece, 99u) : own;   // count-ok: the draw's own numbers, and no band's
    if (unit(core::nth(r, 1)) < o.loss) return LOST;
    return unit(core::nth(r, 2)) < o.stuck ? STUCK : OPEN;   // count-ok: as above
}

extern const EffectDesc kBadLine;
constexpr EffectDesc kBadLine = {
    core::unit::LaneBadLine, "BAD LINE", kDefs, kParams, kPages, 1, Mix::Blend, sizeof(State), kRing * sizeof(Half), 1.6f,
    {{LOSS, 1000}, {REPEAT, 1000}, {SWIRL, 1000}, {TONE, 1000}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real, place, level};
static_assert(fitsCaps(kBadLine), "BAD LINE fits its unit");

}  // namespace lane
}  // namespace fx
