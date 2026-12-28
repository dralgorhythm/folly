#include "gfx/scenes/Scope.h"

#include <math.h>
#include <string.h>

#include "gfx/Trace.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"
#include "gfx/scenes/TheatrePlay.h"

namespace gfx {
namespace scenes {
namespace {

// columns; the sea's edge, screen px; the highest land, art px
constexpr int kAcross = kWidth / kPx, kSea = 249, kUp = 46;
constexpr int kPairs = kWidth / 64;
constexpr float kFine = 64.0f;   // heights are in this much of an art pixel
constexpr uint32_t kKey = 0x53434f50u;
constexpr uint32_t kDusk = 0x40305c, kFar = 0x7c5278;

// Kept between pictures in the scratch all pages share (gfx/WaveScratch.h).
struct Land {
    uint8_t up[kAcross];   // how loud it was at a column, its root, with PUMP
    uint8_t highs[kAcross];   // its share of highs, 64: all of it
    uint8_t stood[kAcross];   // as drawn: it sinks when another lane is picked
};
struct Kept {
    Trace trace;
    uint32_t ms, c, sankC;   // the lane's; the one's before it
    int lane, last;   // `last`: the boat's column, -1: nowhere yet
    float top, seenTop, level, pan, echo, room, sway, bob, high, lit, sinking;
    float run, swell;   // how much the water moves by itself, 0..1; how far, in steps of 133 ms
    float owed;   // ms of sound in no column yet
    // over each two of the panel's tiles: by how much its land is raised, and Ages::behind() then
    float raised[kPairs];
    uint8_t behind[kPairs];
};
static_assert(sizeof(Land) <= 3 * sizeof(Wave), "it fits the waves' scratch");   // gWaves.a, b, c
static_assert(sizeof(Kept) <= sizeof(PictureVoice) && alignof(Kept) <= 8, "so does the rest");
Land& land() { return *reinterpret_cast<Land*>(&gWaves.a); }
Kept& kept() { return *reinterpret_cast<Kept*>(&gPictureVoice); }

struct Work {
    int16_t lo[kAcross], hi[kAcross], here[kAcross], echo[kAcross], ring[kAcross], cap[kAcross], shade[kAcross];
    uint8_t late[kAcross];   // which step of the dusk it is in, times 16: columns() reads only the lowest bits
};
static_assert(sizeof(Work) <= sizeof(Columns), "it fits the pages' scratch");
Work& work() { return *reinterpret_cast<Work*>(&gColumns); }

int wrap(int i) { return (i % kAcross + kAcross) % kAcross; }
float soft(float v) {
    v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    return v * v * (3.0f - 2.0f * v);
}
int whole(float v) { return (int)lroundf(v); }
// 0: the lane isn't heard
float levelOf(float db) { return db <= theatre::kOff ? 0.0f : powf(10.0f, (db - 6.0f) / 46.0f); }

int sunAt(float pan) { return whole((float)kAcross * (0.5f + 0.4f * pan)); }

// Columns since the boat was there. All goes by this, so nothing jumps when the boat comes in again.
struct Ages {
    int at;
    int of(int i) const { return (at - i + kAcross) % kAcross; }
    static constexpr int kSteps = 11, kFrom = 100, kEach = 13;
    // How far behind its age a column is drawn. The columns over two of the panel's tiles move on together, twenty at a
    // time, each pair at its own moment: a picture sends a few of them again and never the whole land.
    static constexpr int kPair = kWidth / kPairs;
    static int left(int pair) { return (pair * kPair + kPx - 1) / kPx; }   // its first column
    int behind(int pair) const { return (of(left(pair)) + 7 * pair) % 20; }
    static bool slow(int age) { return age > kFrom && age < kAcross - 40; }
    int step(int i) const {
        const int pair = i * kPx / kPair, a = of(left(pair)), s = ((slow(a) ? a - behind(pair) : a) - kFrom) / kEach;
        return s < 0 ? 0 : s >= kSteps ? kSteps - 1 : s;
    }
    float stands(int i) const {   // up behind the boat, lower with age, under before it comes back
        const int a = of(i);
        const float n = (float)(slow(a) ? a - behind(i * kPx / kPair) : a);
        return fminf(soft((n + 1.0f) * 0.1f), soft(((float)kAcross - n - 9.0f) / 26.0f)) *
            (1.0f - 0.3f * soft((n - (float)kFrom) / 130.0f));
    }
};

void hearLand(Kept& k, const ScopeIn& in, float dtMs, float bow) {
    const int now = (int)(in.through * (float)kAcross) % kAcross;
    const int n = k.last < 0 ? 0 : wrap(now - k.last), from = k.last < 0 ? now : k.last;
    k.last = now;
    k.owed += dtMs;
    if (n > kAcross / 10 || !in.ring) k.owed = 0.0f;   // the song jumped
    if (n > kAcross / 10 || !in.ring || !n) return;
    k.top = fmaxf(k.top - k.top * eased(dtMs, 16600.0f), 0.01f);
    const int fresh = (int)fminf(2000.0f, k.owed * 22.05f);   // samples since a column was last written, at 22.05 kHz
    k.owed = 0.0f;
    // gfx::spectrum::kSamples, a power of two
    const auto s = [&](int i) { return (float)in.ring[(in.head + i) & 2047] * (1.0f / 32768.0f); };
    for (int c = 0; c < n; ++c) {
        const int a = 2048 - fresh + c * fresh / n, b = 2048 - fresh + (c + 1) * fresh / n;
        float up = 0.0f, loud = 1e-5f, highs = 0.0f;
        for (int i = a > 4 ? a : 4; i < b; ++i) {
            const float v = s(i);
            up = fmaxf(up, v);
            loud = fmaxf(loud, fabsf(v));
            // the fourth difference: fast waves only
            highs = fmaxf(highs, fabsf(v - 4.0f * s(i - 1) + 6.0f * s(i - 2) - 4.0f * s(i - 3) + s(i - 4)));
        }
        k.top = fmaxf(k.top, loud);
        const int at = wrap(from + c);
        land().up[at] = (uint8_t)whole(255.0f * sqrtf(fminf(1.0f, up * bow)));
        land().highs[at] = (uint8_t)fminf(255.0f, 64.0f * highs / loud);
    }
}

// Two slow waves over the columns, worked out at every eighth.
struct Swell {
    float at[kAcross / 8 + 1];
    Swell(float middle, float high, float wide, float from, float high2, float wide2, float from2) {
        for (int k = 0; k <= kAcross / 8; ++k)
            at[k] = middle + high * sinf((float)(8 * k) * wide + from) + high2 * sinf((float)(8 * k) * wide2 + from2);
    }
    float operator[](int i) const {
        const float* const p = at + (i >> 3);
        return p[0] + (p[1] - p[0]) * (float)(i & 7) * 0.125f;
    }
};

// The land's outline and the rows on it, into work(), in art pixels. Worked out from the oldest column (0) to the
// boat's (the last), so no neighbour is across the boat; then turned to the page's columns.
void shapeLand(const Kept& k, const ScopeIn& in, const Ages& age) {
    Work& w = work();
    int16_t *const a = w.lo, *const b = w.hi;
    const int first = wrap(age.at + 1);
    const auto place = [&](int n) { return n + first < kAcross ? n + first : n + first - kAcross; };
    const auto from = [](int n) { return n < 0 ? 0 : n; };
    const auto to = [](int n) { return n < kAcross ? n : kAcross - 1; };
    for (int n = 0; n < kAcross; ++n) {
        const float v = (float)land().up[place(n)] / 255.0f;
        a[n] = v > 0.0f ? (int16_t)(kFine * (float)kUp *
                                    fminf(4.0f, k.level * powf(v, 1.6f) * k.raised[place(n) * kPx / Ages::kPair]))
                        : 0;
    }
    for (int n = 0; n < kAcross; ++n) {
        int most = 0;
        for (int j = from(n - 2); j <= to(n + 2); ++j) most = a[j] > most ? a[j] : most;
        b[n] = (int16_t)most;
    }
    for (int n = 0; n < kAcross; ++n) {
        int all = 0;
        for (int j = from(n - 2); j <= to(n + 2); ++j) all += b[j];
        w.here[n] = (int16_t)(all / (to(n + 2) - from(n - 2) + 1));
    }
    for (int n = 0; n < kAcross; ++n) {   // a slope up to a hit, and rough stone, fixed by place
        static constexpr float kFoot[] = {1.0f, 0.86f, 0.66f, 0.50f, 0.34f, 0.22f, 0.13f, 0.06f};
        const auto rough = [](int i) { return (float)((uint32_t)i * 2654435761u >> 16 & 255) / 127.5f - 1.0f; };
        float most = 0.0f;
        for (int j = n; j <= to(n + 7); ++j) most = fmaxf(most, (float)w.here[j] * kFoot[j - n]);
        a[n] = (int16_t)(most * (1.0f + 0.051f * rough(place(n) / 5) + 0.034f * rough(place(n) / 2 + 900)));
    }
    // drops single columns that stick up
    for (int n = 0; n < kAcross; ++n) {
        const int l = a[from(n - 1)], m = a[n], r = a[to(n + 1)];
        b[n] = (int16_t)(l < m ? (l < r ? l : r) : m < r ? m : r);
    }
    for (int n = 0; n < kAcross; ++n) {
        const int l = b[from(n - 1)], m = b[n], r = b[to(n + 1)];
        w.here[n] = (int16_t)(l > m ? (l > r ? l : r) : m > r ? m : r);
    }

    const float ms = 480000.0f / fmaxf(in.bpm, 10.0f) / (float)kAcross;   // a column's time, two bars being eight beats
    const float keeps = expf(-3.4f * ms / fmaxf(in.roomMs, 150.0f)), ringing = 0.95f * powf(k.room, 0.6f),
                loud = 0.9f * powf(k.echo, 0.6f), next = 0.35f + 0.6f * in.again;
    const int step = whole(in.echoMs / ms) < 3 ? 3 : whole(in.echoMs / ms);
    float still = 0.0f;
    for (int n = 0; n < kAcross; ++n) {
        still = fmaxf(still * keeps, (float)w.here[n]);
        w.ring[n] = (int16_t)(still * ringing / kFine);
        float e = 0.0f, part = loud;
        for (int m = 1; m <= 4 && m * step < kAcross - 40 && n >= m * step; ++m, part *= next)
            e = fmaxf(e, part * (float)w.here[n - m * step]);
        w.echo[n] = (int16_t)e;
    }
    for (int n = 0; n < kAcross; ++n) {
        const float stands = age.stands(place(n)) / kFine, most = 1.06f * (float)kUp * kFine;
        w.here[n] = (int16_t)whole(fminf(most, w.here[n]) * stands);
        w.echo[n] = (int16_t)whole(fminf(most, w.echo[n]) * stands);
    }
    constexpr int kAround = 3, kLeft = 44, kRight = 40;   // columns
    for (int n = 0; n < kAcross; ++n) {
        int highs = 0, all = 0;
        for (int j = from(n - kAround); j <= to(n + kAround); ++j) {
            const int v = land().up[place(j)] * land().up[place(j)];
            highs += v * land().highs[place(j)];
            all += v;
        }
        const float share = (float)highs / ((float)all + 1e-3f) / 115.0f;
        const int lit = w.here[n] && highs ? whole((float)w.here[n] * fminf(0.8f, 0.34f * powf(share, 1.7f))) : 0;
        w.cap[n] = (int16_t)(lit < 1 ? 1 : lit);
    }
    // The side away from the sun
    const int sun = sunAt(k.pan);
    memset(w.shade, 0, sizeof w.shade);
    const int16_t* const h = w.here;
    for (int n = 0; n < kAcross; ++n) {
        if (h[n] < 7) continue;   // art px: lower, nothing is made out
        bool top = true;
        for (int q = 1; q <= 10 && top; ++q) top = (n < q || h[n] > h[n - q]) && (n + q >= kAcross || h[n] >= h[n + q]);
        if (!top) continue;
        const int lit = place(n) < sun ? 1 : -1;
        int low = h[n], foot = 0;
        for (int q = 0; q < kLeft; ++q) {
            const int j = n - lit * q;
            if (j < 0 || j >= kAcross || h[j] > low + 7 || !h[j]) break;
            if (h[j] < low) {
                low = h[j];
                foot = q;
            }
        }
        for (int q = 0; q <= foot; ++q) {
            const int j = n - lit * q,
                      up = q < 2 ? h[j] : (int)((float)(foot - q) * 1.5f + 2.5f * sinf((float)place(j) * 0.9f)) + 1;
            w.shade[j] = (int16_t)(up < h[j] ? up : h[j]);
        }
        for (int q = 1; q < kRight; ++q) {
            const int j = n + lit * q;
            if (j < 0 || j >= kAcross) break;
            const int up = h[n] -
                (int)(fmaxf((float)q * 2.6f, 3.5f * (float)(h[n] - h[j])) +
                      3.0f * sinf((float)q * 0.8f + (float)place(n)) + 1.0f);
            if (up <= 0) break;
            const int most = up < h[j] ? up : h[j];
            if (most > w.shade[j]) w.shade[j] = (int16_t)most;
        }
    }
    int16_t* const turned[] = {w.here, w.echo, w.ring, w.cap, w.shade};
    for (int16_t* const v : turned) {
        memcpy(w.lo + first, v, sizeof(int16_t) * (size_t)(kAcross - first));
        memcpy(w.lo, v + (kAcross - first), sizeof(int16_t) * (size_t)first);
        memcpy(v, w.lo, sizeof w.lo);
    }
}

// Runs of columns where `on`, `rows` high, foot at `y`, screen px
template <class On>
void strips(Canvas& cv, int y, int rows, uint32_t c, int alpha, On&& on) {
    for (int i = 0, from = -1; i <= kAcross; ++i) {
        const bool yes = i < kAcross && on(i);
        if (yes && from < 0) from = i;
        if (!yes && from >= 0) {
            cv.fill(kPx * from, y - kPx * rows, kPx * (i - from), kPx * rows, c, alpha);
            from = -1;
        }
    }
}

// One layer of the land: `span` gives a column's top and foot, art px over the sea
template <class Span>
void layer(Canvas& cv, uint32_t fresh, uint32_t late, Span&& span) {
    Work& w = work();
    for (int i = 0; i < kAcross; ++i) {
        int top = 0, foot = 0;
        span(i, top, foot);
        w.lo[i] = (int16_t)(kSea - kPx * top);
        w.hi[i] = (int16_t)(kSea - kPx * foot);
    }
    for (int i = 0; i < kAcross;) {   // a stretch of one step of the dusk
        const int step = w.late[i];
        int from = -1, to = i;
        for (; i < kAcross && w.late[i] == step; ++i)
            if (w.lo[i] < w.hi[i]) {
                if (from < 0) from = i;
                to = i + 1;
            }
        if (from >= 0)
            cv.columns(kPx * from, w.lo + from, w.hi + from, w.late + from, to - from,
                       mix(late, fresh, 255 * step / (16 * (Ages::kSteps - 1))), 0, kPx);
    }
}

void sunAndHills(Canvas& cv, float pan) {
    constexpr int kSunTop = 73;
    static constexpr uint8_t kWide[] = {10, 18, 25, 31, 36, 40, 43, 45, 46, 47},
                             kCore[] = {0, 0, 0, 9, 16, 21, 25, 27, 29, 30};
    const int x = sunAt(pan);
    for (int i = 0; i < (int)sizeof kWide; ++i) {
        cv.fill(kPx * (x - kWide[i]), kPx * (kSunTop + i), 2 * kPx * kWide[i], kPx, 0xf8b478);
        if (kCore[i]) cv.fill(kPx * (x - kCore[i]), kPx * (kSunTop + i), 2 * kPx * kCore[i], kPx, 0xffdc9c);
    }
    const Swell hill(1.9f, 1.4f, 0.043f, 0.6f, 0.9f, 0.107f, 2.0f);
    for (int row = 1; row <= 4; ++row)
        strips(cv, kSea - kPx * (row - 1), 1, 0x84587c, 255, [&](int i) { return hill[i] >= (float)row; });
    static constexpr struct {
        int8_t dx, down, wide;
    } kGlints[] = {{-15, 2, 30}, {-9, 4, 22}, {-13, 7, 19}, {-4, 11, 14}, {-9, 16, 10}, {0, 22, 8}};
    for (const auto& g : kGlints) cv.fill(kPx * (x + g.dx), kSea + kPx * g.down, kPx * g.wide, kPx, 0xffd8a0, 210);
}

void drawLand(Canvas& cv, const Kept& k, const ScopeIn& in, const Ages& age) {
    const Work& w = work();
    const uint32_t c = in.c, pale = mix(0xfffaf0, c, 120), late = mix(c, kFar, 34);
    const int16_t* const h = w.here;
    if (k.echo > 0.01f) layer(cv, mix(c, 0xa06c84, 96), late, [&](int i, int& t, int&) { t = w.echo[i]; });
    layer(cv, mix(c, 0x6c4460, 214), late, [&](int i, int& t, int&) { t = h[i]; });
    const auto cap = [&](int i, int& t, int& u) {
        t = h[i];
        u = t - w.cap[i] > 0 ? t - w.cap[i] : 0;
    };
    layer(cv, mix(pale, c, 150), mix(c, late, 40), [&](int i, int& t, int& u) {
        if (w.shade[i] < h[i]) cap(i, t, u);
    });
    layer(cv, mix(c, 0x483060, 150), late, [&](int i, int& t, int&) { t = w.shade[i]; });
    layer(cv, mix(mix(pale, c, 110), 0x584070, 165), late, [&](int i, int& t, int& u) {
        if (w.shade[i] >= h[i]) cap(i, t, u);
    });
    // its image in the water; CHORUS sways it
    const float swing = k.swell * 0.56f;
    constexpr int kRows = 7;
    for (int row = 0; row < kRows; ++row) {
        const int aside = whole(9.0f * k.sway * sinf(swing + (float)row * 1.1f));
        strips(cv, kSea + kPx * (2 + 2 * row), 1, mix(c, kDusk, 150), 150 - 14 * row, [&](int i) {
            const int j = i + aside;
            return j >= 0 && j < kAcross && w.late[j] < 4 * 16 &&
                (float)h[j] * (0.42f + 0.3f * k.sway) > (float)(2 * row);
        });
    }
    if (k.room > 0.01f) {   // REVERB
        static constexpr struct {
            uint8_t y, on, off, at;
        } kMist[] = {{3, 58, 14, 0}, {8, 46, 25, 21}, {14, 38, 31, 8}, {21, 30, 38, 44}, {28, 22, 47, 19}};
        for (const auto& m : kMist) {
            const int on = whole((float)m.on * (0.45f + 0.8f * k.room)), least = whole((float)m.y * (1.3f - k.room)),
                      pale = 85 + whole(90.0f * k.room);
            for (int part = 0; part < 4; ++part) {
                const int in = part & 1 ? 5 : 0;
                strips(cv, kSea - kPx * (m.y + (part & 1) - 1), 1, 0xe0a8a0, part > 1 ? pale / 2 : pale, [&](int i) {
                    const int a = age.of(i), x = (i + m.at) % (m.on + m.off);
                    return (part > 1 ? a >= 110 && a < 190 : a > 6 && a < 110) && w.ring[i] > least && x >= in &&
                        x < on - 2 * in;
                });
            }
        }
    }
}

void boat(Canvas& cv, int mast, int foot, uint32_t flag) {   // foot: the row under its hull, art px
    static const char* const kRows[] = {
        ".......mfff......", ".......mffff.....", ".......mff.......", "......om.........",
        ".....ojms........", ".....ojmss.......", "....ojjmsss......", "....ojjmssss.....",
        "...ojjjmsssss....", "...ojjjmsssss....", "..ojjjjmssssss...", "..ojjjjmsssssss..",
        ".......m.........", ".hhhhhhhhhhhhhhh.", "..HHHHHHHHHHHHH..", "...HHHHHHHHHHH..."};
    constexpr int kTall = (int)(sizeof kRows / sizeof kRows[0]), kMast = 7;
    for (int r = 0; r < kTall; ++r)
        for (const char* p = kRows[r]; *p;) {
            int n = 1;
            while (p[n] == *p) ++n;
            const uint32_t c = *p == 'f' ? flag
                : *p == 'j'              ? 0xe4c8b4
                : *p == 's'              ? 0xfbe6d0
                : *p == 'h'              ? 0xc83c30
                : *p == 'H'              ? 0x782430
                                         : 0x3c2c40;
            if (*p != '.')
                cv.fill(kPx * (mast - kMast + (int)(p - kRows[r])), kPx * (foot - kTall + r), kPx * n, kPx, c);
            p += n;
        }
}

// The near water: its top is the wave, and it lies on deeper, calmer water that hardly moves, so a picture sends the
// wave and little else. Only a trough pushes the deeper bands down.
void nearWater(Canvas& cv, Kept& k, const ScopeIn& in, float dtMs, float bow) {
    constexpr int kMiddle = 352, kFoot = 480;   // kFoot: under the lower knobs' tops
    k.high += (80.0f * powf(k.trace.tall() * k.level, 0.6f) * bow - k.high) * eased(dtMs, 65.0f);
    const float calm = 1.0f - fminf(1.0f, k.high / 14.0f), swing = k.swell * 0.133f;
    int16_t *const y = gColumns.a, *const top = gColumns.b, *const foot = gColumns.b + kAcross;
    k.trace.across(y, -k.high * (float)Canvas::kFine);
    if (calm > 0.0f) {
        const Swell sway(0.0f, 2.6f, 0.0393f, swing * 0.9f, 1.6f, 0.0879f, -swing * 0.6f);
        for (int x = 0; x < kWidth; ++x) y[x] = (int16_t)((float)y[x] + calm * (float)Canvas::kFine * sway[x / kPx]);
    }
    for (int x = 0; x < kWidth; ++x) y[x] = (int16_t)(y[x] + kMiddle * Canvas::kFine);

    static constexpr struct {   // where it rests, art px under the middle, and its swell; its least height, screen px
        uint8_t down;
        float high, wide, speed;
        uint8_t least;
        uint32_t c;
    } kDeeper[] = {{8, 1.4f, 0.031f, 0.9f, 15, 0x2a5490},
                   {16, 1.0f, 0.024f, -0.6f, 9, 0x20386c},
                   {25, 0.7f, 0.017f, 0.4f, 9, 0x181e4c}};
    const auto surface = [&](int i) { return y[kPx * i] / Canvas::kFine; };
    for (int i = 0; i < kAcross; ++i) top[i] = (int16_t)surface(i);
    for (int band = 0; band < 3; ++band) {
        const auto& d = kDeeper[band];
        const Swell rest((float)d.down, d.high, d.wide, swing * d.speed, 0.6f * d.high, 2.3f * d.wide,
                         -swing * d.speed);
        for (int i = 0; i < kAcross; ++i) {
            const int lies = kMiddle + kPx * whole(rest[i]), least = top[i] + d.least;
            foot[i] = (int16_t)(lies > least ? lies : least);
        }
        // the surface is cut straight under its line, the others lie in steps
        memset(gColumns.pick, band ? 0 : Canvas::kLeads, kAcross);
        cv.columns(0, top, foot, gColumns.pick, kAcross, band ? kDeeper[band - 1].c : 0x3c78a4, 0, kPx);
        // under a slope the next one starts at its upper end, so nothing shows between them
        for (int i = 0; i < kAcross; ++i)
            top[i] = band || i + 1 == kAcross || foot[i] < foot[i + 1] ? foot[i] : foot[i + 1];
    }
    for (int i = 0; i < kAcross; ++i) foot[i] = kFoot;
    cv.columns(0, top, foot, gColumns.pick, kAcross, kDeeper[2].c, 0, kPx);
    k.lit += (k.trace.bright() * (1.0f - calm) - k.lit) * eased(dtMs, 65.0f);
    cv.line(0, y, kWidth, 3, mix(mix(0xfffaf0, in.c, 120), 0x6ca4c0, whole(255.0f * fminf(1.0f, k.lit * 1.4f))));
}

}   // namespace

void scope(Canvas& cv, const ScopeIn& in) {
    Kept& k = kept();
    const uint32_t gone = in.nowMs - k.ms;
    if (gWaves.key != kKey || gone > 2000u) {   // the page opens
        gWaves.key = kKey;
        memset(&land(), 0, sizeof(Land));
        memset(&k, 0, sizeof k);
        k.trace.begin();
        k.lane = in.lane;
        k.last = -1;
        k.top = k.seenTop = 0.05f;
        k.level = levelOf(in.gain);
        k.pan = in.pan;
        k.echo = in.echo;
        k.room = in.room;
        k.sway = in.sway;
        k.ms = in.nowMs - 33u;
    } else if (k.lane != in.lane) {
        memset(land().up, 0, sizeof land().up);
        k.trace.other();
        // what sinks goes on from where it is
        if (k.sinking > 0.05f)
            for (uint8_t& v : land().stood) v = (uint8_t)whole((float)v * soft(k.sinking));
        else k.sankC = k.c;
        k.sinking = 1.0f;
        k.lane = in.lane;
        k.top = k.seenTop = 0.05f;   // the boat stays
        memset(k.raised, 0, sizeof k.raised);
    }
    const float dt = fminf((float)(in.nowMs - k.ms), 100.0f);
    k.ms = in.nowMs;
    k.c = in.c;
    const auto to = [&](float& v, float goal, float tau) { v += (goal - v) * eased(dt, tau); };
    to(k.level, levelOf(in.gain), 65.0f);
    to(k.pan, in.pan, 93.0f);
    to(k.echo, in.echo, 93.0f);
    to(k.room, in.room, 93.0f);
    to(k.sway, in.sway, 93.0f);
    to(k.run, in.playing || k.trace.bright() > 0.05f ? 1.0f : 0.0f, 400.0f);   // after STOP it comes to rest
    if (k.run > 0.02f) k.swell += k.run * dt / 133.0f;
    const float bow = 1.0f - 0.75f * in.pump * in.duck;
    if (in.playing) hearLand(k, in, dt, bow);
    to(k.seenTop, k.top, 350.0f);
    k.trace.hear(in.ring, in.head, dt);

    const Ages age{k.last < 1 ? 0 : k.last - 1};
    // The older land comes down to a louder hit's measure at once, and up again only when it is drawn anew.
    const float raised = powf(k.seenTop, -0.8f);
    for (int p = 0; p < kPairs; ++p) {
        const int behind = age.behind(p);
        if (behind < k.behind[p] || k.raised[p] > 1.04f * raised || k.raised[p] <= 0.0f) k.raised[p] = raised;
        k.behind[p] = (uint8_t)behind;
    }
    for (int i = 0; i < kAcross; ++i) work().late[i] = (uint8_t)(16 * age.step(i));
    sunAndHills(cv, k.pan);
    if (k.sinking > 0.05f) {
        for (int i = 0; i < kAcross; ++i) work().echo[i] = (int16_t)whole((float)land().stood[i] * soft(k.sinking));
        const int left = whole(255.0f * fminf(1.0f, k.sinking));
        layer(cv, mix(mix(k.sankC, 0xb48ca0, 150), kFar, left), mix(mix(k.sankC, kFar, 34), kFar, left),
              [&](int i, int& t, int&) { t = work().echo[i]; });
        k.sinking -= dt / 330.0f;
    }
    shapeLand(k, in, age);
    drawLand(cv, k, in, age);
    if (k.sinking <= 0.05f)
        for (int i = 0; i < kAcross; ++i) land().stood[i] = (uint8_t)work().here[i];

    to(k.bob, fminf(1.0f, in.loud / k.top), 115.0f);
    const int lift = in.playing ? whole(1.6f * k.bob) : 0;
    for (int side = 0; side < 2; ++side) {
        const int x = age.at + 6 - side * kAcross;
        boat(cv, x, kSea / kPx + 1 - lift, in.c);
        if (lift) cv.fill(kPx * (x - 4), kSea, 11 * kPx, kPx * lift, 0x4c5c90);
    }
    constexpr int kWake = 3;
    // its wake
    for (int i = 0; i < kWake; ++i)
        cv.fill(kPx * (age.at - 6 - 9 * i), kSea + kPx * (1 + i), kPx * (9 - 2 * i), kPx, 0xd8b4b8, 200 - 50 * i);
    nearWater(cv, k, in, dt, bow);
}

}   // namespace scenes
}   // namespace gfx
