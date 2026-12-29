#include "gfx/scenes/Bakery.h"

#include "gfx/WaveScratch.h"

namespace gfx::scenes::bakery {
namespace {

// Windows of the cast sheet
constexpr int kCell = 24, kCellTall = 12, kGoodsY = 1, kBurntY = 14, kDoughY = 27;
constexpr Figure kBody = {1, 40, 48, 54}, kHands = {1, 95, 48, 17}, kFern = {1, 113, 52, 52},
                 kHalfway = {161, 113, 57, 54};
constexpr int kEach = 49, kReaches = 9, kBodyX = 8, kBodyY = 40, kHandsY = 94, kFernX = 52, kFernY = 113,
              kFernTall = 34, kFernEach = 53;

// rind, shade, crust, light, a cut, an ember. As painted, fresh
constexpr int kTones = 6;
constexpr uint32_t kTone[kBakes][kTones] = {{0x5c2c2c, 0xa4582c, 0xe0964a, 0xffd890, 0xfff4d0, 0xd8402c},
                                            {0x543038, 0x94583c, 0xc88850, 0xecb87c, 0xfce4bc, 0},
                                            {0x4c323c, 0x806050, 0xac8468, 0xccaa8c, 0xe4ceb4, 0},
                                            {0x443a4a, 0x665660, 0x887470, 0xa89690, 0xccbcb0, 0},
                                            {0x8c4430, 0xe0964a, 0xffc870, 0xfff0c0, 0xfffcf0, 0},
                                            {0x0c0a14, 0x140e1c, 0x241a28, 0x40303c, 0x5c3c40, 0xd8402c},
                                            {0x0c0a14, 0x140e1c, 0x241a28, 0x40303c, 0x5c3c40, 0x4c2430},
                                            {0x8c6c70, 0xc8a894, 0xf0dcb8, 0xfff6dc, 0xfff6dc, 0}};
constexpr uint32_t kShadow = 0x10122a, kRunner = 0xfff8dc;

// as the room's (tools/art/bakery.py)
constexpr uint32_t kGone = 0x6c7c84, kInk = 0x10122a, kWood = 0x5e2c30, kPlank = 0x8a5c48, kGleam = 0xffc078,
                   kSteel = 0x8a849c, kShine = 0xe4d4c4, kSlate = 0x4c5c68, kBrass = 0xe4a83c, kRim = 0x3a2c40;

constexpr int kGlassX0 = 67, kGlassX1 = 112, kGlassTop = 50, kGlassFoot = 90;

// The sheet in each of its bakes: the same pixels, the bread's tones other ones.
const Backdrop& baked(const Backdrop& cast, int bake) {
    static Backdrop dressed[kBakes];
    static uint32_t of = 0;
    if (of != cast.hash) {
        of = cast.hash;
        for (int b = 0; b < kBakes; ++b) {
            dressed[b] = cast;
            dressed[b].hash = cast.hash + 0x9e3779b9u * (uint32_t)(b + 1);
            for (uint16_t& c : dressed[b].pal)
                for (int t = 0; t < kTones; ++t)
                    if (c == rgb565(kTone[Fresh][t])) {
                        c = rgb565(kTone[b][t]);
                        break;
                    }
        }
    }
    return dressed[bake];
}

void one(Canvas& cv, const Backdrop& cast, const Bench::Thing& t, float stepMs, bool lit) {
    constexpr float kRisesMs = 150.0f;
    constexpr uint8_t kHalf[Bench::kBands][3] = {{9, 10, 12}, {6, 7, 8}, {4, 5, 6}};
    const float ms = t.ago * stepMs;
    const int x = nearest(placeX(t.at)), y = kRow[t.band];
    int size = t.size, row = kGoodsY, bake = lit ? Lit : cooled(t.ago);
    if (ms < kRisesMs) size = (int)(ms * (3.0f / kRisesMs)), row = kDoughY, bake = Dough;
    else if (t.loud >= kTooLoud) row = kBurntY, bake = cooled(t.ago) < Cold ? Burnt : Charred;
    const int half = kHalf[t.band][size];
    art(cv, x - half, y + 1, x + half, y + 2, kShadow);
    cv.figure((x - kCell / 2) * kPx, (y - kCellTall + 1) * kPx, kCell, kCellTall, baked(cast, bake),
              1 + kCell * (3 * t.band + size), row, 0, 0);
}

// A held sound: as high as it was loud, all along.
void longLoaf(Canvas& cv, const Bench& bench, const Bench::Thing& t, float lampX, bool lit) {
    constexpr int kHalfWide = kApart / 2, kEvery = 9;
    const int n = nearest(t.lasts * (float)kApart), first = nearest(t.at * (float)kApart), y = kRow[t.band];
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    static constexpr float kUpTo[] = {1.0f, 0.86f, 0.72f, 0.24f};   // of its height: light, crust, shade, rind
    for (int from = nearest(t.eaten * (float)kApart); from < n;) {
        const int place = (first + from) % (16 * kApart), x = kLeft + place;
        const auto bakeAt = [&](int i) -> int {
            if (lit && fabsf((float)(kLeft + (first + i) % (16 * kApart)) + 0.5f - lampX) < 12.0f) return Lit;
            return cooled(t.ago - (float)i / (float)kApart);
        };
        const int bake = bakeAt(from);
        int to = from;
        while (to < n && place + to - from < 16 * kApart && bakeAt(to) == bake) ++to;
        const auto tall = [&](int i) {
            const int at = first + i, half = at / kHalfWide;
            const float in = (float)(at % kHalfWide) / (float)kHalfWide,
                        loud = between(bench.loudness(half % Bench::kHalves),
                                       bench.loudness((half + (i + kHalfWide < n)) % Bench::kHalves), in),
                        end = (float)(i < n - 1 - i ? i : n - 1 - i);
            const float h = 4.0f + 7.0f * unit(loud / fmaxf(t.loud, 0.05f));
            return nearest(end < 4.0f ? h * sqrtf((end + 1.0f) / 5.0f) : h);
        };
        const int cols = to - from;
        art(cv, x, y + 1, x + cols, y + 2, kShadow);
        for (int k = 0; k < 4; ++k) {
            for (int i = 0; i < cols; ++i) {
                const int h = tall(from + i);
                lo[i] = (int16_t)((y + 1 - (k == 1 ? h - 1 : nearest((float)h * kUpTo[k]))) * kPx);
                hi[i] = (int16_t)((y + 1) * kPx);
                gColumns.pick[i] = 0;
            }
            if (k == 2)   // the shade is its right end, and low down all along
                for (int i = 0; i < cols; ++i)
                    lo[i] =
                        (int16_t)((y + 1 - (n - from - i < 4 ? tall(from + i) - 2 : tall(from + i) * 3 / 10)) * kPx);
            if (k == 3)
                for (int i = 0; i < cols; ++i) lo[i] = (int16_t)(y * kPx);
            cv.columns(x * kPx, lo, hi, gColumns.pick, cols, kTone[bake][3 - k], 0, kPx);
        }
        for (int i = 0; i < cols; ++i) {   // its cuts
            const int in = (from + i) % kEvery, h = tall(from + i), up = in - 3, k = from + i;
            const bool cut = up >= 0 && up < h - 4 && k > 4 && n - k > 4;
            lo[i] = (int16_t)((y - 2 - (cut ? up : 0)) * kPx);
            hi[i] = (int16_t)(cut ? lo[i] + 2 * kPx : lo[i]);
        }
        cv.columns(x * kPx, lo, hi, gColumns.pick, cols, kTone[bake][4], 0, kPx);
        from = to;
    }
}

}   // namespace

namespace {
constexpr float kGlowLow = 0.08f, kGlowMore = 0.92f;   // of the glass, with nothing in it and at full scale
int glowTop(float level) {
    return kGlassFoot - nearest((float)(kGlassFoot - kGlassTop) * (kGlowLow + kGlowMore * unit(level)));
}

// A loaf from its foot up: crust, its light from the left, its shade at the right and low down.
void loaf(Canvas& cv, int cx, int foot, float half, float tall, const uint32_t tone[3]) {
    constexpr int kMost = 16;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int layer = 0; layer < 3; ++layer) {
        for (int i = 0; i < 2 * kMost; ++i) {
            const float in = ((float)(i - kMost) + 0.5f) / half;
            const float h = fabsf(in) < 1.0f ? tall * (0.45f + 0.55f * sqrtf(1.0f - in * in)) : 0.0f;
            const int top = foot - nearest(h), thick = in < -0.5f ? nearest(h * 0.6f) : in < 0.55f ? 2 : 0;
            int y0 = top, y1 = foot;
            if (layer == 1) y1 = top + (h > 3.0f ? thick : 0);
            if (layer == 2) y0 = in > 0.6f ? top + 1 : foot - nearest(h * 0.18f);
            lo[i] = (int16_t)(y0 * kPx);
            hi[i] = (int16_t)((h > 0.0f && y1 > y0 ? y1 : y0) * kPx);
            gColumns.pick[i] = 0;
        }
        cv.columns((cx - kMost) * kPx, lo, hi, gColumns.pick, 2 * kMost, tone[layer], 0, kPx);
    }
}

constexpr int kTin[] = {78, 101}, kTinFoot = 81, kTinHalf = 8;

void tin(Canvas& cv, int cx, float rise, bool lit) {
    const int done = rise > 0.45f ? 255 : rise > 0.2f ? 170 : 70;   // it takes colour as it rises
    const uint32_t tone[] = {mix(0xe0964a, 0xf4d8a8, done), lit ? 0xffe8a8u : 0xf0b868u, mix(0xa4582c, 0xf4d8a8, done)};
    loaf(cv, cx, kTinFoot, (float)kTinHalf, 4.0f + 25.0f * rise, tone);
    art(cv, cx - kTinHalf, kTinFoot, cx + kTinHalf, kTinFoot + 7, 0x4c3c50);
    art(cv, cx - kTinHalf - 1, kTinFoot, cx + kTinHalf + 1, kTinFoot + 1, 0x9c8ca0);
}
}   // namespace

