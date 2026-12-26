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

constexpr int kAcross = kWidth / kPx, kSea = 249, kUp = 46;   // columns; the sea's edge, screen px; how high land may stand, art px
constexpr float kFine = 64.0f;                                // heights are worked out in this much of an art pixel
constexpr uint32_t kKey = 0x53434f50u;                        // whose the pages' scratch is
constexpr uint32_t kDusk = 0x40305c, kFar = 0x7c5278;         // the shade, and what is long past

// What the page keeps from one picture to the next lies where the other pages keep theirs (gfx/WaveScratch.h), so a page that opens starts from calm water
struct Land {
    uint8_t up[kAcross];      // how loud it was at a column, the root of it, PUMP in it
    uint8_t highs[kAcross];   // its share of highs, 64: as much as there is of it
    uint8_t stood[kAcross];   // as it was drawn: what goes under when another lane is picked
};
struct Kept {
    Trace trace;
    uint32_t ms, c, sankC;    // c: the lane's; sankC: the one's before it
    int lane, last;           // last: the column the boat was at, -1: nowhere yet
    float top, seenTop, level, pan, echo, room, sway, bob, high, lit, sinking;
    float run, swell;         // how much the water moves by itself, 0..1, and how far it has gone, in its steps of 133 ms
    float owed;               // ms of sound that stand in no column yet
};
static_assert(sizeof(Land) <= 3 * sizeof(Wave), "it fits the waves' scratch");   // count-ok: gWaves.a, b, c
static_assert(sizeof(Kept) <= sizeof(PictureVoice) && alignof(Kept) <= 8, "so does the rest");
Land& land() { return *reinterpret_cast<Land*>(&gWaves.a); }
Kept& kept() { return *reinterpret_cast<Kept*>(&gPictureVoice); }

// What is worked out for one picture: a value a column
struct Work { int16_t lo[kAcross], hi[kAcross], here[kAcross], echo[kAcross], ring[kAcross], cap[kAcross], shade[kAcross]; uint8_t pick[kAcross]; };
static_assert(sizeof(Work) <= sizeof(Columns), "it fits the pages' scratch");
Work& work() { return *reinterpret_cast<Work*>(&gColumns); }

int wrap(int i) { return (i % kAcross + kAcross) % kAcross; }
float soft(float v) { v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; return v * v * (3.0f - 2.0f * v); }
int whole(float v) { return (int)lroundf(v); }
float levelOf(float db) { return db <= theatre::kOff ? 0.0f : powf(10.0f, (db - 6.0f) / 46.0f); }   // nothing of a lane that isn't heard

int sunAt(float pan) { return whole((float)kAcross * (0.5f + 0.4f * pan)); }   // PAN: its column

// Columns since the boat was there. Everything goes by this, so nothing happens to the land when the boat comes in again at the left
struct Ages {
    int at;
    int of(int i) const { return (at - i + kAcross) % kAcross; }
    bool near(int i, int j) const { const int d = of(i) - of(j); return d > -9 && d < 9; }   // the boat is not between them
    static constexpr int kSteps = 11, kFrom = 100, kEach = 13;   // it goes into the dusk in so many steps
    int step(int i) const { const int s = (of(i) - kFrom) / kEach; return s < 0 ? 0 : s >= kSteps ? kSteps - 1 : s; }
    float stands(int i) const {   // it rises behind the boat, lies lower the longer ago it was, and is under before the boat comes
        const float n = (float)of(i);
        return fminf(soft((n + 1.0f) * 0.1f), soft(((float)kAcross - n - 9.0f) / 26.0f)) * (1.0f - 0.5f * soft((n - (float)kFrom) / 130.0f));
    }
};

