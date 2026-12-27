#include <math.h>

#include "core/PictureId.h"
#include "gfx/Heard.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/EffectScenes.h"
#include "views/WorldView.h"

// A place that holds nothing yet, a World's slot: the lane's own sound as one hill in its colour, under an evening sky.
namespace gfx::page {

namespace {
uint32_t hillOf(const Ui& ui) { return mix(kPartHex[ui.part()], 0x1c2c4c, 120); }

constexpr uint32_t kNight = 0x141a34;   // the ground we stand on

// The rice hill's country late in the evening, its foreground that ground: a page may draw no further down than its line
const Backdrop* dusk(const Backdrop* bd) {
    static Backdrop late;
    if (!bd) return nullptr;
    const uint32_t hash = bd->hash * 16777619u + 1u;
    if (late.hash == hash) return &late;
    late = *bd;
    late.hash = hash;
    const int ground = bd->px[bd->w * bd->h / 2 - 1] & 15;
    for (int i = 0; i < kBackdropColours; ++i) {
        const uint16_t c = bd->pal[i];
        const uint32_t full = (uint32_t)((c >> 11) * 255 / 31) << 16 | (uint32_t)((c >> 5 & 63) * 255 / 63) << 8 | (uint32_t)((c & 31) * 255 / 31);
        late.pal[i] = rgb565(i == ground ? kNight : mix(0x202c60, full, 120));
    }
    return &late;
}

}  // namespace

const Backdrop* emptyBackdrop() { return dusk(views::backdropOf(core::unit::RiceHill)); }

void drawEmpty(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kAcross = kWidth / scenes::kPx, kRise = 78, kFoot = 420, kEachEdge = 5;
    constexpr float kFree = 70.0f, kMost = (float)(kFoot / scenes::kPx - 34) - kFree;   // art rows a crest rises freely, and the most it gets above that: clear of the names
    constexpr uint32_t kHaze = 0x47497a;
    const Heard heard = hear(ui, f, 0x4500u, ui.part());
    const float leap = 1.0f + 0.45f * scenes::ringing(f.moves, 90.0f, 260.0f);
    int16_t *const top = gColumns.a, *const foot = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {   // a hill in the haze before the mountains: the terraces and the herons belong to CRUSH
        const float u = (float)x / (float)kAcross;
        top[x] = (int16_t)(scenes::nearest(82.0f + 3.0f * sinf(5.0f * u + 0.6f) + 1.5f * sinf(13.0f * u)) * scenes::kPx);
        foot[x] = kHeight;
        gColumns.pick[x] = 0;
    }
    cv.columns(0, top, foot, gColumns.pick, kAcross, kHaze, kHaze, scenes::kPx);
    for (int x = 0; x < kAcross; ++x) {
        const float at = (float)x * (float)(Heard::kSpan * 2 - 1) / (float)kAcross;
        const int i = (int)at;
        const float left = fmaxf(heard.now(i), heard.rest(i)), db = left + (at - (float)i) * (fmaxf(heard.now(i + 1), heard.rest(i + 1)) - left);
        float rows = (db + 72.0f) * (float)kRise / 12.0f * leap / scenes::kPx;
        if (rows > kFree) rows = kFree + kMost * (rows - kFree) / (rows - kFree + kMost);
        top[x] = (int16_t)scenes::nearest((float)Canvas::kFine * ((float)kFoot - rows * (float)scenes::kPx));
    }
    const uint32_t body = hillOf(ui), edge = mix(kPartHex[ui.part()], kWhite, 150);
    int16_t* const line = gColumns.b;   // the sound itself: soft, between the pixels
    for (int x = 0; x < kWidth; ++x) {
        const int i = x / scenes::kPx, next = i + 1 < kAcross ? i + 1 : i;
        line[x] = (int16_t)(top[i] + (top[next] - top[i]) * (x % scenes::kPx) / scenes::kPx);
    }
    cv.line(0, line, kWidth, kEachEdge, edge, kHeight, body, 255);
    for (int x = 0; x < kAcross; ++x) top[x] = (int16_t)(top[x] / Canvas::kFine);
    // its foot lies in shade, along a third of its own outline
    constexpr int kWide = 9;   // columns to each side
    int sum = 0;
    for (int i = -kWide; i <= kWide; ++i) sum += kFoot - top[i < 0 ? 0 : i];
    for (int x = 0; x < kAcross; ++x) {
        const int shade = kFoot - sum / (3 * (2 * kWide + 1));   // count-ok: a third
        sum += top[x > kWide ? x - kWide : 0] - top[x + kWide + 1 < kAcross ? x + kWide + 1 : kAcross - 1];
        foot[x] = (int16_t)(shade > top[x] + kEachEdge ? shade : top[x] + kEachEdge);
    }
    for (int x = 0; x < kAcross; ++x) top[x] = foot[x], foot[x] = kHeight, gColumns.pick[x] = Canvas::kLeads;
    const uint32_t dark = mix(body, kNight, 165);
    cv.columns(0, top, foot, gColumns.pick, kAcross, dark, dark, scenes::kPx);
    // the ground we stand on, with grass, higher to both sides
    for (int x = 0; x < kAcross; ++x) {
        const float side = fabsf((float)x / (float)kAcross - 0.5f) * 2.0f;
        const int blade = x * 37 % 11 < 4 ? x * 53 % 7 : 0;   // count-ok: art pixels
        top[x] = (int16_t)((kHeight / scenes::kPx - 37 - scenes::nearest(13.0f * side * side + 1.5f * sinf((float)x * 0.11f)) - blade - (blade ? (int)(4.0f * side) : 0)) * scenes::kPx);   // count-ok: art pixels
        foot[x] = kHeight;
        gColumns.pick[x] = 0;
    }
    cv.columns(0, top, foot, gColumns.pick, kAcross, kNight, kNight, scenes::kPx);
}

}  // namespace gfx::page
