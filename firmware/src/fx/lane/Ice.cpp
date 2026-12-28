#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// ICE: a crack crossing a frozen lake. A long row of all-passes lets the highs arrive first and the lows last. DISTANCE
// is how many, BEND the pitch the fall lands on. ECHO sends what arrives back from the far SHORE, so each time round it
// has fallen further.
//
// What lies under KEEP LOW steps round the row, or a kick would come 50 ms late. The row runs at a quarter of the rate;
// the upper parts, which it would hardly hold back, go straight across.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { DISTANCE = kOwn, BEND, ECHO, SHORE, WIDTH, KEEP_LOW, TONE, kParams };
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
    {"SHORE", 0, kLastShore, 3, core::Display::List, 0, kShores},
    {"WIDTH", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"KEEP LOW", 0, 1000, 400, core::Display::Permille, 0, nullptr},
    {"TONE", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{DISTANCE, BEND, ECHO, SHORE, WIDTH, TONE, KEEP_LOW, WET}};

// the row: all-passes in a group, groups, and the fewest that sound
constexpr int kGroup = 8, kGroups = 11, kNear = 2;
constexpr int kRate = 4, kMost = 64 / kRate;   // samples of the row in the longest process()
constexpr uint32_t kRing = 16384, kMask = kRing - 1;   // samples at the row's rate
constexpr float kMostBack = 0.85f;
constexpr float kCross = 1.0f / 512.0f;
// the ears' difference loses its top, or its coarse samples would be heard
constexpr float kSoft = 0.6f;
constexpr float kLetGo = 1.0f / 256.0f;   // the echo down and up again round a change of SHORE

struct Split {
    float a0, a1, b0, b1;
};   // two all-passes in each of two rows: a half-band split
struct State {
    float row[kGroups][kGroup];
    Split in[2], out[2];   // two halvings, there and back, the lane's rate first
    float sr, a, aTo, low1, low2, cut, cutTo, echo, echoTo, gate, width, widthTo, cross, aside, soft, even, apart, tone,
        toneTo, dull[2];
    int16_t w, back, backTo;
    uint8_t groups, next, groupsTo, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "ICE's state");

DBOY_COLD void start(void* p, void*, float sr) { ((State*)p)->sr = sr; }

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case BEND: return {expo(v[BEND], 120.0f, 1200.0f), In::Hz};
        case KEEP_LOW: return {expo(v[KEEP_LOW], 50.0f, 800.0f), In::Hz};
        case TONE: return {expo(v[TONE], 500.0f, 20000.0f), In::Hz};
        case SHORE: return {kShoreBeats[v[SHORE]], In::None};   // in beats, for the page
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
    // all the way up it takes nothing, and no time
    s.toneTo = v[TONE] >= kDefs[TONE].hi ? 1.0f : corner(real(v, TONE).x, s.sr);
    if (s.set) return;
    s.set = 1;
    s.a = s.aTo;
    s.cut = s.cutTo;
    s.echo = s.echoTo;
    s.width = s.widthTo;
    s.groups = s.next = s.groupsTo;
    s.back = s.backTo;
    s.gate = 1.0f;
    s.tone = s.toneTo;
}

inline float pass(float a, float v, float& z) {
    const float o = a * v + z;
    z = v - a * o;
    return o;
}

// Eight samples through an all-pass together: its state is read and written once, and an all-pass needn't wait for the
// one before it
constexpr int kAbreast = 8;
struct Eight {
    float v0, v1, v2, v3, v4, v5, v6, v7;   // not an array, which the compiler would keep in memory
    inline void pass(float a, float& kept) {
        float z = kept;
        v0 = lane::pass(a, v0, z);
        v1 = lane::pass(a, v1, z);
        v2 = lane::pass(a, v2, z);
        v3 = lane::pass(a, v3, z);
        v4 = lane::pass(a, v4, z);
        v5 = lane::pass(a, v5, z);
        v6 = lane::pass(a, v6, z);
        v7 = lane::pass(a, v7, z);
        kept = z;
    }
};
struct Four {   // where eight would be more code than they save
    float v0, v1, v2, v3;
    inline void pass(float a, float& kept) {
        float z = kept;
        v0 = lane::pass(a, v0, z);
        v1 = lane::pass(a, v1, z);
        v2 = lane::pass(a, v2, z);
        v3 = lane::pass(a, v3, z);
        kept = z;
    }
};
// da: what `a` moves in a sample
void cross(float* row, int all, float a, float da, const float* x, float* y, int n) {
    for (; n >= kAbreast; n -= kAbreast, x += kAbreast, y += kAbreast) {
        a += (float)kAbreast * da;
        Eight e = {x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7]};
        // by fours, or half the work is moving registers about
        for (float* z = row; z != row + all; z += 4) {
            e.pass(a, z[0]);
            e.pass(a, z[1]);
            e.pass(a, z[2]);
            e.pass(a, z[3]);
        }
        y[0] = e.v0;
        y[1] = e.v1;
        y[2] = e.v2;
        y[3] = e.v3;
        y[4] = e.v4;
        y[5] = e.v5;
        y[6] = e.v6;
        y[7] = e.v7;
    }
}