void hearLand(Kept& k, const ScopeIn& in, float dtMs, float bow) {
    const int now = (int)(in.through * (float)kAcross) % kAcross;
    const int n = k.last < 0 ? 0 : wrap(now - k.last), from = k.last < 0 ? now : k.last;
    k.last = now;
    k.owed += dtMs;
    if (n > kAcross / 10 || !in.ring) k.owed = 0.0f;   // it was somewhere else: what lies between was not heard
    if (n > kAcross / 10 || !in.ring || !n) return;
    k.top = fmaxf(k.top - k.top * eased(dtMs, 16600.0f), 0.01f);
    const int fresh = (int)fminf(2000.0f, k.owed * 22.05f);   // samples since a column was last written
    k.owed = 0.0f;
    const auto s = [&](int i) { return (float)in.ring[(in.head + i) & 2047] * (1.0f / 32768.0f); };   // count-ok: gfx::spectrum::kSamples, a power of two
    for (int c = 0; c < n; ++c) {
        const int a = 2048 - fresh + c * fresh / n, b = 2048 - fresh + (c + 1) * fresh / n;
        float up = 0.0f, loud = 1e-5f, highs = 0.0f;
        for (int i = a > 4 ? a : 4; i < b; ++i) {
            const float v = s(i);
            up = fmaxf(up, v);
            loud = fmaxf(loud, fabsf(v));
            highs = fmaxf(highs, fabsf(v - 4.0f * s(i - 1) + 6.0f * s(i - 2) - 4.0f * s(i - 3) + s(i - 4)));   // what is left of a fast wave, and hardly anything of a slow one
        }
        k.top = fmaxf(k.top, loud);
        const int at = wrap(from + c);
        land().up[at] = (uint8_t)whole(255.0f * sqrtf(fminf(1.0f, up * bow)));
        land().highs[at] = (uint8_t)fminf(255.0f, 64.0f * highs / loud);
    }
}

