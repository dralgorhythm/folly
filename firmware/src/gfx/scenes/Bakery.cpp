#include "gfx/scenes/Bakery.h"

#include "gfx/WaveScratch.h"

namespace gfx::scenes::bakery {
namespace {

// Windows of the cast sheet
constexpr int kCell = 24, kCellTall = 12, kGoodsY = 1, kBurntY = 14, kDoughY = 27;
constexpr Figure kBody = {1, 40, 52, 45}, kHands = {1, 86, 52, 40};
constexpr int kEach = 53, kTurnsWide = 62, kBodyX = 56, kBodyY = 49, kHandsY = 80, kTurnsX = 46;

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
constexpr float kTooLoud = 0.95f;

// as the room's (tools/art/bakery.py)
constexpr uint32_t kInk = 0x10122a, kCoal = 0x3a1c28, kWood = 0x5e2c30, kPlank = 0x8a4234, kEdge = 0xc8743c,
                   kGleam = 0xffc078, kSteel = 0x7c7890, kWarmed = 0x30375c, kGone = 0x4a5078, kBrass = 0xe4a83c,
                   kBrassLow = 0xb87830, kRim = 0x5c2c2c;

constexpr int kOvenX = 30, kOvenTop = 50, kOvenHalf = 21, kOvenFoot = 96;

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

static constexpr float kFireLow = 0.12f, kFireMore = 0.8f;   // of the mouth, with nothing in it and at full scale

void fire(Canvas& cv, const Fire& f, float dtMs) {
    struct Tongue {
        float tall, wide, tint, light;
        uint32_t c;
    };
    static constexpr Tongue kTongues[] = {{1.0f, 1.0f, 0.45f, 0.0f, 0x8a2c2c},
                                          {0.72f, 0.82f, 0.9f, 0.0f, 0xd8562c},
                                          {0.44f, 0.6f, 1.0f, 0.4f, 0xffb04c},
                                          {0.2f, 0.36f, 1.0f, 0.8f, 0xfff0b0}};
    const auto toneOf = [&](const Tongue& t) {
        return !f.c ? t.c
                    : mix(mix(f.c, 0x1a1020, nearest(t.tint * 255.0f)), 0xfff4e0, nearest(255.0f - t.light * 255.0f));
    };
    constexpr float kArch = 0.62f * (float)kOvenHalf;
    static float ph = 0.0f;
    if (f.level > 0.0f) ph = fmodf(ph + dtMs * 0.0105f, 2.0f * kPi);
    const float lv = unit(f.level), mouth = (float)(kOvenFoot - kOvenTop), out = unit(f.out),
                tall = mouth * (kFireLow + kFireMore * lv) * (1.0f + 0.75f * out);
    constexpr int kCols = 2 * kOvenHalf - 1;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    int k = 0;
    for (const Tongue& t : kTongues) {
        if (++k == 4 && lv < 0.55f) break;
        for (int i = 0; i < kCols; ++i) {
            const float dx = (float)(i - kOvenHalf + 1), part = dx / ((float)kOvenHalf * t.wide),
                        in = dx / (float)kOvenHalf;
            const float top = out > 0.0f ? 0.0f : (float)kOvenTop + kArch * (1.0f - sqrtf(1.0f - in * in)),
                        at = (float)kOvenFoot - tall * t.tall * (1.0f - (0.55f + 0.4f * out) * part * part) -
                (1.3f + 2.2f * out) * sinf((float)i * 0.8f + ph + (float)k * 3.0f) * unit(lv + 0.2f);
            const bool burns = fabsf(part) < 1.0f && dx * (float)f.side >= 0.0f;
            lo[i] = (int16_t)(burns ? (int)ceilf(fmaxf(at, top)) * kPx : kOvenFoot * kPx);
            hi[i] = (int16_t)(kOvenFoot * kPx);
            gColumns.pick[i] = 0;
        }
        cv.columns((kOvenX - kOvenHalf + 1) * kPx, lo, hi, gColumns.pick, kCols, k < 3 ? toneOf(t) : t.c, 0, kPx);
    }
    // the sill lies in its light
    const uint32_t lit = mix(f.c ? f.c : kTongues[2].c, kPlank, nearest(ceilf(lv * 4.0f) * 48.0f));
    art(cv, kOvenX - kOvenHalf - 7, kOvenFoot, kOvenX + kOvenHalf + 7, kOvenFoot + 3, lit);
    art(cv, kOvenX - kOvenHalf - 7, kOvenFoot, kOvenX + kOvenHalf + 7, kOvenFoot + 1, mix(lit, 0xfff4e0, 170));
    static constexpr uint8_t kEmbers[][2] = {{18, 93}, {25, 94}, {31, 93}, {38, 94}, {44, 93}};
    if (lv < 0.2f)
        for (const auto& e : kEmbers) {
            if ((e[0] - kOvenX) * f.side < 0) continue;
            art(cv, e[0], e[1], e[0] + 3, e[1] + 2, toneOf(kTongues[1]));
            art(cv, e[0], e[1], e[0] + 1, e[1] + 1, toneOf(kTongues[2]));
        }
}

static void figure(Canvas& cv, const Backdrop& cast, const Figure& f, Pose pose, int y) {
    const bool turns = pose == Turns;
    cv.figure((turns ? kTurnsX : kBodyX) * kPx, y * kPx, turns ? kTurnsWide : f.w, f.h, cast, f.x + pose * kEach, f.y,
              0, 0);
}
void baker(Canvas& cv, const Backdrop& cast, Pose pose) { figure(cv, cast, kBody, pose, kBodyY); }
void hands(Canvas& cv, const Backdrop& cast, Pose pose) { figure(cv, cast, kHands, pose, kHandsY); }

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
    art(cv, kLeft - 4, kY, kRight + 3, kY + 1, kEdge);
    art(cv, kLeft + 14, kY + 3, kLeft + 17, kY + 8, kWood);
    art(cv, kRight - 18, kY + 3, kRight - 15, kY + 8, kWood);
    for (int i = 0; i < Shelf::kPlaces; ++i) {
        const int x = kLeft + kWide * i, right = x + kWide - 1;
        const bool counts = i >= from && i < from + n;
        const int y = kY + (counts ? kDrop : 0);
        if (counts) {   // its tray hangs lower, by the light of the oven
            art(cv, x, kY - 12, right, y, kWarmed);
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
    const int y = kOvenFoot - nearest((float)(kOvenFoot - kOvenTop) * (kFireLow + kFireMore * unit(level)));
    constexpr int kX0 = kOvenX - kOvenHalf, kX1 = kOvenX + kOvenHalf;
    art(cv, kX0 - 3, y, kX1 + 3, y + 1, 0xa8a4c0);
    art(cv, kX0 - 3, y + 1, kX1 + 3, y + 2, kInk);
    art(cv, kX0 - 5, y - 2, kX0 - 2, y + 4, kSteel);
    art(cv, kX1 + 2, y - 2, kX1 + 5, y + 4, kSteel);
}

void gasTap(Canvas& cv, float open) {
    constexpr int kX = 52, kY = 80;
    art(cv, kX - 7, kY, kX, kY + 2, kSteel);
    art(cv, kX, kY, kX + 2, kY + 21, kSteel);
    disc(cv, kX, kY, 5.6f, kRim);
    disc(cv, kX, kY, 4.8f, kBrass);
    disc(cv, kX, kY, 2.8f, kCoal);
    const float t = 4.6f * unit(open) - 2.3f, dx = sinf(t), dy = -cosf(t);
    for (int i = 0; i < 11; ++i) {
        const int x = kX + nearest((float)i * 0.5f * dx), y = kY + nearest((float)i * 0.5f * dy);
        art(cv, x, y, x + 1, y + 2, 0xfff0c0);
    }
}

void hatch(Canvas& cv, bool open) {
    constexpr int kX = 122, kY = 40;
    art(cv, kX - 2, kY - 2, kX + 14, kY + 25, kPlank);
    if (open) {
        art(cv, kX, kY, kX + 12, kY + 24, 0xffb868);
        art(cv, kX, kY, kX + 12, kY + 4, 0xe08848);
        art(cv, kX + 13, kY - 1, kX + 17, kY + 26, kEdge);
        art(cv, kX + 13, kY - 1, kX + 14, kY + 26, kGleam);
        return;
    }
    art(cv, kX, kY, kX + 12, kY + 24, kWood);
    art(cv, kX + 2, kY + 2, kX + 10, kY + 10, kCoal);
    art(cv, kX + 2, kY + 13, kX + 10, kY + 22, kCoal);
    art(cv, kX + 9, kY + 11, kX + 11, kY + 13, kGleam);
}

void timer(Canvas& cv, int quarters) {
    constexpr int kX = 299, kY = 55, kFace = 5;
    disc(cv, kX, kY, 9.6f, kRim);
    disc(cv, kX, kY, 8.8f, kBrassLow);
    disc(cv, kX, kY, 7.6f, kBrass);
    disc(cv, kX, kY, 6.2f, 0xf0e0c0);
    art(cv, kX - 2, kY - 13, kX + 3, kY - 9, kBrassLow);
    for (int q = 0; q < quarters; ++q)   // from the top round to the right
        for (int i = 0; i <= kFace; ++i) {
            const int far = (int)sqrtf(29.0f - (float)(i * i)), y = q == 0 || q == 3 ? kY - i : kY + i;
            if (q < 2) art(cv, kX, y, kX + far + 1, y + 1, kBrassLow);
            else art(cv, kX - far, y, kX + 1, y + 1, kBrassLow);
        }
    art(cv, kX, kY - 5, kX + 1, kY + 1, 0x241430);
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
