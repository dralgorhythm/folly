#include <math.h>
#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/scenes/EffectScenes.h"

// RESONATOR's place. The bottles are two sheets worked out for each picture: the glass, which the evening is seen
// through, and over it the outlines, the shine and the waterline.
namespace gfx::scenes {
namespace {

constexpr int kSill = 104, kFoot = kSill + 3, kSunX = 236, kLeft = 42;   // as tools/art/window_sill.py has them
// a bottle's part of the sheets; their first row is their keys'
constexpr int kEach = 36, kHigh = 64, kSheetW = kEach * Sill::kBottles;
constexpr int kClothW = 56, kClothH = kSill;
// the most anything moves in a picture, art pixels
constexpr float kMost = 4.0f;
constexpr Figure kMilo[] = {{2, 2, 38, 30}, {42, 2, 38, 30}}, kSun = {90, 12, 21, 21},
                 kGlow[] = {{139, 3, 39, 39}, {111, 8, 29, 29}}, kHills = {2, 50, 46, 28};
constexpr int kHillsX = 214, kHillsY = 76;

enum Glass : uint8_t { CLEAR, KEY1, KEY2, DARK, MID, LITE, CORE, WATER, DEEP };
enum Line : uint8_t { OUT = 3, RIM, RIM_LIT, SHINE, BASE, WAVE };
enum Cloth : uint8_t { PALE = 3, FOLD, SHADE, HEM, UNDER };

struct Shape {
    uint32_t glass;
    float wide, neck, tall;
};
constexpr Shape kShape[Sill::kBottles] = {{0xa8682c, 1.0f, 0.34f, 0.24f},
                                          {0x5c8c50, 0.86f, 0.36f, 0.32f},
                                          {0x98aca4, 1.12f, 0.4f, 0.2f},
                                          {0x8c5434, 0.9f, 0.34f, 0.3f}};

struct State {
    float tall[Sill::kBottles], ring[Sill::kBottles], x[Sill::kBottles];
    float fill, far, tone, width, cut, apart, wet, pipe, push, rock;   // rock: where the beat is, in cycles
};
State gState;
Backdrop gGlass[Sill::kBottles], gLine[Sill::kBottles], gCloth;   // the picture is drawn after this has returned
SheetRoom gSheets((size_t)(kSheetW*(kHigh + 1) + kClothW / 2 * (kClothH + 1)));

// `c` at `by` parts of itself, with `add` parts of `light` on it
uint32_t shade(uint32_t c, float by, float add = 0.0f, uint32_t light = 0) {
    uint32_t out = 0;
    for (int at = 0; at < 24; at += 8) {
        const float v = (float)(c >> at & 255) * by + (float)(light >> at & 255) * add;
        out |= (uint32_t)(v < 255.0f ? v : 255.0f) << at;
    }
    return out;
}
// Of its own colour, in hundredths: how much, and more as it sings; how much of `light`, and more of that
struct Ink {
    int8_t by, sung, add, lit;
    uint32_t light;
};
constexpr Ink kGlass[] = {{46, 18, 0, 0, 0},           {60, 34, 0, 0, 0},          {62, -20, 22, 36, 0xfff4cd},
                          {50, -32, 26, 52, 0xfff8d7}, {62, 22, 100, 0, 0x14222a}, {46, 24, 100, 0, 0x08141c}};
constexpr Ink kLines[] = {{28, 0, 0, 0, 0},          {60, 34, 0, 0, 0}, {62, -20, 22, 36, 0xfff4cd},
                          {40, 0, 100, 0, 0xa5a5a5}, {62, 30, 0, 0, 0}, {30, 0, 100, 0, 0xafafaf}};
constexpr int kInks = (int)(sizeof(kGlass) / sizeof(kGlass[0]));
void inked(uint32_t* out, const Ink* ink, uint32_t c, float ring) {
    for (int i = 0; i < kInks; ++i, ++ink)
        out[i] = shade(c, 0.01f * ((float)ink->by + (float)ink->sung * ring),
                       0.01f * ((float)ink->add + (float)ink->lit * ring), ink->light);
}

struct Sheet {
    uint8_t* px;
    int w;
    void clear(int h) const {
        memset(px, 0, (size_t)(w / 2 * (h + 1)));
        px[0] = CLEAR | KEY1 << 4;   // the sheet's keys (gfx/Cast.h): not used here
        px[1] = KEY2 | KEY2 << 4;
    }
    void put(int x, int y, uint8_t c) const {
        uint8_t& b = px[(y + 1) * (w / 2) + (x >> 1)];
        b = (uint8_t)(x & 1 ? (b & 15) | c << 4 : (b & 240) | c);
    }
    const Backdrop& as(Backdrop& b, int h, const uint32_t* inks, int n) const {
        memset(b.pal, 0, sizeof b.pal);
        for (int i = 0; i < n; ++i) b.pal[KEY2 + 1 + i] = rgb565(inks[i]);
        b.px = px;
        b.w = (int16_t)w;
        b.h = (int16_t)(h + 1);
        b.art = kPx;
        b.live = true;
        return b;
    }
};

float halfOf(int k, float tall, float pipe) {
    return fminf(15.5f, fmaxf(6.0f, tall * 0.2f * kShape[k].wide + 3.0f)) * (1.0f - pipe) +
        (7.6f - 0.5f * (float)k) * pipe;
}

void bottle(const Sheet& glass, const Sheet& line, int k, const State& s, uint32_t ms) {
    const Shape& b = kShape[k];
    const int n = nearest(s.tall[k]), mid = k * kEach + kEach / 2, top = kHigh - n;
    const float w = halfOf(k, s.tall[k], s.pipe),
                neck = fmaxf(2.2f, w * b.neck) * (1.0f - s.pipe) + (w - 0.6f) * s.pipe;
    const int throat = (int)((float)n * (b.tall * (1.0f - s.pipe) + 0.10f * s.pipe)),
              shoulder = (int)fmaxf(3.0f, w * 0.8f);
    const auto half = [&](int j) {
        if (j < throat) return neck;
        const float q = 1.0f - fminf((float)(j - throat) / (float)shoulder, 1.0f);
        return neck + (w - neck) * sqrtf(1.0f - q * q);
    };
    // NOTE: more water, less air, higher
    const int room = n - throat - shoulder / 2 - 3, level = n - 3 - nearest((float)room * s.fill);
    // DETUNE: a sharper string has more in it, and they rock as they beat
    static constexpr int8_t kSharp[] = {0, 3, -3, 6};
    const float sets = s.apart * (float)kSharp[k],
                tips = 5.0f * sqrtf(s.apart) * (k & 1 ? -1.0f : 1.0f) * cosf(2.0f * kPi * s.rock);
    const auto rowAt = [&](float u) {
        const int row = level - nearest(sets + tips * (u - 0.5f));
        return row < throat + 2 ? throat + 2 : row > n - 3 ? n - 3 : row;
    };
    for (int j = 0; j < n; ++j) {
        const bool lip = j < 3, foot = j >= n - 2;
        const float r = lip ? neck + 1.4f : foot && j == n - 1 ? w - 1.0f : half(j);
        const int x0 = mid - nearest(r), x1 = mid + nearest(r), wide = x1 - x0;
        for (int x = x0; x < x1; ++x) {
            const int in = x - x0;
            const float u = ((float)in + 0.5f) / (float)wide;
            if (lip) {
                line.put(x, top + j, in && u < 0.4f ? RIM_LIT : RIM);
                continue;
            }
            const bool wet = j >= rowAt(u);
            uint8_t c = j < throat ? (u < 0.25f       ? DARK
                                          : u < 0.5f  ? MID
                                          : u < 0.75f ? CORE
                                                      : MID)
                : u < 0.16f        ? DARK
                : u < 0.40f        ? MID
                : u < 0.52f        ? LITE
                : u < 0.74f        ? CORE
                : u < 0.88f        ? MID
                                   : DARK;
            if (wet) c = c == CORE || c == LITE ? WATER : DEEP;
            glass.put(x, top + j, c);
            if (!in || in == wide - 1 || j == 3) line.put(x, top + j, OUT);
            else if (foot) line.put(x, top + j, BASE);
            // where the window shows on it
            else if (wide > 9 && j > throat + 2 && j < n - 5 && (in == 2 || (in == 3 && j < throat + shoulder + 8)))
                line.put(x, top + j, SHINE);
        }
    }
    const int q = nearest(half(level)) - 1;
    for (int i = -q; i < q; ++i)
        line.put(mid + i,
                 top + rowAt(0.5f + 0.5f * (float)i / (float)(q + 1)) +
                     nearest(1.7f * s.ring[k] * sinf((float)i * 0.9f + (float)(ms % 100000u) * 0.022f)),
                 WAVE);
}

int curtain(const Sheet& to, const State& s) {
    const float push = s.push * (1.0f - 0.45f * s.cut);
    const int hem = nearest((float)kSill - 66.0f * s.cut);
    for (int y = 0; y < hem; ++y) {
        const float q = (float)y * (1.0f / (float)kSill),
                    r = 21.0f + q * q * (6.0f + 24.0f * push) + 2.2f * sinf(q * 7.0f + push * 3.0f);
        const int x1 = (int)r < kClothW ? (int)r : kClothW;
        for (int x = 0; x < x1; ++x) {
            const float fold = sinf(((float)x + 1.0f) / (r + 1.0f) * 17.0f + q * 1.5f);
            uint8_t c = x == x1 - 1 ? HEM : fold > 0.35f ? PALE : fold > -0.4f ? FOLD : SHADE;
            if (y >= hem - 3 && hem < kSill) c = y == hem - 3 ? HEM : UNDER;
            to.put(x, y, c);
        }
    }
    return hem;
}

// Who comes to the feeder (tools/art/birds.py COMPANY): a cell each, its feet on the cell's last row.
enum Bird {
    CHICKADEE,
    PECKS,
    FLIES,
    FLIES_DOWN,
    GOLDFINCH,
    CARDINAL = 6,
    DOWNY = 8,
    SPARROW = 10,
    JUNCO = 12,
    CHIPMUNK = 14
};
void bird(Canvas& cv, const Backdrop& cast, int cell, int x, int foot, int flip = 0) {
    constexpr int kEvery = 14, kW = 12, kH = 11;
    cv.figure(x * kPx, (foot - kH) * kPx, kW, kH, cast, 2 + kEvery * cell, 96 - kH, 0, 0, flip);
}
// Each has its turn at a slow act, and is back in its place by the end of it.
void company(Canvas& cv, const Backdrop& cast, const Moves& moves) {
    const uint32_t whose = moves.slow.n % 3, ms = moves.slow.ms, tap = moves.quick.ms;
    const auto pecks = [&](uint32_t who, uint32_t from) {
        const uint32_t in = ms - from;
        return whose == who && in < 1500u && in / 170u % 3u == 1u;
    };
    const auto hops = [&](uint32_t who, uint32_t at) { return whose == who && ms - at < 100u ? 2 : 0; };
    bird(cv, cast, GOLDFINCH + pecks(1, 150), 268, 54);
    bird(cv, cast, DOWNY + (tap < 540u && tap / 60u % 2u == 1u), 267, 78, Canvas::kMirror);
    bird(cv, cast, CARDINAL + (whose == 2 && ms < 900u && ms / 150u % 3u == 1u), 262, 92);
    bird(cv, cast, SPARROW + pecks(2, 700), 218, 92 - hops(2, 400));
    bird(cv, cast, SPARROW + pecks(1, 500), 228, 92 - hops(1, 300), Canvas::kMirror);
    bird(cv, cast, JUNCO + pecks(1, 900), 241, 92 - hops(1, 700));
    bird(cv, cast, CHIPMUNK + (whose != 1 && ms < 1920u && ms / 120u % 2u == 1u), 182, 92);

    // it takes a seed, goes round by the sun to eat it on the wall, and comes back for the next
    constexpr uint32_t kOff = 350, kFlight = 600, kBack = 1850;
    const bool out = whose == 0 && ms - kOff < kBack - kOff, back = whose == 0 && ms - kBack < kFlight;
    const uint32_t in = ms - (back ? kBack : kOff);
    if ((out && in < kFlight) || back) {
        const float u = (float)in / (float)kFlight, q = back ? 1.0f - u : u;
        bird(cv, cast, FLIES + (int)(in / 65u % 2u), nearest(248.0f + 3.0f * q - 30.0f * sinf(kPi * q)),
             nearest(54.0f + 38.0f * q * q), u < 0.5f ? 0 : Canvas::kMirror);
    } else if (out) {
        bird(cv, cast, in / 140u % 3u == 1u ? PECKS : CHICKADEE, 251, 92);
    } else {
        bird(cv, cast, whose == 0 && ms < kOff && ms > 120u ? PECKS : CHICKADEE, 248, 54, Canvas::kMirror);
    }
}

}   // namespace

void windowSill(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Sill& to,
                const Moves& moves) {
    State& s = gState;
    uint8_t* const px = gSheets.px();
    const Sheet glass{px, kSheetW}, line{px + kSheetW / 2 * (kHigh + 1), kSheetW},
        cloth{px + kSheetW * (kHigh + 1), kClothW};
    const float frames = dtMs * 0.03f, most = kMost * frames;
    const auto part = [&](float left) { return opened ? 1.0f : 1.0f - powf(left, frames); };
    const auto go = [&](float& v, float where, float left) { v += (where - v) * part(left); };
    const auto glide = [&](float& v, float where) {
        const float d = (where - v) * part(0.5f);
        v += opened ? d : fmaxf(-most, fminf(most, d));
    };
    // as State has them, from `fill`
    const float knobs[] = {0.06f + 0.88f * to.note, to.ring, to.tone, to.width, to.lowCut, to.apart, to.wet,
                           to.pipes ? 1.0f : 0.0f};
    for (int i = 0; i < 8; ++i) go((&s.fill)[i], knobs[i], 0.57f);
    if (moves.running) s.rock += 0.001f * dtMs * fminf(to.beatHz, 2.5f);
    s.rock -= floorf(s.rock);
    const bool struck = moves.running && moves.past[0] < 110u;   // ms a breath lasts
    go(s.push, struck ? 1.0f : 0.12f + 0.12f * sinf((float)(moves.runMs % 6283u) * 0.001f), struck ? 0.55f : 0.88f);
    const float strong = sqrtf(s.wet);

    if (cast) {
        const uint32_t c = mix(0xfff6d6, 0xec6040, nearest(255.0f * s.tone));
        const int y = nearest(82.0f - 24.0f * s.tone);
        for (int i = 0; i < 2; ++i)
            cv.figure((kSunX - kGlow[i].w / 2) * kPx, (y - kGlow[i].h / 2) * kPx, kGlow[i].w, kGlow[i].h, *cast,
                      kGlow[i].x, kGlow[i].y, c, c, 0, i ? 56 : 41);
        cv.figure((kSunX - kSun.w / 2) * kPx, (y - kSun.h / 2) * kPx, kSun.w, kSun.h, *cast, kSun.x, kSun.y,
                  mix(0xfffae8, c, 150), 0);
        cv.figure(kHillsX * kPx, kHillsY * kPx, kHills.w, kHills.h, *cast, kHills.x, kHills.y, 0, 0);
        company(cv, *cast, moves);
    }

    float sings[Sill::kBottles];   // in eighths: a quiet one is not sent again
    for (int k = 0; k < Sill::kBottles; ++k) {
        glide(s.tall[k], fmaxf(24.0f, 63.0f - 1.1f * (float)to.up[k]));
        const float now = sqrtf(unit(to.level[k]));
        go(s.ring[k], now, now > s.ring[k] ? 0.25f : 0.80f);
        glide(s.x[k], 144.0f + ((float)k - 1.5f) * (26.0f + 21.0f * s.width));
        sings[k] = (float)nearest(8.0f * s.ring[k] * strong) * (1.0f / 8.0f);
    }

    const float far = (16.0f + 30.0f * s.far) * (0.2f + 0.8f * strong), low = 0.75f + 0.25f * s.tone;
    for (int k = 0; k < Sill::kBottles; ++k) {
        const float w = halfOf(k, s.tall[k], s.pipe), n = far * (0.50f + 0.35f * s.ring[k]);
        const uint32_t lit = shade(lane, k & 1 ? 0.9f : 0.76f, 1.0f, 0x3c2e14);
        for (int j = 0; (float)j < n; ++j) {
            const float q = (float)j / n,
                        end = q < 0.8f ? 1.0f : sqrtf(fmaxf(0.0f, 1.0f - (q - 0.8f) * (q - 0.8f) * 25.0f));
            const float x = s.x[k] + (s.x[k] - (float)kSunX) * (float)j * (1.0f / 95.0f),
                        r = w * (1.0f + (float)j * (1.0f / 60.0f)) * end;
            const int x0 = nearest(x - r), x1 = nearest(x + r), y = kFoot + j;
            const float bright = (0.22f + 0.56f * sings[k]) * (1.0f - 0.55f * q) * low * (0.3f + 0.7f * strong);
            const int a = nearest(8.0f * bright) * 31;
            if (x1 <= x0 || !a) continue;
            cv.fill(x0 * kPx, y * kPx, (x1 - x0) * kPx, kPx, lit, a);
            const int c0 = nearest(x + 0.15f * w - 0.36f * w * end), c1 = nearest(x + 0.15f * w + 0.36f * w * end),
                      on = nearest(0.45f * sings[k] * 255.0f);
            if (on > 15 && c1 > c0) cv.fill(c0 * kPx, y * kPx, (c1 - c0) * kPx, kPx, 0xfff0c8, on);
        }
    }

    cloth.clear(kClothH);
    const int hem = curtain(cloth, s);
    static constexpr uint32_t kCloth[] = {0xecdec4, 0xd0beaa, 0xac9890, 0xfaeed2, 0x968280};
    const Backdrop& hangs = cloth.as(gCloth, kClothH, kCloth, (int)(sizeof(kCloth) / sizeof(kCloth[0])));
    cv.figure((kLeft - 3) * kPx, 0, kClothW, hem, hangs, 0, 1, 0, 0);

    glass.clear(kHigh);
    line.clear(kHigh);
    for (int k = 0; k < Sill::kBottles; ++k) {
        bottle(glass, line, k, s, moves.runMs);
        const float ring = sings[k];
        const uint32_t c = mix(shade(lane, 1.12f), kShape[k].glass, nearest(255.0f * (0.16f * s.wet + 0.62f * ring)));
        uint32_t inks[kInks];
        const int x = (nearest(s.x[k]) - kEach / 2) * kPx, y = (kFoot - kHigh) * kPx;
        inked(inks, kGlass, c, ring);
        cv.figure(x, y, kEach, kHigh, glass.as(gGlass[k], kHigh, inks, kInks), k * kEach, 1, 0, 0, 0,
                  168 + nearest(40.0f * ring));
        inked(inks, kLines, c, ring);
        cv.figure(x, y, kEach, kHigh, line.as(gLine[k], kHigh, inks, kInks), k * kEach, 1, 0, 0);
    }
    if (cast) {
        const Figure& f = kMilo[moves.running && moves.slow.ms < 500u];
        cv.figure(242 * kPx, (kFoot - 19) * kPx, f.w, f.h, *cast, f.x, f.y, 0, 0);
    }
}

}   // namespace gfx::scenes
