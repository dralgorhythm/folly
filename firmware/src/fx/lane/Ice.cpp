#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// ICE for one lane: a crack that crosses a frozen lake. In ice the high part of a sound travels faster, so from far away a crack comes in as a falling "pew".
// A long row of all-passes does that to a lane: nothing in it is louder or softer than it was, but the highs arrive first and the lows last. DISTANCE is how many
// of them, BEND the pitch the fall lands on. ECHO sends what arrives back over the ice from the far SHORE, so each time round it has fallen further.
//
// What lies under KEEP LOW steps round the row, or a kick would come 50 ms late. The row runs at a quarter of the rate: twice, two short rows of all-passes part
// the sound in the middle of what it holds and later put it together again, and the upper parts, which the ice would hardly hold back, go straight across.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { DISTANCE = kOwn, BEND, ECHO, SHORE, WIDTH, KEEP_LOW, kParams };
const char* const kModelNames[] = {"ICE"};
const char* const kShores[] = {"1/16", "1/8T", "1/8", "3/16", "1/4", "3/8", "1/2"};
const float kShoreBeats[] = {0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
constexpr int kLastShore = (int)(sizeof(kShores) / sizeof(kShores[0])) - 1;
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"DISTANCE", 0, 1000, 450, core::Display::Permille, core::kLive, nullptr},
    {"BEND", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"ECHO", 0, 1000, 250, core::Display::Permille, core::kLive, nullptr},
    {"SHORE", 0, kLastShore, 3, core::Display::List, 0, kShores},   // count-ok: three sixteenths
    {"WIDTH", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"KEEP LOW", 0, 1000, 400, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{DISTANCE, BEND, ECHO, SHORE, WIDTH, KEEP_LOW, kNoValue, WET}};

constexpr int kGroup = 8, kGroups = 11, kNear = 2;   // the row: all-passes in a group, groups, and the fewest that sound
constexpr int kRate = 4, kMost = 64 / kRate;         // the row's rate is the lane's over kRate; its samples in the longest process()
constexpr uint32_t kRing = 16384, kMask = kRing - 1; // samples at the row's rate
constexpr float kMostBack = 0.85f;                   // ECHO all the way up
constexpr float kCross = 1.0f / 512.0f;              // from one length of the row to the next, a sample at the row's rate
constexpr float kSoft = 0.6f;                        // the ears' difference loses its top, or its samples would be heard as such
constexpr float kLetGo = 1.0f / 256.0f;              // the echo down and up again round a change of SHORE

struct Split { float a0, a1, b0, b1; };              // two all-passes in each of two rows: what lies under half of what a rate holds, and what over it
struct State {
    float row[kGroups][kGroup];
    Split in[2], out[2];                 // count-ok: two halvings, there and back, the lane's rate first
    float sr, a, aTo, low1, low2, cut, cutTo, echo, echoTo, gate, width, widthTo, cross, aside, soft, even, apart;
    int16_t w, back, backTo;             // samples at the row's rate
    uint8_t groups, next, groupsTo, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "ICE's state");

DBOY_COLD void start(void* p, void*, float sr) { ((State*)p)->sr = sr; }

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case BEND: return {expo(v[BEND], 120.0f, 1200.0f), In::Hz};
        case KEEP_LOW: return {expo(v[KEEP_LOW], 50.0f, 800.0f), In::Hz};
        case SHORE: return {kShoreBeats[v[SHORE]], In::None};   // (in beats, for the page)
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    const float rate = s.sr / (float)kRate, g = lean::fastTanPi(real(v, BEND).x / rate);
    s.aTo = (g - 1.0f) / (g + 1.0f);
    s.cutTo = lean::fastTanPi(real(v, KEEP_LOW).x / rate);
    s.groupsTo = (uint8_t)(kNear + ((int)v[DISTANCE] * (kGroups - kNear) + 500) / 1000);
    s.echoTo = (float)v[ECHO] * 0.001f * kMostBack;
    s.widthTo = (float)v[WIDTH] * 0.001f;
    float d = kShoreBeats[v[SHORE]] * 60.0f / fmaxf(song.bpm, 20.0f) * rate;
    while (d > (float)(kRing - 2 * kMost)) d *= 0.5f;
    s.backTo = (int16_t)d;
    if (s.set) return;
    s.set = 1;
    s.a = s.aTo; s.cut = s.cutTo; s.echo = s.echoTo; s.width = s.widthTo; s.groups = s.next = s.groupsTo; s.back = s.backTo; s.gate = 1.0f;
}

