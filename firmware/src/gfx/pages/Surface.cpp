#include "gfx/pages/Surface.h"

namespace gfx::page {

using scenes::nearest;

namespace {
constexpr int kStep = scenes::kPx, kFloorY = 402;
}  // namespace

void Surface::tone(const FilterShape& s, float oct) const {
    tone([&](float hz) { return s.db(hz, oct); });
}

float Surface::raw(float x, float off, float own) const {
    constexpr float kHitPace = 0.95f, kHitWide = 84.0f, kHitTall = 40.0f;   // px a ms, px, px: a hit is through in about a second
    const float slow = 2.0f * scenes::kPi * (float)(m.runMs % 2400u) / 2400.0f, quick = 2.0f * scenes::kPi * (float)(m.runMs % 1400u) / 1400.0f;
    const float db = (float)gColumns.b[clampi((int)x / kStep, 0, cols())] / 256.0f, passes = db >= 0.0f ? 1.0f : db < -30.0f ? 0.0f : 1.0f + db / 30.0f;
    float still = 0.0f;   // how near it is to standing still, 0..1
    if (stop > 0.0f) {
        still = x < stop ? x / stop : 1.0f;
        x = stop * still * (1.0f - 0.5f * still);   // it goes slower and slower: the waves draw out
    }
    if (slice > 0.0f) x -= slice * floorf(x / slice);
    const float u = x / (float)kWidth;
    float up = off + swell * (0.62f * sinf(18.0f * u - slow + own) + 0.38f * sinf(41.0f * u - quick - 1.7f * own) + 0.5f * w.drive * sinf(83.0f * u - 2.0f * slow + own));   // (the last: the harmonics DRIVE adds)
    for (const uint32_t ago : m.past) {
        float d = x + kHitWide * 1.6f - (float)ago * kHitPace;
        if (ago > 4000) break;
        const float in = slice > 0.0f && ago < 180 ? (float)ago / 180.0f : 1.0f;
        if (slice > 0.0f) d -= slice * floorf(d / slice + 0.5f);   // round and round in its slice, where it comes up and is not just there
        d /= kHitWide;
        if (d > -2.6f && d < 2.6f) up += in * kHitTall * expf(-d * d - (float)ago * 0.0011f);
    }
    if (flat > 0.0f) {
        const float most = 34.0f - 16.0f * flat;
        up *= 1.0f + 2.0f * flat;
        up = up > most ? most : up < -most ? -most : up;
    }
    return kPerDb * db * (1.0f - still) + passes * up * (1.0f - still) - 90.0f * still * still;
}

float Surface::worn(float h) const {
    constexpr float kLoudest = 60.0f;
    if (w.clip > 0.0f) {
        const float most = 40.0f - 26.0f * w.clip, up = h * (1.0f + 2.0f * w.clip);
        h = up > most ? most : up < -most ? -most : up;
    }
    if (w.bits <= 0.0f) return h;
    const float mu = 60.0f * w.compand, all = logf(1.0f + mu), size = fabsf(h);
    if (mu > 0.0f) h *= kLoudest * logf(1.0f + mu * size / kLoudest) / (all * (size > 0.01f ? size : 0.01f));   // COMPAND: more floors for what is quiet
    h = scenes::stair(h * (1.0f + 0.8f * w.bits), 5.0f + 33.0f * w.bits, w.bits < 0.2f ? 5.0f * w.bits : 1.0f);
    if (mu > 0.0f) h = (h < 0.0f ? -kLoudest : kLoudest) * (expf(fabsf(h) * all / kLoudest) - 1.0f) / mu;
    return h;
}

void Surface::shape(float off, float own) const {
    const float blocks = w.rate > 0.0f ? 3.0f + 69.0f * w.rate : 0.0f, sway = 0.6f * swell * w.wow * scenes::swaying(m.runMs, 3400, 1.0f), mid = 0.5f * (float)(kWidth - left);
    int16_t* const ys = gColumns.a + left;
    int16_t last = 0;
    float block = -1e6f, held = 0.0f;
    for (int i = 0, n = cols(); i <= n; ++i) {
        const float x = (float)(i * kStep), b = blocks > 0.0f ? floorf((x - mid) / blocks + 0.5f) : (float)i;
        if (b != block) {
            block = b;
            float at = blocks > 0.0f ? mid + b * blocks : x;
            at += 8.0f * sway + 70.0f * w.seam * (float)(((int)x / 240 & 1) * 2 - 1);   // LOOP ERR: what meets at a seam does not fit
            held = worn(raw(at, off, own));
        }
        const float h = w.mix < 1.0f ? held * w.mix + (1.0f - w.mix) * raw(x, off, own) : held;
        const int y = clampi(kFlat * kFine - nearest((float)kFine * (h + lift)), kHigh * kFine, kLow * kFine);
        if (i) for (int k = 0; k < kStep; ++k) ys[(i - 1) * kStep + k] = (int16_t)(last + (y - last) * k / kStep);
        last = (int16_t)y;
    }
}

void Surface::line(Canvas& cv, int thick, uint32_t ink, uint32_t fill, int alpha) const {
    int16_t* const ys = gColumns.a + left;
    if (alpha) {   // light falls from the line in rays, fainter the further down; in the lane's colour alone, for the ground under it may be any place's
        constexpr int kFalls[] = {4, 8, 12}, kRung = 3 * kStep;   // the feet hang from the tone at rest, a rung at a time: a hit moves the line and what is next to it, so that few tiles are sent again
        static constexpr int8_t kRays[] = {0, 1, 3, 2, 4, 2, 1, 0, 2, 3, 4, 3, 1, 2, 0, 2};
        int16_t *from = ys + kWidth / kStep, *foot = from + kWidth / kStep;   // (a third of the columns is what a surface has)
        uint8_t* const pick = gColumns.pick;
        const int n = cols(), floor_ = kMainTop + kMainH;
        for (int i = 0; i < n; ++i) { ys[i] = ys[i * kStep]; pick[i] = 0; }   // a value a column while the light is drawn
        for (int i = 0; i < n; ++i) from[i] = (int16_t)(rowOf(ys[i]));
        for (int k = 0; k < 3; ++k) {   // count-ok: the falls
            for (int i = 0; i < n; ++i) {
                const int rest = clampi(kFlat - nearest(kPerDb * (float)gColumns.b[i] / 256.0f + lift), kHigh, kLow), y = (rest / kRung + kFalls[k]) * kRung + kRays[(i / 5 + i / 80 * 5 + 5 * k) & 15] * kStep;
                foot[i] = (int16_t)(y > floor_ ? floor_ : y < from[i] ? from[i] : y);
            }
            cv.columns(left, from, foot, pick, n, fill, fill, kStep, alpha * (3 - k) / 3 + 12 * (2 - k));
            int16_t* const last = from;
            from = foot;
            foot = last;
        }
        for (int i = n - 1; i >= 0; --i) {
            const int at = ys[i], next = i + 1 < n ? ys[(i + 1) * kStep] : at;
            for (int k = kStep - 1; k >= 0; --k) ys[i * kStep + k] = (int16_t)(at + (next - at) * k / kStep);
        }
    }
    cv.line(left, ys, cols() * kStep, thick, ink);
}

void Surface::strand(Canvas& cv, const FilterShape& s, float oct, float stray, uint32_t ink) const {
    tone(s, oct);
    shape(34.0f * stray, 1.9f * stray);
    const int n = cols() * kStep;
    for (int i = 0; i < n; ++i) gColumns.a[i] = i % kStep ? gColumns.a[i - 1] : (int16_t)rowOf(gColumns.a[i]);
    cv.curve(left, gColumns.a, n, kStep, ink);   // (what could be heard, or was: only the sound itself is soft, and that costs)
}

void Surface::frayed(Canvas& cv, const FilterShape& s, float drift, uint32_t ink) const {
    if (drift > 0.0f) for (int way = -1; way <= 1; way += 2) strand(cv, s, 0.25f * drift * (float)way, drift * (float)way, ink);   // count-ok: the furthest either way
}

void Surface::flames(Canvas& cv, float drive, uint32_t c, int every) const {
    if (drive <= 0.0f) return;
    const float flare = 0.5f + 0.5f * m.heard;   // taller where a hit is
    const int16_t* const ys = gColumns.a;
    for (int i = left + 2 * kStep, k = 0; i < kWidth; i += every, ++k) {
        const float lick = 0.62f + 0.38f * sinf((float)(m.runMs % 6283u) * 0.007f + (float)((k * 5) % 7));
        const int tall = nearest(78.0f * drive * lick * flare * (0.6f + 0.4f * (float)((k * 3) % 5) / 4.0f)), y = rowOf(ys[i]), top = clampi(y - tall, kHigh, kLow);
        if (y <= top || y >= kLow) continue;
        const int half = (y - top) / 2 / kStep * kStep, foot = y - half, tip = top / kStep * kStep;   // a tongue: broad at its foot
        cv.fill(i - kStep, foot, 3 * kStep, half, c, 170);
        cv.fill(i, tip, kStep, foot - tip, c, 170);
    }
}

void pool(Canvas& cv, float x, float wide, float tall, uint32_t c, int alpha) {
    static constexpr int8_t kCut[] = {0, 4, 1, 3, 0, 5, 2, 3};
    const int rows = nearest(tall / (float)(2 * kStep));   // over and under its middle
    if (alpha <= 0) return;
    for (int r = -rows; r <= rows; ++r) {
        const float up = (float)r / ((float)rows + 0.6f);
        const int half = nearest(0.5f * wide * sqrtf(1.0f - up * up)) - kCut[r & 7] * kStep;   // (its rows end unevenly: light on water)
        if (half > 0) cv.fill(nearest(x) - half, kFloorY + r * kStep, 2 * half, kStep, c, alpha);
    }
}

void shines(Canvas& cv, float x, float wide, float tall, uint32_t c) {
    pool(cv, x, wide, tall, c, 90);   // what lies there is seen through it, water or grass
    pool(cv, x, 0.72f * wide, 0.62f * tall, c, 110);
    pool(cv, x, 0.34f * wide, 0.30f * tall, c, 200);
}

void openEdge(Canvas& cv, uint32_t c) {
    cv.edge(4, c);
}

void says(Canvas& cv, const char* what, int mid, int y) {
    cv.fill(mid - 160, y, 320, 27, 0x0c0e18, 200, 6);
    cv.text(F::kDisplay600_16, mid, y + 5, what, kCapInk, Align::Center);
}

}  // namespace gfx::page