float toLevel(float db) {
    static constexpr float kAt[][2] = {{kLeastDb, 0.0f}, {-24.0f, 0.35f}, {-12.0f, 0.6f}, {-6.0f, 0.8f}, {0.0f, 1.0f}};
    for (int i = 1; i < 5; ++i)
        if (db < kAt[i][0])
            return kAt[i - 1][1] +
                (kAt[i][1] - kAt[i - 1][1]) * unit((db - kAt[i - 1][0]) / (kAt[i][0] - kAt[i - 1][0]));
    return 1.0f;
}

namespace {
struct {
    float loudest = 0.0f, heldMs = 0.0f, rise = 0.0f;
    float out = 0.0f, loudMs = 1e6f;   // the burst, and since it was too loud
    int top = kGlassFoot;   // of the light
} gOven;
constexpr float kBurnsMs = 1500.0f;
}   // namespace

Baking oven(Canvas& cv, const Oven& in, float dtMs) {
    constexpr float kSinksMs = 2400.0f, kBurstsMs = 110.0f, kGoesMs = 330.0f;
    auto& s = gOven;
    const float now = toLevel(in.db);
    if (now >= s.loudest) s.loudest = now, s.heldMs = 0.0f;
    else if ((s.heldMs += dtMs) > fminf(fmaxf(in.barMs * 1.07f, 1500.0f), 4000.0f))
        s.loudest = fmaxf(now, s.loudest - dtMs / kSinksMs);
    s.rise = fminf(s.loudest, s.rise + dtMs / (s.loudest - s.rise > 0.24f ? 150.0f : 550.0f));
    s.loudMs = in.db > kTooLoudDb ? 0.0f : fminf(s.loudMs + dtMs, 1e6f);
    const bool burns = s.loudMs < kBurnsMs;
    s.out = burns ? fminf(1.0f, s.out + dtMs / kBurstsMs) : fmaxf(0.0f, s.out - dtMs / kGoesMs);

    if (s.out > 0.0f) s.loudest = s.rise = 0.0f;   // fresh dough after it

    const uint32_t deep = in.c ? mix(in.c, kInk, 60) : 0x6a3a28, glow = in.c ? mix(in.c, kInk, 170) : 0xc8602c,
                   hot = in.c ? mix(in.c, 0xfff4e0, 215) : 0xf09040;
    if (const int top = glowTop(now); now <= 0.0f || top - s.top > 1 || s.top - top > 1) s.top = top;
    const int mid = kGlassFoot - (kGlassFoot - s.top) * 2 / 5;
    art(cv, kGlassX0, kGlassTop, kGlassX1, s.top, deep);
    art(cv, kGlassX0, s.top, kGlassX1, mid, glow);
    art(cv, kGlassX0, mid, kGlassX1, kGlassFoot, hot);
    art(cv, kGlassX0, kGlassFoot - 2, kGlassX1, kGlassFoot, 0x5c2c2c);
    if (in.side <= 0) tin(cv, kTin[0], s.rise, now > 0.6f);
    if (in.side >= 0) tin(cv, kTin[1], s.rise, now > 0.6f);
    return {burns ? 0.0f : s.rise, burns};
}