// The land's outline, and the rows on it, into work(): `here`, `echo` and `ring` as they stand, in art pixels
void shapeLand(const Kept& k, const ScopeIn& in, const Ages& age) {
    Work& w = work();
    int16_t *const a = w.lo, *const b = w.hi;
    const auto around = [&](const int16_t* v, int i, int reach, auto&& take) { for (int q = -reach; q <= reach; ++q) if (const int j = wrap(i + q); age.near(i, j)) take(v[j]); };
    for (int i = 0; i < kAcross; ++i) { const float v = (float)land().up[i] / 255.0f; a[i] = (int16_t)(kFine * (float)kUp * fminf(4.0f, k.level * powf(v * v / k.seenTop, 0.8f))); }
    for (int i = 0; i < kAcross; ++i) { int most = 0; around(a, i, 2, [&](int v) { most = v > most ? v : most; }); b[i] = (int16_t)most; }
    for (int i = 0; i < kAcross; ++i) { int all = 0, n = 0; around(b, i, 2, [&](int v) { all += v; ++n; }); w.here[i] = (int16_t)(all / n); }
    for (int i = 0; i < kAcross; ++i) {   // a slope up to a hit, and stone that isn't ruled: up to a twelfth, always the same at the same place
        static constexpr float kFoot[] = {1.0f, 0.86f, 0.66f, 0.50f, 0.34f, 0.22f, 0.13f, 0.06f};
        const auto rough = [](int n) { return (float)((uint32_t)n * 2654435761u >> 16 & 255) / 127.5f - 1.0f; };
        float most = 0.0f;
        for (int q = 0; q < 8; ++q) if (const int j = wrap(i + q); age.near(i, j)) most = fmaxf(most, (float)w.here[j] * kFoot[q]);   // count-ok: kFoot's
        a[i] = (int16_t)(most * (1.0f + 0.051f * rough(i / 5) + 0.034f * rough(i / 2 + 900)));
    }
    for (int i = 0; i < kAcross; ++i) { const int l = a[wrap(i - 1)], m = a[i], r = a[wrap(i + 1)]; b[i] = (int16_t)(l < m ? (l < r ? l : r) : m < r ? m : r); }   // no posts
    for (int i = 0; i < kAcross; ++i) { const int l = b[wrap(i - 1)], m = b[i], r = b[wrap(i + 1)]; w.here[i] = (int16_t)(l > m ? (l > r ? l : r) : m > r ? m : r); }

    const float ms = 480000.0f / fmaxf(in.bpm, 10.0f) / (float)kAcross;   // a column's time, two bars being eight beats
    const float keeps = expf(-3.4f * ms / fmaxf(in.roomMs, 150.0f)), ringing = 0.95f * powf(k.room, 0.6f), first = 0.9f * powf(k.echo, 0.6f), next = 0.35f + 0.6f * in.again;
    const int step = whole(in.echoMs / ms) < 3 ? 3 : whole(in.echoMs / ms);
    float still = 0.0f;
    for (int n = 1; n <= kAcross; ++n) {   // from the oldest to where the boat is
        const int i = wrap(age.at + n);
        still = fmaxf(still * keeps, (float)w.here[i]);
        w.ring[i] = (int16_t)(still * ringing / kFine);
        float e = 0.0f, part = first;
        for (int m = 1; m <= 4 && m * step < kAcross - 40 && n > m * step; ++m, part *= next) e = fmaxf(e, part * (float)w.here[wrap(i - m * step)]);
        w.echo[i] = (int16_t)e;
    }
    for (int i = 0; i < kAcross; ++i) {
        const float stands = age.stands(i) / kFine, most = 1.06f * (float)kUp * kFine;
        w.here[i] = (int16_t)whole(fminf(most, w.here[i]) * stands);
        w.echo[i] = (int16_t)whole(fminf(most, w.echo[i]) * stands);
    }
    constexpr int kAround = 3, kLeft = 44, kRight = 40;   // columns
    for (int i = 0; i < kAcross; ++i) {
        float highs = 0.0f, all = 1e-3f;
        for (int q = -kAround; q <= kAround; ++q) if (const int j = wrap(i + q); age.near(i, j)) { const float v = (float)land().up[j]; highs += v * v * (float)land().highs[j]; all += v * v; }
        const int lit = whole((float)w.here[i] * fminf(0.8f, 0.34f * powf(highs / all / 115.0f, 1.7f)));
        w.cap[i] = (int16_t)(lit < 1 ? 1 : lit);
    }
    // The side away from the light, which each rise has by where the sun stands: all of that side, then under a crooked ridge down from its top
    const int sun = sunAt(k.pan);
    memset(w.shade, 0, sizeof w.shade);
    const int16_t* const h = w.here;
    for (int i = 0; i < kAcross; ++i) {
        bool top = h[i] >= 7;   // count-ok: art px, under it nothing is made out
        for (int q = 1; q <= 10 && top; ++q) top = h[i] > h[wrap(i - q)] && h[i] >= h[wrap(i + q)];
        if (!top) continue;
        const int lit = i < sun ? 1 : -1;   // which way the sun is
        int low = h[i], foot = 0;
        for (int q = 0; q < kLeft; ++q) {
            const int j = wrap(i - lit * q);
            if (h[j] > low + 7 || !h[j] || !age.near(j, wrap(j + lit))) break;
            if (h[j] < low) { low = h[j]; foot = q; }
        }
        for (int q = 0; q <= foot; ++q) { const int j = wrap(i - lit * q), up = q < 2 ? h[j] : (int)((float)(foot - q) * 1.5f + 2.5f * sinf((float)j * 0.9f)) + 1; w.shade[j] = (int16_t)(up < h[j] ? up : h[j]); }
        for (int q = 1; q < kRight; ++q) {
            const int j = wrap(i + lit * q), up = h[i] - (int)(fmaxf((float)q * 2.6f, 3.5f * (float)(h[i] - h[j])) + 3.0f * sinf((float)q * 0.8f + (float)i) + 1.0f);
            if (up <= 0 || !age.near(j, wrap(j - lit))) break;
            const int most = up < h[j] ? up : h[j];
            if (most > w.shade[j]) w.shade[j] = (int16_t)most;
        }
    }
}

// Runs of columns where `on`, each a strip `rows` high whose foot is `y`, screen px
template <class On> void strips(Canvas& cv, int y, int rows, uint32_t c, int alpha, On&& on) {
    for (int i = 0, from = -1; i <= kAcross; ++i) {
        const bool yes = i < kAcross && on(i);
        if (yes && from < 0) from = i;
        if (!yes && from >= 0) { cv.fill(kPx * from, y - kPx * rows, kPx * (i - from), kPx * rows, c, alpha); from = -1; }
    }
}

