#include "gfx/scenes/Reeds.h"

#include "gfx/WaveScratch.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

constexpr int kFoot = kReedFoot * kPx, kFine = 16;
constexpr uint32_t kGlow = 0xfff4dc, kInk = 0x2a1c24, kFrost = 0xf4f8fc;

uint32_t scatter(int i) {
    uint32_t r = (uint32_t)(i + 1) * 2654435761u;
    r ^= r >> 15;
    return r * 2246822519u >> 8;
}

// The bed is three rows of blades, far to near: how tall a column's blade is, of 256.
int bladeAt(int col, int row) {
    static constexpr int kRow[] = {256, 224, 172};
    return kRow[row] * (186 + (int)(scatter(col * 3 + row * 997) % 9u) * 7 + (int)(scatter(col / 5 + row * 71) % 15u)) /
        256;
}

struct Bar {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    int first;
    explicit Bar(int from) : first(from) { clear(); }
    void clear() {
        for (int i = 0; i < kReedCols; ++i) {
            lo[i] = hi[i] = kFoot;
            pick[i] = 0;
        }
    }
    // rows `from`..`to` over the foot, in art px
    void set(int col, int from, int to, int down, bool other = false) {
        if (col < first || col >= kReedCols || to <= from) return;
        lo[col] = (int16_t)(kFoot + (down - to) * kPx);
        hi[col] = (int16_t)(kFoot + (down - from) * kPx);
        pick[col] = other;
    }
    void draw(Canvas& cv, uint32_t a, uint32_t b) {
        cv.columns(first * kPx, lo + first, hi + first, pick + first, kReedCols - first, a, b, kPx);
        clear();
    }
};

void headOf(Canvas& cv, Head kind, int x, int y, int tall, uint32_t body, uint32_t lit, uint32_t dark, uint32_t stem) {
    const auto dot = [&](int dx, int dy, int w, int h, uint32_t c) {
        cv.fill(x + dx * kPx, y + dy * kPx, w * kPx, h * kPx, c);
    };
    switch (kind) {
        case Head::Umbel:
            dot(-3, 1, 7, 2, body);
            dot(-3, 1, 4, 1, lit);
            dot(-2, 0, 5, 1, kFrost);
            dot(-2, 3, 5, 1, dark);
            return;
        case Head::Tulip:
            dot(-1, 0, 1, 1, lit);
            dot(1, 0, 1, 1, body);
            dot(-1, 1, 4, 4, body);
            dot(-1, 1, 1, 3, lit);
            dot(2, 1, 1, 4, dark);
            return;
        case Head::Oat:
            for (int k = 0; k < 4; ++k) {
                dot(k & 1 ? 0 : -1, 2 * k, 2, 2, body);
                dot(k & 1 ? 1 : -1, 2 * k, 1, 1, k & 1 ? dark : lit);
            }
            return;
        case Head::Horsetail:
            for (int k = 8; k < tall - 1; k += 4) dot(-1, k, 3, 1, stem);
            dot(0, -1, 1, 1, lit);
            dot(-1, 0, 3, 5, body);
            dot(-1, 0, 1, 4, lit);
            dot(1, 1, 1, 4, dark);
            return;
        case Head::Cattail:
            dot(0, -2, 1, 2, stem);
            dot(-1, 0, 3, tall > 12 ? 8 : 5, body);
            dot(-1, 0, 1, tall > 12 ? 7 : 4, lit);
            dot(1, 1, 1, tall > 12 ? 7 : 4, dark);
    }
}

}   // namespace

int16_t* reedGrass() { return gColumns.a + kReedCols; }
int16_t* reedHeard() { return gColumns.a + 2 * kReedCols; }