// every two samples of (l + r) / 2 become one under the middle of the band and one over it
constexpr float kSplit[] = {0.07986642623635751f, 0.5453536510711322f, 0.28382934487410993f, 0.8344118914807379f};
void part(Split& s, const float* l, const float* r, float* under, float* over, int m) {
    for (; m >= 4; m -= 4, l += 8, r += 8, under += 4, over += 4) {   // Four, and two for each
        const auto in = [&](int i) { return 0.25f * (l[i] + r[i]); };
        Four b = {in(0), in(2), in(4), in(6)};
        b.pass(kSplit[2], s.b0);
        b.pass(kSplit[3], s.b1);
        Four a = {in(1), in(3), in(5), in(7)};
        a.pass(kSplit[0], s.a0);
        a.pass(kSplit[1], s.a1);
        const auto out = [&](int i, float x, float y) {
            under[i] = x + y;
            over[i] = x - y;
        };
        out(0, a.v0, b.v0);
        out(1, a.v1, b.v1);
        out(2, a.v2, b.v2);
        out(3, a.v3, b.v3);
    }
}
// part() undone, but for its phase
void join(Split& s, const float* under, const float* over, float* x, int m) {
    for (; m >= 4; m -= 4, under += 4, over += 4, x += 8) {
        const auto sum = [&](int i) { return under[i] + over[i]; };
        const auto less = [&](int i) { return under[i] - over[i]; };
        Four a = {less(0), less(1), less(2), less(3)};
        a.pass(kSplit[0], s.a0);
        a.pass(kSplit[1], s.a1);
        x[0] = a.v0;
        x[2] = a.v1;
        x[4] = a.v2;
        x[6] = a.v3;
        Four b = {sum(0), sum(1), sum(2), sum(3)};
        b.pass(kSplit[2], s.b0);
        b.pass(kSplit[3], s.b1);
        x[1] = b.v0;
        x[3] = b.v1;
        x[5] = b.v2;
        x[7] = b.v3;
    }
}

DBOY_COLD float darken(State& s, float* l, float* r, int n, float to) {
    const float dt = (to - s.tone) / (float)n;
    float a = s.dull[0], b = s.dull[1], pk = 0.0f;
    for (int i = 0; i < n; ++i) {
        s.tone += dt;
        l[i] = a += s.tone * (l[i] - a);
        r[i] = b += s.tone * (r[i] - b);
        pk = fmaxf(pk, fmaxf(fabsf(a), fabsf(b)));
    }
    s.dull[0] = a;
    s.dull[1] = b;
    s.tone = to;
    return pk;
}

// The row grows or shrinks: from what the shorter one gives (x0) to what the longer one does, or back
DBOY_COLD void fade(float* x, const float* x0, float c, float dc, int m) {
    for (int i = 0; i < m; ++i) {
        c += dc;
        x[i] = x0[i] + c * (x[i] - x0[i]);
    }
}