// One layer of the land, from its fresh colour to its late one: `span` gives a column's top and foot, art px over the sea
template <class Span> void layer(Canvas& cv, const Ages& age, uint32_t fresh, uint32_t late, Span&& span) {
    Work& w = work();
    memset(w.pick, 0, sizeof w.pick);
    for (int i = 0; i < kAcross; ++i) { int top = 0, foot = 0; span(i, top, foot); w.lo[i] = (int16_t)(kSea - kPx * top); w.hi[i] = (int16_t)(kSea - kPx * foot); }
    for (int i = 0; i < kAcross;) {   // a stretch of one step of the dusk, without what is empty at its ends
        const int step = age.step(i);
        int from = -1, to = i;
        for (; i < kAcross && age.step(i) == step; ++i) if (w.lo[i] < w.hi[i]) { if (from < 0) from = i; to = i + 1; }
        if (from >= 0) cv.columns(kPx * from, w.lo + from, w.hi + from, w.pick, to - from, mix(late, fresh, 255 * step / (Ages::kSteps - 1)), 0, kPx);
    }
}

void sunAndHills(Canvas& cv, float pan) {   // the last light, and its path under it
    constexpr int kSunTop = 73;
    static constexpr uint8_t kWide[] = {10, 18, 25, 31, 36, 40, 43, 45, 46, 47}, kCore[] = {0, 0, 0, 9, 16, 21, 25, 27, 29, 30};
    const int x = sunAt(pan);
    for (int i = 0; i < (int)sizeof kWide; ++i) {
        cv.fill(kPx * (x - kWide[i]), kPx * (kSunTop + i), 2 * kPx * kWide[i], kPx, 0xf8b478);
        if (kCore[i]) cv.fill(kPx * (x - kCore[i]), kPx * (kSunTop + i), 2 * kPx * kCore[i], kPx, 0xffdc9c);
    }
    const auto hill = [](int i) { return 1.9f + 1.4f * sinf((float)i * 0.043f + 0.6f) + 0.9f * sinf((float)i * 0.107f + 2.0f); };
    for (int row = 1; row <= 4; ++row) strips(cv, kSea - kPx * (row - 1), 1, 0x84587c, 255, [&](int i) { return hill(i) >= (float)row; });   // count-ok: art px, their highest
    static constexpr struct { int8_t dx, down, wide; } kGlints[] = {{-15, 2, 30}, {-9, 4, 22}, {-13, 7, 19}, {-4, 11, 14}, {-9, 16, 10}, {0, 22, 8}};
    for (const auto& g : kGlints) cv.fill(kPx * (x + g.dx), kSea + kPx * g.down, kPx * g.wide, kPx, 0xffd8a0, 210);
}

void drawLand(Canvas& cv, const Kept& k, const ScopeIn& in, const Ages& age) {
    const Work& w = work();
    const uint32_t c = in.c, pale = mix(0xfffaf0, c, 120), late = mix(c, kFar, 34);
    const int16_t* const h = w.here;
    if (k.echo > 0.01f) layer(cv, age, mix(c, 0xa06c84, 96), late, [&](int i, int& t, int&) { t = w.echo[i]; });
    layer(cv, age, mix(c, 0x6c4460, 214), late, [&](int i, int& t, int&) { t = h[i]; });
    const auto cap = [&](int i, int& t, int& u) { t = h[i]; u = t - w.cap[i] > 0 ? t - w.cap[i] : 0; };
    layer(cv, age, mix(pale, c, 150), mix(c, late, 40), [&](int i, int& t, int& u) { if (w.shade[i] < h[i]) cap(i, t, u); });
    layer(cv, age, mix(c, 0x483060, 150), late, [&](int i, int& t, int&) { t = w.shade[i]; });
    layer(cv, age, mix(mix(pale, c, 110), 0x584070, 165), late, [&](int i, int& t, int& u) { if (w.shade[i] >= h[i]) cap(i, t, u); });
    // in the water, broken by it; none of what is long past. CHORUS sways it
    const float swing = k.swell * 0.56f;
    constexpr int kRows = 7;
    for (int row = 0; row < kRows; ++row) {
        const int aside = whole(9.0f * k.sway * sinf(swing + (float)row * 1.1f));
        strips(cv, kSea + kPx * (2 + 2 * row), 1, mix(c, kDusk, 150), 150 - 14 * row, [&](int i) { const int j = i + aside; return j >= 0 && j < kAcross && age.step(j) < 4 && (float)h[j] * (0.42f + 0.3f * k.sway) > (float)(2 * row); });
    }
    if (k.room > 0.01f) {   // REVERB: banks, each a long row with a shorter one on it; the more of it the longer, the lower a sound they need and the paler
        static constexpr struct { uint8_t y, on, off, at; } kMist[] = {{3, 58, 14, 0}, {8, 46, 25, 21}, {14, 38, 31, 8}, {21, 30, 38, 44}, {28, 22, 47, 19}};
        for (const auto& m : kMist) {
            const int on = whole((float)m.on * (0.45f + 0.8f * k.room)), least = whole((float)m.y * (1.3f - k.room)), pale = 85 + whole(90.0f * k.room);
            for (int part = 0; part < 4; ++part) {   // count-ok: the two rows, near and long past
                const int in = part & 1 ? 5 : 0;
                strips(cv, kSea - kPx * (m.y + (part & 1) - 1), 1, 0xe0a8a0, part > 1 ? pale / 2 : pale, [&](int i) {
                    const int a = age.of(i), x = (i + m.at) % (m.on + m.off);
                    return (part > 1 ? a >= 110 && a < 190 : a > 6 && a < 110) && w.ring[i] > least && x >= in && x < on - 2 * in;
                });
            }
        }
    }
}

