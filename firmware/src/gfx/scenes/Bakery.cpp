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
                                            {0x8c6c70, 0xc8a894, 0xf0dcb8, 0xfff6dc, 0xfff6dc, 0}};
constexpr uint32_t kShadow = 0x10122a, kRunner = 0xfff8dc;
constexpr float kTooLoud = 0.95f;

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
    else if (t.loud >= kTooLoud) row = kBurntY, bake = Burnt;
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
    for (int from = 0; from < n;) {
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

void fire(Canvas& cv, float level, float dtMs) {
    struct Tongue {
        float tall, wide;
        uint32_t c;
    };
    static constexpr Tongue kTongues[] = {
        {1.0f, 1.0f, 0x8a2c2c}, {0.72f, 0.82f, 0xd8562c}, {0.44f, 0.6f, 0xffb04c}, {0.2f, 0.36f, 0xfff0b0}};
    constexpr float kArch = 0.62f * (float)kOvenHalf;
    static float ph = 0.0f;
    if (level > 0.0f) ph = fmodf(ph + dtMs * 0.0105f, 2.0f * kPi);
    const float lv = unit(level), tall = (float)(kOvenFoot - kOvenTop) * (0.12f + 0.8f * lv);
    constexpr int kCols = 2 * kOvenHalf - 1;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    int k = 0;
    for (const Tongue& t : kTongues) {
        if (++k == 4 && lv < 0.55f) break;
        for (int i = 0; i < kCols; ++i) {
            const float dx = (float)(i - kOvenHalf + 1), part = dx / ((float)kOvenHalf * t.wide),
                        in = dx / (float)kOvenHalf;
            const float top = (float)kOvenTop + kArch * (1.0f - sqrtf(1.0f - in * in)),
                        at = (float)kOvenFoot - tall * t.tall * (1.0f - 0.55f * part * part) -
                1.3f * sinf((float)i * 0.8f + ph + (float)k * 3.0f) * unit(lv + 0.2f);
            lo[i] = (int16_t)(fabsf(part) < 1.0f ? (int)ceilf(fmaxf(at, top)) * kPx : kOvenFoot * kPx);
            hi[i] = (int16_t)(kOvenFoot * kPx);
            gColumns.pick[i] = 0;
        }
        cv.columns((kOvenX - kOvenHalf + 1) * kPx, lo, hi, gColumns.pick, kCols, t.c, 0, kPx);
    }
    static constexpr uint8_t kEmbers[][2] = {{18, 93}, {25, 94}, {31, 93}, {38, 94}, {44, 93}};
    if (lv < 0.2f)
        for (const auto& e : kEmbers) {
            art(cv, e[0], e[1], e[0] + 3, e[1] + 2, 0xd8562c);
            art(cv, e[0], e[1], e[0] + 1, e[1] + 1, 0xffb04c);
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

}   // namespace gfx::scenes::bakery
