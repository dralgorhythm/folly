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

// The rice hill's country late in the evening, its foreground the lane's own hill: what lies under the picture's last row is its foot
const Backdrop* dusk(const Backdrop* bd, uint32_t hill) {
    static Backdrop late;
    if (!bd) return nullptr;
    const uint32_t hash = (bd->hash ^ hill) * 16777619u + 1u;
    if (late.hash == hash) return &late;
    late = *bd;
    late.hash = hash;
    const int ground = bd->px[bd->w * bd->h / 2 - 1] & 15;
    for (int i = 0; i < kBackdropColours; ++i) {
        const uint16_t c = bd->pal[i];
        const uint32_t full = (uint32_t)((c >> 11) * 255 / 31) << 16 | (uint32_t)((c >> 5 & 63) * 255 / 63) << 8 | (uint32_t)((c & 31) * 255 / 31);
        late.pal[i] = rgb565(i == ground ? hill : mix(0x202c60, full, 120));
    }
    return &late;
}

}  // namespace

const Backdrop* emptyBackdrop(const Ui& ui) { return dusk(views::backdropOf(core::unit::RiceHill), hillOf(ui)); }

void drawEmpty(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kAcross = kWidth / scenes::kPx, kRise = 78, kFoot = 420, kEachEdge = 6;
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
        top[x] = (int16_t)(kFoot - scenes::nearest((db + 72.0f) * (float)kRise / 12.0f * leap / scenes::kPx) * scenes::kPx);
        foot[x] = kHeight;
        gColumns.pick[x] = 0;
    }
    const uint32_t body = hillOf(ui), edge = mix(kPartHex[ui.part()], kWhite, 150);
    cv.columns(0, top, foot, gColumns.pick, kAcross, body, body, scenes::kPx);
    for (int x = 0; x < kAcross; ++x) foot[x] = (int16_t)(top[x] + kEachEdge);
    cv.columns(0, top, foot, gColumns.pick, kAcross, edge, edge, scenes::kPx);
}

}  // namespace gfx::page