void boat(Canvas& cv, int mast, int foot, uint32_t flag) {   // art px; foot: the row under its hull
    static const char* const kRows[] = {".......mfff......", ".......mffff.....", ".......mff.......", "......om.........", ".....ojms........", ".....ojmss.......", "....ojjmsss......", "....ojjmssss.....",
                                        "...ojjjmsssss....", "...ojjjmsssss....", "..ojjjjmssssss...", "..ojjjjmsssssss..", ".......m.........", ".hhhhhhhhhhhhhhh.", "..HHHHHHHHHHHHH..", "...HHHHHHHHHHH..."};
    constexpr int kTall = (int)(sizeof kRows / sizeof kRows[0]), kMast = 7;
    for (int r = 0; r < kTall; ++r)
        for (const char* p = kRows[r]; *p;) {
            int n = 1;
            while (p[n] == *p) ++n;
            const uint32_t c = *p == 'f' ? flag : *p == 'j' ? 0xe4c8b4 : *p == 's' ? 0xfbe6d0 : *p == 'h' ? 0xc83c30 : *p == 'H' ? 0x782430 : 0x3c2c40;
            if (*p != '.') cv.fill(kPx * (mast - kMast + (int)(p - kRows[r])), kPx * (foot - kTall + r), kPx * n, kPx, c);
            p += n;
        }
}

