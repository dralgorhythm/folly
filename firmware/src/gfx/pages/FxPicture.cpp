#include "gfx/pages/FxPicture.h"

#include <string.h>

#include "fx/FxModels.h"
#include "fx/FxRepeat.h"
#include "gfx/pages/Surface.h"

namespace gfx::page {

using scenes::nearest;
constexpr int kPad = 20;

FilterShape::FilterShape(int filter, int reso) {   // engines/Colour.cpp compile(): left closes a low pass from 20 kHz, right opens a high pass from 20 Hz
    constexpr int kOff = 10;   // count-ok: the stage's own dead zone
    on = filter < -kOff || filter > kOff;
    highPass = filter > 0;
    hz = kLowestHz * powf(2.0f, kOctavesShown * ((highPass ? 0.0f : 1.0f) + (float)filter * 0.001f));
    q = 0.7071f * powf(2.0f, 4.0f * (float)reso * 0.001f);
}
float FilterShape::db(float at, float octaves) const {
    if (!on) return 0.0f;
    const float fc = hz * powf(2.0f, octaves), r = highPass ? fc / at : at / fc;   // a high pass is the low pass mirrored
    const float a = 1.0f - r * r, b = r / q;
    return -10.0f * log10f(a * a + b * b + 1e-8f);
}
float hzAt(float across) { return kLowestHz * powf(2.0f, kOctavesShown * across); }
float acrossOf(float hz) { return log2f(hz / kLowestHz) / kOctavesShown; }

// PUNCH on the whole mix, as the surface it makes of it
void drawPunched(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc, int left) {
    const Moves& m = f.moves;
    const int amount = punchAmount(v[kPunchAmount]), model = v[kPunchModel];
    const auto share = [&](int i) { return (float)v[i] / 127.0f; };
    const float drive = share(kPunchDrive);
    Surface s{m, 0.0f, (8.0f + 14.0f * m.heard) * (1.0f + 0.9f * drive), {drive, share(kPunchBits), share(kPunchRate)}, left};   // (as COLOUR wears them)
    const int stop = model ? fx::FxRepeat::stopOf(amount) : 0;
    const float all = (float)(kWidth - left);
    if (model == 1 && stop) s.slice = all / (float)((1 << (stop - 1)) * (amount < 0 ? 3 : 2));   // count-ok: REPEAT: a quarter to a thirty-second, triplets on the left
    if (model == 2 && amount < 0 && stop) s.stop = 0.9f * all / (float)(1 << (stop - 1));        // count-ok: TAPE: a half note is the width
    if (model == 2 && amount > 0) s.w.wow = 4.0f * (float)amount * 0.001f;                       // count-ok: ... and it sways
    const FilterShape open(model ? 0 : fx::punchFilter(amount), jr(fxReal(fxDef(FX_PUNCH, kPunchReso), v[kPunchReso]) * 10.0));
    s.tone(open);
    s.shape();
    s.flames(cv, drive, kEmber);
    s.line(cv, 5, mix(kWhite, acc, 110), acc, 0x34);
    for (float x = s.slice; s.slice > 0.0f && x < all - 1.0f; x += s.slice) cv.fill(left + nearest(x) - 1, kFlat - 20, 3, kMainTop + kMainH - kFlat + 20, kScreenBg, 150);
}

Heard hear(const Ui& ui, const UiFrameState& f, uint32_t page, int lane) {
    uint8_t in[spectrum::kPitches];
    int head = 0;
    const int16_t* const ring = ui.laneScope(lane, head);
    if (ring) spectrum::of(ring, head, in);
    return Heard(page + (uint32_t)lane, f.nowMs, ring ? in : nullptr, nullptr, f.tp.playing);
}

void inTheDark(Canvas& cv, const char* why) {
    cv.fill(0, kMainTop, kWidth, kMainH, kBox, 150);
    says(cv, why);
}
void offHere(Canvas& cv, const Ui& ui) {
    Text t;
    t.add("OFF IN G").num((int)(&ui.pattern() - ui.project().grounds) + 1);
    inTheDark(cv, t.c_str());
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

// PUNCH: the filter it closes on the whole mix, the slice it repeats, cut finer as the knob turns, or the tape's pitch over two beats: falling to
// nothing sooner as the knob turns left, swaying further as it turns right.
void drawPunch(Canvas& cv, const Ui& ui, Box b, uint32_t acc) {
    const int16_t* const v = fxValues(ui.project().fx, FX_PUNCH, 0);
    cv.fill(b.x, b.y, b.w, b.h, kBox, 255, 6);
    cv.stroke(b.x, b.y, b.w, b.h, 1, kLine, false, 255, 6);
    const int amount = punchAmount(v[kPunchAmount]), pw = b.w - 2 * kPad, x0 = b.x + kPad, foot = b.y + b.h - 10, top = b.y + 12;
    const uint32_t c = amount ? acc : kDim;
    if (v[kPunchModel] == 2) {   // count-ok: TAPE (fx::FxPunch::Model)
        const int stop = amount < 0 ? fx::FxRepeat::stopOf(amount) : 0;
        const int level = stop ? top + 4 : (top + foot) / 2, still = stop ? pw >> (stop - 1) : pw;   // where the tape stands: a half note is the width
        const float sway = amount > 0 ? (float)((foot - top) / 2 - 4) * (float)amount * 0.001f : 0.0f;
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < pw; ++i) {
            const float t = 6.2831853f * (float)i / (float)pw;
            ys[i] = (int16_t)(stop ? (i < still ? level + (foot - level) * i / still : foot) : level - jr(sway * (0.65f * sinf(2.0f * t) + 0.35f * sinf(1.236f * t))));
        }
        cv.curve(x0, ys, pw, 3, c, foot, c, 0x30);
    } else if (v[kPunchModel] == 1) {   // count-ok: REPEAT (fx::FxPunch::Model)
        const int stop = fx::FxRepeat::stopOf(amount);   // count-ok: a quarter to a thirty-second, by where the knob sits
        const int parts = stop ? (1 << (stop - 1)) * (amount < 0 ? 3 : 2) : 1;          // count-ok: triplets on the left
        for (int k = 0; k < parts; ++k) {
            const int x = x0 + k * pw / parts, w = (k + 1) * pw / parts - k * pw / parts - 4;
            cv.fill(x, top, w > 2 ? w : 2, foot - top, mix(kBox, c, k ? 110 : 0), 255, 4);
        }
    } else {
        constexpr float kSpan = 40.0f;   // dB shown under the line
        const FilterShape s(fx::punchFilter(amount), jr(fxReal(fxDef(FX_PUNCH, kPunchReso), v[kPunchReso]) * 10.0));
        const int flat = top + (foot - top) / 3;
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < pw; ++i) {
            const int y = flat - jr(s.db(hzAt((float)i / (float)pw)) * (float)(foot - flat) / kSpan);
            ys[i] = (int16_t)(y < top ? top : y > foot ? foot : y);
        }
        cv.curve(x0, ys, pw, 3, c, foot, c, 0x30);
    }
}

}  // namespace gfx::page
