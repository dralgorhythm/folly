#include "gfx/pages/FxPicture.h"

#include <string.h>

#include "app/FxParams.h"
#include "fx/FxModels.h"
#include "fx/FxRepeat.h"
#include "gfx/pages/Surface.h"

namespace gfx::page {

using scenes::nearest;
constexpr int kPad = 20;

// engines/Colour.cpp compile(): left closes a low pass from 20 kHz, right opens a high pass from 20 Hz
FilterShape::FilterShape(int filter, int reso) {
    constexpr int kOff = 10;   // the stage's own dead zone
    on = filter < -kOff || filter > kOff;
    highPass = filter > 0;
    hz = kLowestHz * powf(2.0f, kOctavesShown * ((highPass ? 0.0f : 1.0f) + (float)filter * 0.001f));
    q = 0.7071f * powf(2.0f, 4.0f * (float)reso * 0.001f);
}
float FilterShape::db(float at, float octaves) const {
    if (!on) return 0.0f;
    // a high pass is the low pass mirrored
    const float fc = hz * powf(2.0f, octaves), r = highPass ? fc / at : at / fc;
    const float a = 1.0f - r * r, b = r / q;
    return -10.0f * log10f(a * a + b * b + 1e-8f);
}
float hzAt(float across) { return kLowestHz * powf(2.0f, kOctavesShown * across); }
float acrossOf(float hz) { return log2f(hz / kLowestHz) / kOctavesShown; }

void drawPunched(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, int left) {
    const Moves& m = f.moves;
    const int amount = punchAmount(v[kPunchAmount]), model = v[kPunchModel];
    const auto share = [&](int i) { return (float)v[i] / 127.0f; };
    const float grit = share(kPunchGritMix), drive = share(kPunchDrive) * grit,
                keep = lowHz(kPunchKeepLow, v[kPunchKeepLow]);
    // as COLOUR wears them
    Surface s{m,
              0.0f,
              (8.0f + 14.0f * m.heard) * (1.0f + 0.9f * drive),
              {drive, share(kPunchBits) * grit, share(kPunchRate) * grit},
              left};
    const int stop = model ? fx::FxRepeat::stopOf(amount) : 0;
    const float all = (float)(kWidth - left);
    // REPEAT: a quarter to a thirty-second, triplets on the left
    if (model == 1 && stop) s.slice = all / (float)((1 << (stop - 1)) * (amount < 0 ? 3 : 2));
    // TAPE: a half note is the width
    if (model == 2 && amount < 0 && stop) s.stop = 0.9f * all / (float)(1 << (stop - 1));
    if (model == 2 && amount > 0) s.w.wow = 4.0f * (float)amount * 0.001f;   // ... and it sways
    const FilterShape open(model ? 0 : fx::punchFilter(amount),
                           jr(fxReal(fxDef(FX_PUNCH, kPunchReso), v[kPunchReso]) * 10.0));
    s.tone([&](float hz) {   // KEEP LOW: what is under it stands over the rest, and stays there
        const float q = keep > 0.0f ? hz / keep : 0.0f, stays = keep > 0.0f ? 1.0f / (1.0f + q * q * q * q) : 0.0f,
                    db = open.db(hz, 0.0f);
        return db + (10.0f - db) * stays;   // dB over the line
    });
    s.shape();
    s.flames(cv, drive, kEmber);
    s.line(cv, 5, mix(kWhite, acc, 110), acc, 0x34);
    for (float x = s.slice; s.slice > 0.0f && x < all - 1.0f; x += s.slice)
        cv.fill(left + nearest(x) - 1, kFlat - 20, 3, kMainTop + kMainH - kFlat + 20, kScreenBg, 150);
}

Heard hear(const Ui& ui, const UiFrameState& f, uint32_t page, int lane) {
    uint8_t in[spectrum::kPitches];
    int head = 0;
    const int16_t* const ring = ui.laneScope(lane, head);
    if (ring) spectrum::of(ring, head, in);
    return Heard(page + (uint32_t)lane, f.nowMs, ring ? in : nullptr, nullptr, f.tp.playing, f.arrives);
}

void dimmed(Canvas& cv) {
    cv.popClip();   // a page's own clip ends above the lower knobs, its place doesn't: gfx/Screen.cpp
    cv.fill(0, 0, kWidth, kHeight, kBox, 150);
    cv.pushClip(0, 0, kWidth, kMainTop + kMainH);
}
void inTheDark(Canvas& cv, const char* why) {
    dimmed(cv);
    says(cv, why, kWidth / 2, kFootY);
}

theatre::Corners meetOf(const int16_t mix[kPunchValues]) {
    return {toneHz(kPunchLowFreq, mix[kPunchLowFreq]), toneHz(kPunchHighFreq, mix[kPunchHighFreq])};
}
theatre::Corners meetOf(const Sound& lane) {
    return {(float)lane.colour[engines::colour::LOW_FREQ], (float)lane.colour[engines::colour::HIGH_FREQ]};
}

void lanesNow(const Ui& ui, theatre::Player lanes[cap::kLanes], float db[cap::kLanes]) {
    const Project& pj = ui.project();
    const int src = clampi(pj.fx.comp[kFxDuckSource], 0, cap::kLanes - 1);
    for (int l = 0; l < cap::kLanes; ++l) {
        const int16_t* const c = pj.sounds[l].colour;
        theatre::Player& p = lanes[l];
        p.c = kPartHex[l];
        p.gain = ui.laneHeard(l) ? (float)c[engines::colour::LEVEL] * 0.1f : theatre::kOff;
        p.pan = (float)c[engines::colour::PAN] * 0.001f;
        p.pump = l == src ? 0.0f : (float)clampi(c[engines::colour::DUCK], 0, 1000) * 0.001f;
        db[l] = 20.0f * log10f(ui.laneLoud(l) + 1e-5f);
    }
}

bool takeLane(const Ui& ui, Ensemble& ten, int lane, uint8_t in[spectrum::kPitches]) {
    int head = 0;
    const int16_t* const ring = ui.laneScope(lane, head);
    if (!ring) return false;
    spectrum::of(ring, head, in);
    ten.take(lane, in);
    return true;
}

void takeOne(const Ui& ui, Ensemble& ten, int but) {
    uint8_t in[spectrum::kPitches];
    if (const int l = ten.due(but); l >= 0) takeLane(ui, ten, l, in);
}

}   // namespace gfx::page