void burst(Canvas& cv) {   // the same two loaves, burnt, from the size of their tins to over the oven's front
    static constexpr uint32_t kBlack[] = {0x33222e, 0x5c3c46, 0x241826};
    const float out = gOven.out;
    if (out <= 0.0f) return;
    const int foot = kTinFoot + nearest(11.0f * out);
    const float half = (float)kTinHalf + 6.0f * out, tall = 4.0f + 44.0f * out;
    for (int k = 0; k < 2; ++k) {
        const int cx = kTin[k] + nearest((k ? 2.0f : -2.0f) * out);
        loaf(cv, cx, foot, half, tall, kBlack);
        art(cv, cx - nearest(half), foot, cx + nearest(half), foot + 2, 0xe0502c);
        for (int cut = 0; cut < 3; ++cut)
            for (int i = 0; i < nearest(9.0f * out); ++i) {
                const int x = cx - 5 + i, y = foot - nearest((10.0f + 11.0f * (float)cut) * out) - i / 2;
                art(cv, x, y, x + 1, y + 1, 0xe0502c);
            }
    }
}

static void figure(Canvas& cv, const Backdrop& cast, const Figure& f, Pose pose, int y) {
    cv.figure(kBodyX * kPx, y * kPx, f.w + (pose == Turns ? kReaches : 0), f.h, cast,
              f.x + pose * kEach + (pose > Turns ? kReaches : 0), f.y, 0, 0);
}
static int gArm = 0;   // pictures on its way to the dial
void baker(Canvas& cv, const Backdrop& cast, Pose pose) {
    constexpr int kThere = 3;
    if (pose == Turns) gArm = gArm < kThere ? gArm + 1 : kThere;
    else if (gArm > 0) --gArm;
    if (gArm > 0 && gArm < kThere)
        cv.figure(kBodyX * kPx, kBodyY * kPx, kHalfway.w, kHalfway.h, cast, kHalfway.x, kHalfway.y, 0, 0);
    else figure(cv, cast, kBody, pose, kBodyY);
}
void hands(Canvas& cv, const Backdrop& cast, Pose pose) { figure(cv, cast, kHands, gArm ? Turns : pose, kHandsY); }