void reeds(Canvas& cv, const Crop& c, const Stand& s, const Moves& m, uint32_t lane) {
    const int16_t *const grass = reedGrass(), *const heard = reedHeard();
    const bool open = s.letGo >= kReedCols;
    const int from = s.first - 4, end = open ? kReedCols : s.letGo + 3;
    const float jolt = 1.6f * shaken(m, 420.0f, 0.021f);
    // How far the plants bow at a column, in 1/16 art px: a breath, the gust round the note, and away once let go.
    int16_t* const bows = gColumns.b + kReedCols;
    for (int i = 0; i < kReedCols; ++i) {
        const float d = ((float)i - s.at) / 13.0f, past = i > s.letGo ? unit((float)(i - s.letGo) / 24.0f) : 0.0f;
        bows[i] = (int16_t)nearest(
            16.0f *
            (0.8f * swaying(m.runMs, 2600, (float)i * 0.12f) + 2.6f * s.loud * expf(-d * d) + jolt + 4.0f * past));
    }
    const auto bow = [&](int i) { return (float)bows[i] * 0.0625f; };
    const auto near = [&](int i) { return fabsf((float)i - s.at) < 5.0f + 13.0f * s.loud && s.loud > 0.04f; };
    const auto shaped = [&](int i) { return i >= s.from && i < s.to; };

    {
        int16_t *const lo = gColumns.a, *const hi = gColumns.b;
        const int n = end - from;
        const bool box = c.head == Head::Tulip;   // a planter on a roof's edge
        for (int i = 0; i < n; ++i) {
            const int d = open || i < n - 1 - i ? i : n - 1 - i, up = d > 6 ? 2 : d > 2 ? 1 : 0;
            lo[i] = (int16_t)(kFoot - (box ? 0 : up - (int)(scatter((from + i) / 6) & 1u)) * kPx);
            hi[i] = (int16_t)(kFoot + (box ? 5 : 3) * kPx);
            gColumns.pick[i] = 0;   // one colour, but it is in the command's signature
        }
        cv.columns(from * kPx, lo, hi, gColumns.pick, n, c.ground, c.ground, kPx);
        for (int i = 0; i < n; ++i) {
            hi[i] = (int16_t)(lo[i] + kPx);
            gColumns.pick[i] = shaped(from + i);
        }
        cv.columns(from * kPx, lo, hi, gColumns.pick, n, c.edge, c.sun, kPx);
    }
    const auto down = [&](int i) { return i > s.letGo ? 1 : 0; };
    const auto gilt = [&](int i) {   // what the light touches first
        const int far = i < c.sunX ? c.sunX - i : i - c.sunX;
        return shaped(i) || (far < c.reach && (int)(scatter(i / 3 + 90) % 100u) * c.reach > far * 120);
    };
    Bar bar(s.first);
    const uint32_t tones[] = {c.back, mix(c.back, c.body, 120), c.body};
    for (int row = 0; row < 3; ++row) {
        const auto tall = [&](int i) { return grass[i] * bladeAt(i, row) / (256 * kFine); };
        const auto to = [&](int i) { return i + nearest((0.4f + 0.2f * (float)row) * bow(i)); };
        for (int i = s.first; i < kReedCols; ++i) bar.set(to(i), 0, tall(i), row ? down(i) : -1);
        bar.draw(cv, tones[row], tones[row]);
        for (int i = s.first; i < kReedCols; ++i)
            if (row && scatter(i * 5 + row) % 3u == 0)
                bar.set(to(i), 0, tall(i) * (28 + (int)(scatter(i) & 15)) / 100, down(i), row == 2);
        bar.draw(cv, tones[0], c.foot);
        for (int i = s.first; i < kReedCols; ++i)
            if (const int h = tall(i); scatter(i * 7 + row) % 5u < 2 && h > 3)
                bar.set(to(i), h * (row == 2 ? 58 : 72) / 100, h, row ? down(i) : -1, gilt(i));
        bar.draw(cv, c.light, c.sun);
    }

    // The sound: plants of the lane's colour before the bed, and every blade the note touches.
    const auto lights = [&](int i) {   // its glow goes out blade by blade
        const float since = s.at - (float)i;
        return near(i) || (s.loud > 0.0f && since > 0.0f && since < 10.0f + (float)(scatter(i) % 26u));
    };
    const uint32_t full = mix(mix(lane, c.sun, 200), c.body, 130 + nearest(100.0f * s.loud));
    for (int i = s.first; i < kReedCols; ++i) {
        const uint32_t r = scatter(i + 1300);
        const int h = heard[i] / kFine;
        if (!s.rests && lights(i) && r % 4u)
            bar.set(i, h * (22 + (int)(r >> 3 & 31)) / 100, h - (int)(r >> 9 & 3), 0, r >> 12 & 1);
    }
    bar.draw(cv, full, mix(full, c.light, 170));
    const uint32_t dim = mix(lane, c.foot, 165), pale = mix(lane, kGlow, 110), deep = mix(lane, kInk, 120),
                   stem = mix(lane, c.stemLit, 170);
    const int apart = c.head == Head::Oat ? 6 : 5;
    for (int i = s.first + 1, k = 0; i < kReedCols - 4; i += apart, ++k) {
        const uint32_t r = scatter(k + 500);
        const int col = i + (int)(r % 3u), h = (heard[col] + (int)(r >> 9 & 15)) / kFine + (int)(r >> 5 & 15) % 3 - 1;
        if (heard[col] < kFine) continue;
        const int tall = h < 6 ? 6 : h, x = col * kPx, y = kFoot - tall * kPx, lean = nearest(1.15f * bow(col)) * kPx;
        const bool now = near(col), lit = s.rests || lights(col);
        cv.fill(x, y + tall * 2 / 3 * kPx, kPx, (tall - tall * 2 / 3) * kPx, c.stem);
        cv.fill(x + lean / 2 / kPx * kPx, y + 3 * kPx, kPx, tall * 2 / 3 * kPx - 3 * kPx, now ? lane : stem);
        headOf(cv, c.head, x + lean, y, tall,
               now       ? pale
                   : lit ? lane
                         : dim,
               now       ? kGlow
                   : lit ? pale
                         : lane,
               now ? lane : deep, c.stemLit);
    }
}

}   // namespace scenes
}   // namespace gfx