float process(void* p, void* line, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float* const ring = (float*)line;
    const int m = n / kRate;
    const float inv = 1.0f / (float)m, ease = (float)n * (1.0f / 1024.0f);
    float full[kRate * kMost], half[2 * kMost], x[kMost], over[2 * kMost], top[kMost], low[kMost];
    part(s.in[0], l, r, half, over, 2 * m);
    part(s.in[1], half, half, x, top, m);

    s.cut += ease * (s.cutTo - s.cut);
    const float was = s.echo * s.gate;
    if (s.back != s.backTo) {
        s.gate = fmaxf(s.gate - (float)m * kLetGo, 0.0f);
        if (s.gate == 0.0f && was == 0.0f) s.back = s.backTo;
    } else s.gate = fminf(s.gate + (float)m * kLetGo, 1.0f);
    s.echo += ease * (s.echoTo - s.echo);
    if (s.echo < 1e-4f && s.echoTo == 0.0f) s.echo = 0.0f;
    {
        const float g = s.cut, a1 = 1.0f / (1.0f + g * (g + 1.41421356f)), a2 = g * a1,
                    by = (s.echo * s.gate - was) * inv;
        float z1 = s.low1, z2 = s.low2, back = was;
        for (int i = 0; i < m; ++i) {
            const float v3 = x[i] - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + g * v1;
            z1 = 2.0f * v1 - z1;
            z2 = 2.0f * v2 - z2;
            low[i] = v2;
            back += by;
            // a high pass at the same corner: the two are as strong as what came in
            x[i] += back * ring[(uint32_t)(s.w + i - s.back) & kMask] - 1.41421356f * v1 - v2;
        }
        s.low1 = z1;
        s.low2 = z2;
    }

    // the row, heard at its end and, for the ears' difference, a group before that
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
    // mid0, side0: of the shorter of two rows, while one fades into the other
    float mid[kMost], mid0[kMost], side0[kMost];
    float* const side = x;
    for (int k = 0; k < last;) {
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

    // together the ears hear exactly what arrived
    const float even0 = s.even, apart0 = s.apart;
    s.width += ease * (s.widthTo - s.width);
    // near enough 1 / sqrt(1 + width^2), and what the echoes add
    s.even = 1.03f * (1.0f - 0.29f * s.width * s.width) * (1.0f - 0.5f * s.echo * s.echo);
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
        const float by = (soft - d) * (1.0f / (float)kRate);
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
    if (s.tone < 1.0f || s.toneTo < 1.0f)
        return darken(s, ol - n, or_ - n, n,
                      fabsf(s.toneTo - s.tone) < 1e-3f ? s.toneTo : s.tone + ease * (s.toneTo - s.tone)) +
            0.0f * (x[0] + s.low2);
    s.dull[0] = ol[-1];
    s.dull[1] = or_[-1];
    return pk + fabsf(d) + 0.0f * (x[0] + s.low2);   // lets NaN through
}

// counted
float cost(const int16_t* v) { return 0.6f + 0.00038f * (float)v[DISTANCE] + (v[TONE] < kDefs[TONE].hi ? 0.1f : 0.0f); }

const Preset kPresets[] = {
    // WET, MODEL, DISTANCE, BEND, ECHO, SHORE, WIDTH, KEEP LOW, TONE
    {"FAR SHORE", {1000, 0, 450, 300, 250, 3, 400, 400, 1000}},
    {"THIN ICE", {1000, 0, 200, 550, 0, 2, 200, 250, 1000}},
    {"SKIPPING STONE", {1000, 0, 500, 450, 750, 1, 700, 500, 1000}},
    {"FROZEN SEA", {900, 0, 1000, 100, 600, 5, 1000, 450, 1000}},
    {"BLUE DEPTHS", {1000, 0, 800, 250, 450, 4, 800, 350, 450}},
};

}   // namespace

extern const EffectDesc kIce;
constexpr EffectDesc kIce = {core::unit::LaneIce,
                             "ICE",
                             kDefs,
                             kParams,
                             kPages,
                             1,
                             Mix::Power,
                             sizeof(State),
                             kRing * sizeof(float),
                             1.6f,
                             {{DISTANCE, 1000}, {BEND, 1000}, {ECHO, 1000}, {SHORE, kLastShore}, {TONE, 1000}},
                             start,
                             set,
                             process,
                             cost,
                             kPresets,
                             sizeof(kPresets) / sizeof(kPresets[0]),
                             false,
                             nullptr,
                             nullptr,
                             nullptr,
                             nullptr,
                             real};
static_assert(fitsCaps(kIce), "ICE fits its unit");

}   // namespace lane
}   // namespace fx