void fern(Canvas& cv, const Backdrop& cast, float rise) {
    static int up = 0;   // each step has a margin, so she doesn't dither
    const float at = rise * 3.0f;
    if (at > (float)up + 1.1f || at < (float)up - 0.1f) up = at >= 2.0f ? 2 : (int)at;
    cv.figure(kFernX * kPx, kFernY * kPx, kFern.w, kFernTall, cast, kFern.x + up * kFernEach, kFern.y, 0, 0);
}

void bread(Canvas& cv, const Backdrop& cast, const Bench& bench, float stepMs, int lit, float lampX) {
    for (int band = 0; band < Bench::kBands; ++band)
        for (int round = 0, last = -1; round < bench.count(); ++round) {   // from the left
            int next = -1;
            const auto before = [&](int a, int b) {
                return bench[a].at < bench[b].at || (bench[a].at == bench[b].at && a < b);
            };
            for (int i = 0; i < bench.count(); ++i)
                if (bench[i].band == band && (last < 0 || before(last, i)) && (next < 0 || before(i, next))) next = i;
            if (next < 0) break;
            last = next;
            if (bench[next].lasts >= kLong) longLoaf(cv, bench, bench[next], lampX, lit == next);
            else one(cv, cast, bench[next], stepMs, lit == next);
        }
}

