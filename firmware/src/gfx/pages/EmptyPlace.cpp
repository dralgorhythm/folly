#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "core/PictureId.h"
#include "gfx/Spectrum.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

// A place that holds nothing yet: how loud the lane is goes by on the evening lake, the newest at the left.
namespace gfx::page {

namespace {
using scenes::kPx;
constexpr int kCols = kWidth / kPx, kBarCols = 3, kBars = kCols / kBarCols + 1;   // art columns; a bar's last is a gap
constexpr int kMid = 110 * kPx, kReach = 19 * kPx, kFull = 127;
constexpr uint32_t kBarsIn50Ms = 3;
constexpr int kBarSamples = (int)spectrum::kRate / 60;
constexpr uint32_t kWater = 0x3d4d7c, kPale = 0xfff6de;
static_assert(kBars <= kWaveCols && (spectrum::kSamples & (spectrum::kSamples - 1)) == 0,
              "a wave holds them, and the ring wraps by a mask");

// The loudest of two bars' time (a low note's half cycle is longer than one), `ago` bars back; 0..kFull.
int loudness(const int16_t* ring, int head, int ago) {
    const int back = clampi((ago + 2) * kBarSamples, 0, spectrum::kSamples);
    int peak = 0;
    for (int k = 0; k < 2 * kBarSamples; ++k) {
        const int v = ring[(head + spectrum::kSamples - back + k) & (spectrum::kSamples - 1)];
        if (abs(v) > peak) peak = abs(v);
    }
    const float level = (float)peak / 32768.0f;
    return scenes::nearest((float)kFull * scenes::unit(1.5f * sqrtf(level * sqrtf(level))));
}

// The bars, kept in gWaves. They go on by whole ones, so what is inside the shape stands still for the display.
const int8_t* carried(const Ui& ui, uint32_t nowMs) {
    static uint32_t last;
    int8_t* const bars = gWaves.a.y;
    const uint32_t no = (uint32_t)((uint64_t)nowMs * kBarsIn50Ms / 50), key = 0x4500u + (uint32_t)ui.part();
    if (gWaves.key != key) {
        gWaves.key = key;
        memset(bars, 0, kBars);
        last = no;
    }
    const int came = no - last < (uint32_t)kBars ? (int)(no - last) : kBars;
    last = no;
    int head = 0, was = bars[0];
    const int16_t* const ring = ui.laneScope(ui.part(), head);
    memmove(bars + came, bars, (size_t)(kBars - came));
    for (int i = came - 1; i >= 0; --i) {
        const int now = ring ? loudness(ring, head, i) : 0, least = was * 13 / 16;
        was = now > least ? now : least;   // up at once, down in a slope
        bars[i] = (int8_t)was;
    }
    return bars;
}
}   // namespace

const Backdrop* emptyBackdrop() { return views::backdropOf(core::unit::EveningLake); }

void drawEmpty(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kCalm = 2;   // px: the lane's colour lies this thin where nothing sounds
    const int8_t* const bars = carried(ui, f.nowMs);
    const uint32_t lane = kPartHex[ui.part()];
    for (const bool core : {false, true}) {
        for (int i = 0; i < kCols; ++i) {
            const int h = bars[i / kBarCols] * kReach / kFull;
            int half = core ? h * 5 / 8 : h > kCalm ? h : kCalm;
            if (i % kBarCols == kBarCols - 1 || (core && half < kPx)) half = 0;
            gColumns.a[i] = (int16_t)(kMid - half);
            gColumns.b[i] = (int16_t)(kMid + half);
            gColumns.pick[i] = h <= kCalm;
        }
        cv.columns(0, gColumns.a, gColumns.b, gColumns.pick, kCols, core ? mix(lane, kPale, 140) : lane,
                   mix(lane, kWater, 120), kPx);
    }
}

}   // namespace gfx::page