inline float pass(float a, float v, float& z) {
    const float o = a * v + z;
    z = v - a * o;
    return o;
}

// Eight samples through an all-pass together: what it keeps is read and written once for all of them, and an all-pass needn't wait for the one before it
constexpr int kAbreast = 8;
struct Eight {
    float v0, v1, v2, v3, v4, v5, v6, v7;   // (not an array, which the compiler would keep in memory)
    inline void pass(float a, float& kept) {
        float z = kept;
        v0 = lane::pass(a, v0, z); v1 = lane::pass(a, v1, z); v2 = lane::pass(a, v2, z); v3 = lane::pass(a, v3, z);
        v4 = lane::pass(a, v4, z); v5 = lane::pass(a, v5, z); v6 = lane::pass(a, v6, z); v7 = lane::pass(a, v7, z);
        kept = z;
    }
};
struct Four {   // ... and four, where the eight would be more code than they save
    float v0, v1, v2, v3;
    inline void pass(float a, float& kept) {
        float z = kept;
        v0 = lane::pass(a, v0, z); v1 = lane::pass(a, v1, z); v2 = lane::pass(a, v2, z); v3 = lane::pass(a, v3, z);
        kept = z;
    }
};
// Fewer samples than that. The board's blocks leave none over, so these are built for size
DBOY_COLD void few(float a, float* kept, int all, float* x, int n) {
    for (int k = 0; k < all; ++k)
        for (int i = 0; i < n; ++i) x[i] = pass(a, x[i], kept[k]);
}
// So many all-passes of the row, from x to y (which may be the same)
void cross(float* row, int all, float a, float da, const float* x, float* y, int n) {   // da: what `a` moves in a sample
    for (; n >= kAbreast; n -= kAbreast, x += kAbreast, y += kAbreast) {
        a += (float)kAbreast * da;
        Eight e = {x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7]};   // count-ok: the eight
        for (float* z = row; z != row + all; z += 4) { e.pass(a, z[0]); e.pass(a, z[1]); e.pass(a, z[2]); e.pass(a, z[3]); }   // count-ok: by fours, or half the work is moving registers about
        y[0] = e.v0; y[1] = e.v1; y[2] = e.v2; y[3] = e.v3; y[4] = e.v4; y[5] = e.v5; y[6] = e.v6; y[7] = e.v7;   // count-ok: as above
    }
    if (n > 0) {
        if (x != y) memcpy(y, x, (size_t)n * sizeof(float));
        few(a + (float)n * da, row, all, y, n);
    }
}