void runner(Canvas& cv, float step) {
    constexpr int kWide = 12, kY = 136;
    cv.fill(nearest(((float)kLeft + (float)kApart * step) * (float)kPx) - kWide * kPx / 2, kY * kPx, kWide * kPx,
            2 * kPx, kRunner);
}

namespace {
void disc(Canvas& cv, int x, int y, float r, uint32_t c) {
    for (int dy = -(int)r; dy <= (int)r; ++dy) {
        const int half = (int)sqrtf(r * r - (float)(dy * dy));
        art(cv, x - half, y + dy, x + half + 1, y + dy + 1, c);
    }
}
}   // namespace

void shelf(Canvas& cv, const Shelf& on, int from, int n, uint32_t lane, int sounding) {
    constexpr int kY = 84, kWide = (kRight - kLeft) / Shelf::kPlaces, kDrop = 4;
    constexpr float kStep = (float)(kWide - 3) / (float)Shelf::kSteps;
    static constexpr uint8_t kSize[Bench::kBands][2] = {{6, 6}, {4, 4}, {3, 2}};
    art(cv, kLeft - 4, kY, kRight + 3, kY + 3, kPlank);
    art(cv, kLeft - 4, kY, kRight + 3, kY + 1, kGleam);
    art(cv, kLeft + 14, kY + 3, kLeft + 17, kY + 8, kWood);
    art(cv, kRight - 18, kY + 3, kRight - 15, kY + 8, kWood);
    for (int i = 0; i < Shelf::kPlaces; ++i) {
        const int x = kLeft + kWide * i, right = x + kWide - 1;
        const bool counts = i >= from && i < from + n;
        const int y = kY + (counts ? kDrop : 0);
        if (counts) {   // its tray hangs lower
            art(cv, x, y, right, y + 3, lane);
            art(cv, x, y, right, y + 1, mix(lane, 0xffffff, 190));
        }
        if (i == sounding) art(cv, x + kWide / 2 - 5, kY + 9, x + kWide / 2 + 4, kY + 11, kRunner);
        if (i >= on.count()) continue;
        for (int band = 0; band < Bench::kBands; ++band)
            for (int k = 0; k < on[i].n; ++k) {
                const Shelf::Thing& t = on[i].thing[k];
                if (t.band != band) continue;
                const float at = (float)t.at * 0.125f;
                const int wide = t.lasts ? nearest((float)t.lasts * kStep) + 2 : kSize[band][0],
                          most = right - 1 - wide, left = x + 1 + nearest(at * kStep),
                          px = left < most ? left
                    : most > x             ? most
                                           : x + 1,
                          high = kSize[band][1] + (t.size && band < 2);
                art(cv, px, y - high + 1, px + wide, y, !counts ? kGone : band ? 0xe0964a : 0xc87c40);
                art(cv, px + 1, y - high, px + wide - 1, y - high + 1, counts ? 0xffd890 : kGone);
            }
    }
}