void nearWater(Canvas& cv, Kept& k, const ScopeIn& in, float dtMs, float bow) {
    constexpr int kMiddle = 352, kFoot = 480, kMid = kMiddle * Canvas::kFine;   // kFoot: under the lower knobs' tops
    int16_t *const y = gColumns.a, *const band = gColumns.b;
    k.high += (80.0f * powf(k.trace.tall() * k.level, 0.6f) * bow - k.high) * eased(dtMs, 65.0f);
    constexpr float kFine = (float)Canvas::kFine;
    const float calm = 1.0f - fminf(1.0f, k.high / 14.0f), swing = k.swell * 0.133f;
    for (int i = 0; i < kWidth; ++i) y[i] = (int16_t)whole(kFine * ((float)kMiddle - k.high * k.trace.at(i) + calm * (2.6f * sinf((float)i * 0.0131f + swing * 0.9f) + 1.6f * sinf((float)i * 0.0293f - swing * 0.6f))));
    static constexpr struct { uint8_t reach, down; float much; uint32_t c; } kDeeper[] = {{0, 0, 1.0f, 0x3c78a4}, {14, 18, 0.92f, 0x2a5490}, {45, 42, 0.45f, 0x20386c}, {110, 74, 0.12f, 0x181e4c}};   // each the calmer the deeper it is
    for (const auto& d : kDeeper) {
        int all = 0, n = 0;
        const int step = d.much < 0.5f ? 2 : 1;
        for (int i = 0; i < d.reach; ++i) { all += y[i] - kMid; ++n; }
        for (int i = 0; i < kWidth; ++i) {
            if (i + d.reach < kWidth) { all += y[i + d.reach] - kMid; ++n; }
            if (i - d.reach - 1 >= 0) { all -= y[i - d.reach - 1] - kMid; --n; }
            const int deep = kMid + d.down * Canvas::kFine + whole(d.much * (float)all / (float)n), least = d.down ? y[i] + (5 + d.down / 6) * Canvas::kFine : y[i];
            band[i] = (int16_t)(deep > least ? deep : least);
        }
        for (int i = 0; i < kWidth; ++i) band[i] = (int16_t)((band[i] + step * Canvas::kFine / 2) / (step * Canvas::kFine) * step);   // (water, not the sound: whole px and the deepest by two, so what lies calm is not sent again)
        cv.curve(0, band, kWidth, 1, d.c, kFoot, d.c, 255);
    }
    k.lit += (k.trace.bright() * (1.0f - calm) - k.lit) * eased(dtMs, 65.0f);
    cv.line(0, y, kWidth, 3, mix(mix(0xfffaf0, in.c, 120), 0x6ca4c0, whole(255.0f * fminf(1.0f, k.lit * 1.4f))));
}

}  // namespace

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
        k.pan = in.pan; k.echo = in.echo; k.room = in.room; k.sway = in.sway;
        k.ms = in.nowMs - 33u;
    } else if (k.lane != in.lane) {
        memset(land().up, 0, sizeof land().up);
        k.trace.other();
        if (k.sinking > 0.05f) for (uint8_t& v : land().stood) v = (uint8_t)whole((float)v * soft(k.sinking));   // lanes gone through quickly: what sinks goes on from where it is
        else k.sankC = k.c;
        k.sinking = 1.0f;
        k.lane = in.lane;
        k.top = k.seenTop = 0.05f;   // (the boat stays where it is)
    }
    const float dt = fminf((float)(in.nowMs - k.ms), 100.0f);
    k.ms = in.nowMs;
    k.c = in.c;
    const auto to = [&](float& v, float goal, float tau) { v += (goal - v) * eased(dt, tau); };
    to(k.level, levelOf(in.gain), 65.0f);
    to(k.pan, in.pan, 93.0f); to(k.echo, in.echo, 93.0f); to(k.room, in.room, 93.0f); to(k.sway, in.sway, 93.0f);
    to(k.run, in.playing || k.trace.bright() > 0.05f ? 1.0f : 0.0f, 400.0f);   // after STOP it comes to rest
    if (k.run > 0.02f) k.swell += k.run * dt / 133.0f;
    const float bow = 1.0f - 0.75f * in.pump * in.duck;
    if (in.playing) hearLand(k, in, dt, bow);
    to(k.seenTop, k.top, 350.0f);   // a louder hit: the older land comes down to its measure
    k.trace.hear(in.ring, in.head, dt);

    const Ages age{k.last < 1 ? 0 : k.last - 1};
    sunAndHills(cv, k.pan);
    if (k.sinking > 0.05f) {   // the lane before this one
        for (int i = 0; i < kAcross; ++i) work().echo[i] = (int16_t)whole((float)land().stood[i] * soft(k.sinking));
        const int left = whole(255.0f * fminf(1.0f, k.sinking));   // of the colours it had
        layer(cv, age, mix(mix(k.sankC, 0xb48ca0, 150), kFar, left), mix(mix(k.sankC, kFar, 34), kFar, left), [&](int i, int& t, int&) { t = work().echo[i]; });
        k.sinking -= dt / 330.0f;
    }
    shapeLand(k, in, age);
    drawLand(cv, k, in, age);
    if (k.sinking <= 0.05f) for (int i = 0; i < kAcross; ++i) land().stood[i] = (uint8_t)work().here[i];

    to(k.bob, fminf(1.0f, in.loud / k.top), 115.0f);
    const int lift = in.playing ? whole(1.6f * k.bob) : 0;
    for (int side = 0; side < 2; ++side) {   // count-ok: it goes out at one side as it comes in at the other
        const int x = age.at + 6 - side * kAcross;
        boat(cv, x, kSea / kPx + 1 - lift, in.c);
        if (lift) cv.fill(kPx * (x - 4), kSea, 11 * kPx, kPx * lift, 0x4c5c90);
    }
    constexpr int kWake = 3;
    for (int i = 0; i < kWake; ++i) cv.fill(kPx * (age.at - 6 - 9 * i), kSea + kPx * (1 + i), kPx * (9 - 2 * i), kPx, 0xd8b4b8, 200 - 50 * i);   // its wake
    nearWater(cv, k, in, dt, bow);
}

}  // namespace scenes
}  // namespace gfx