// Every two samples of (l + r) / 2 become one of what is under the middle and one of what is over it ...
constexpr float kSplit[] = {0.07986642623635751f, 0.5453536510711322f, 0.28382934487410993f, 0.8344118914807379f};
DBOY_COLD void partFew(Split& s, const float* l, const float* r, float* under, float* over, int m) {
    for (int i = 0; i < m; ++i) {
        const float b = 0.25f * (l[2 * i] + r[2 * i]), a = 0.25f * (l[2 * i + 1] + r[2 * i + 1]);
        under[i] = b;
        over[i] = a;
    }
    few(kSplit[2], &s.b0, 1, under, m);
    few(kSplit[3], &s.b1, 1, under, m);
    few(kSplit[0], &s.a0, 1, over, m);
    few(kSplit[1], &s.a1, 1, over, m);
    for (int i = 0; i < m; ++i) { const float a = over[i], b = under[i]; under[i] = a + b; over[i] = a - b; }
}
DBOY_COLD void joinFew(Split& s, const float* under, const float* over, float* x, int m) {
    for (int i = 0; i < m; ++i) {
        const float u = under[i], o = over[i];
        x[2 * i] = pass(kSplit[1], pass(kSplit[0], u - o, s.a0), s.a1);
        x[2 * i + 1] = pass(kSplit[3], pass(kSplit[2], u + o, s.b0), s.b1);
    }
}
void part(Split& s, const float* l, const float* r, float* under, float* over, int m) {
    for (; m >= 4; m -= 4, l += 8, r += 8, under += 4, over += 4) {   // count-ok: Four, and two for each
        const auto in = [&](int i) { return 0.25f * (l[i] + r[i]); };
        Four b = {in(0), in(2), in(4), in(6)};
        b.pass(kSplit[2], s.b0);
        b.pass(kSplit[3], s.b1);
        Four a = {in(1), in(3), in(5), in(7)};
        a.pass(kSplit[0], s.a0);
        a.pass(kSplit[1], s.a1);
        const auto out = [&](int i, float x, float y) { under[i] = x + y; over[i] = x - y; };
        out(0, a.v0, b.v0); out(1, a.v1, b.v1); out(2, a.v2, b.v2); out(3, a.v3, b.v3);
    }
    if (m > 0) partFew(s, l, r, under, over, m);
}
// ... and are put together again: the sound as it was, but for its phase
void join(Split& s, const float* under, const float* over, float* x, int m) {
    for (; m >= 4; m -= 4, under += 4, over += 4, x += 8) {   // count-ok: as above
        const auto sum = [&](int i) { return under[i] + over[i]; };
        const auto less = [&](int i) { return under[i] - over[i]; };
        Four a = {less(0), less(1), less(2), less(3)};
        a.pass(kSplit[0], s.a0);
        a.pass(kSplit[1], s.a1);
        x[0] = a.v0; x[2] = a.v1; x[4] = a.v2; x[6] = a.v3;
        Four b = {sum(0), sum(1), sum(2), sum(3)};
        b.pass(kSplit[2], s.b0);
        b.pass(kSplit[3], s.b1);
        x[1] = b.v0; x[3] = b.v1; x[5] = b.v2; x[7] = b.v3;
    }
    if (m > 0) joinFew(s, under, over, x, m);
}