void threshold(Canvas& cv, float level) {
    const int y = glowTop(level);
    art(cv, kGlassX0 - 1, y, kGlassX1 + 1, y + 1, 0xfff4d0);
    art(cv, kGlassX0 - 1, y + 1, kGlassX1 + 1, y + 2, kRim);
    art(cv, kGlassX0 - 4, y - 1, kGlassX0 - 1, y + 3, kShine);
    art(cv, kGlassX1 + 1, y - 1, kGlassX1 + 4, y + 3, kShine);
}

void gasTap(Canvas& cv, float open) {
    constexpr int kX = 60, kY = 62;
    disc(cv, kX, kY, 6.2f, kRim);
    disc(cv, kX, kY, 5.2f, kBrass);
    const float t = 4.6f * unit(open) - 2.3f, dx = sinf(t), dy = -cosf(t);
    for (int i = 0; i < 11; ++i) {
        const int x = kX + nearest((float)i * 0.5f * dx), y = kY + nearest((float)i * 0.5f * dy);
        art(cv, x, y, x + 1, y + 2, kRim);
    }
}

void hatch(Canvas& cv, bool open) {
    constexpr int kX = 125, kY = 40;
    art(cv, kX - 2, kY - 2, kX + 14, kY + 25, kSlate);
    if (open) {
        art(cv, kX, kY, kX + 12, kY + 24, 0xffb868);
        art(cv, kX, kY, kX + 12, kY + 4, 0xe08848);
        art(cv, kX + 13, kY - 1, kX + 17, kY + 26, kPlank);
        art(cv, kX + 13, kY - 1, kX + 14, kY + 26, kGleam);
        return;
    }
    art(cv, kX, kY, kX + 12, kY + 24, kPlank);
    art(cv, kX + 2, kY + 2, kX + 10, kY + 10, kWood);
    art(cv, kX + 2, kY + 13, kX + 10, kY + 22, kWood);
    art(cv, kX + 9, kY + 11, kX + 11, kY + 13, kGleam);
}

void timer(Canvas& cv, int quarters) {
    constexpr int kX = 107, kY = 43, kFace = 3;
    disc(cv, kX, kY, 5.2f, kRim);
    disc(cv, kX, kY, 4.2f, kShine);
    for (int q = 0; q < quarters; ++q)   // from the top round to the right
        for (int i = 0; i <= kFace; ++i) {
            const int far = (int)sqrtf(12.0f - (float)(i * i)), y = q == 0 || q == 3 ? kY - i : kY + i;
            if (q < 2) art(cv, kX, y, kX + far + 1, y + 1, 0xc84040);
            else art(cv, kX - far, y, kX + 1, y + 1, 0xc84040);
        }
    art(cv, kX, kY - 3, kX + 1, kY + 1, kRim);
}

void cloth(Canvas& cv, uint32_t lane, const uint32_t lanes[Bench::kBands], float three) {
    constexpr int kX0 = kLeft - 5, kX1 = kRight + 5, kHem = 3;
    static constexpr int kEnd[] = {kRow[0] - 11, kRow[0] + 1, kRow[1] + 1, kRow[2] + 2};
    const auto lay = [&](int band, uint32_t c, float part) {
        const int to = kX0 + nearest((float)(kX1 - kX0) * part);
        if (to <= kX0) return;
        art(cv, kX0, kEnd[band], to, kEnd[band + 1], mix(c, 0x141830, 92));
        art(cv, kX0, kEnd[band], kX0 + kHem < to ? kX0 + kHem : to, kEnd[band + 1], c);
        if (three > 0.0f) art(cv, kX0, kEnd[band], to, kEnd[band] + 1, mix(c, 0x141830, 184));
    };
    for (int b = 0; b < Bench::kBands; ++b) {
        if (three < 1.0f) lay(b, lane, 1.0f);
        if (three > 0.0f) lay(b, lanes[b], soft(three * 1.6f - 0.3f * (float)b));
    }
}

}   // namespace gfx::scenes::bakery