// The row grows or shrinks: from what the shorter one gives (x0) to what the longer one does, or back
DBOY_COLD void fade(float* x, const float* x0, float c, float dc, int m) {
    for (int i = 0; i < m; ++i) { c += dc; x[i] = x0[i] + c * (x[i] - x0[i]); }
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float* const ring = (float*)line;
    const int m = n / kRate;
    const float inv = 1.0f / (float)m, ease = (float)n * (1.0f / 1024.0f);
    float full[kRate * kMost], half[2 * kMost], x[kMost], over[2 * kMost], top[kMost], low[kMost];
    part(s.in[0], l, r, half, over, 2 * m);
    part(s.in[1], half, half, x, top, m);

    // the lows step aside; what comes back from the shore joins the rest
    s.cut += ease * (s.cutTo - s.cut);
    const float was = s.echo * s.gate;
    if (s.back != s.backTo) {
        s.gate = fmaxf(s.gate - (float)m * kLetGo, 0.0f);
        if (s.gate == 0.0f && was == 0.0f) s.back = s.backTo;
    } else s.gate = fminf(s.gate + (float)m * kLetGo, 1.0f);
    s.echo += ease * (s.echoTo - s.echo);
    if (s.echo < 1e-4f && s.echoTo == 0.0f) s.echo = 0.0f;
    {
        const float g = s.cut, a1 = 1.0f / (1.0f + g * (g + 1.41421356f)), a2 = g * a1, by = (s.echo * s.gate - was) * inv;
        float z1 = s.low1, z2 = s.low2, back = was;
        for (int i = 0; i < m; ++i) {
            const float v3 = x[i] - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + g * v1;
            z1 = 2.0f * v1 - z1;
            z2 = 2.0f * v2 - z2;
            low[i] = v2;
            back += by;
            x[i] += back * ring[(uint32_t)(s.w + i - s.back) & kMask] - 1.41421356f * v1 - v2;   // (a high pass at the same corner: the two together are as strong as what came in)
        }
        s.low1 = z1;
        s.low2 = z2;
    }

    // over the ice: the row, heard at its end and, for the two ears, a group before that
    const float bend = s.a;
    s.a += 0.4f * ease * (s.aTo - s.a);
    const float dbend = (s.a - bend) * inv;
    if (s.next == s.groups && s.groupsTo != s.groups) {
        s.next = s.groupsTo;
        s.cross = 0.0f;
        if (s.next > s.groups) memset(s.row[s.groups], 0, sizeof(s.row[0]) * (size_t)(s.next - s.groups));
    }
    const bool moving = s.next != s.groups, more = s.next > s.groups;
    const int last = more ? s.next : s.groups, first = more ? s.groups : s.next;
    float mid[kMost], mid0[kMost], side0[kMost];   // (mid0, side0: of the shorter of two rows, while one fades into the other)
    float* const side = x;
    for (int k = 0; k < last;) {   // in as few goes as what is heard on the way allows
        int to = k < last - 1 ? last - 1 : last;
        if (moving && first > k) to = first - 1 > k ? first - 1 : first;
        float* const now = to == last ? mid : x;
        cross(s.row[k], (to - k) * kGroup, bend, dbend, x, now, m);
        k = to;
        if (moving && k == first - 1) memcpy(side0, now, sizeof(side0));
        if (moving && k == first) memcpy(mid0, now, sizeof(mid0));
    }
    if (moving) {
        const float to = fminf(s.cross + (float)m * kCross, 1.0f), dc = (more ? 1.0f : -1.0f) * (to - s.cross) * inv;
        const float c = more ? s.cross : 1.0f - s.cross;
        fade(mid, mid0, c, dc, m);
        fade(side, side0, c, dc, m);
        s.cross = to;
        if (to >= 1.0f) s.groups = s.next;
    }

    // and up again. The two ears hear it a little apart, and together exactly what arrived
    const float even0 = s.even, apart0 = s.apart;
    s.width += ease * (s.widthTo - s.width);
    s.even = 1.03f * (1.0f - 0.29f * s.width * s.width) * (1.0f - 0.5f * s.echo * s.echo);   // (1 / sqrt(1 + width^2), near enough; and what the echoes add)
    s.apart = s.width * s.even;
    const float de = (s.even - even0) * inv, dw = (s.apart - apart0) * inv;
    float even = even0, apart = apart0;
    for (int i = 0; i < m; ++i) {
        even += de;
        apart += dw;
        ring[(uint32_t)(s.w + i) & kMask] = mid[i];
        mid[i] = low[i] + even * mid[i];
        side[i] *= apart;
    }
    s.w = (int16_t)((uint32_t)(s.w + m) & kMask);
    join(s.out[1], mid, top, half, m);
    join(s.out[0], half, over, full, 2 * m);
    float d = s.aside, soft = s.soft, pk = 0.0f;
    const float* v = full;
    for (int i = 0; i < m; ++i, v += kRate, ol += kRate, or_ += kRate) {
        soft += kSoft * (side[i] - soft);
        const float by = (soft - d) * (1.0f / (float)kRate);   // (the ears' difference: a straight line from one of its samples to the next)
#pragma GCC unroll 4
        for (int k = 0; k < kRate; ++k) {
            d += by;
            ol[k] = v[k] + d;
            or_[k] = v[k] - d;
        }
        pk = fmaxf(pk, fmaxf(fabsf(v[0]), fabsf(v[2])));
    }
    s.aside = d;
    s.soft = soft;
    return pk + fabsf(d) + 0.0f * (x[0] + s.low2);   // (fmaxf drops what is not a number: this shows it)
}

float cost(const int16_t* v) { return 0.6f + 0.00038f * (float)v[DISTANCE]; }   // (counted: 0.58 to 0.98)

const Preset kPresets[] = {
    // WET, MODEL, DISTANCE, BEND, ECHO, SHORE, WIDTH, KEEP LOW
    {"FAR SHORE", {1000, 0, 450, 300, 250, 3, 400, 400}},   // count-ok: values, as the rows below
    {"THIN ICE", {1000, 0, 200, 550, 0, 2, 200, 250}},
    {"SKIPPING STONE", {1000, 0, 500, 450, 750, 1, 700, 500}},
    {"FROZEN SEA", {900, 0, 1000, 100, 600, 5, 1000, 450}},
};

}  // namespace

extern const EffectDesc kIce;
constexpr EffectDesc kIce = {
    core::unit::LaneIce, "ICE", kDefs, kParams, kPages, 1, Mix::Power, sizeof(State), kRing * sizeof(float), 1.6f,
    {{DISTANCE, 1000}, {BEND, 1000}, {ECHO, 1000}, {SHORE, kLastShore}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real};
static_assert(fitsCaps(kIce), "ICE fits its unit");

}  // namespace lane
}  // namespace fx
