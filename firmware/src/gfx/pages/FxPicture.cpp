#include "gfx/pages/FxPicture.h"

#include "fx/FxRepeat.h"
#include "gfx/WaveScratch.h"

namespace gfx::page {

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

void bristles(Canvas& cv, int x0, const int16_t* ys, int n, float drive, int top, uint32_t c, int every) {
    constexpr int kTall = 34;
    if (drive <= 0.0f) return;
    for (int i = every / 2, k = 0; i < n; i += every, ++k) {
        const float lean = 0.55f + 0.45f * (float)((k * 5) % 7) / 6.0f;   // uneven, the same every time
        const int y = ys[i] - jr(kTall * drive * lean), at = y > top ? y : top;
        if (at < ys[i]) cv.fill(x0 + i, at, 3, ys[i] - at, c, 200);
    }
}

bool sounding(const UiFrameState& f, float at, float lasts) {
    const float age = (float)f.hitAgeMs;
    return f.tp.playing && age >= at && age < at + lasts;
}

// COMP: on the left what comes out for what goes in; on the right a hit as it came (dim) and as it leaves, ATTACK letting its front through and
// RELEASE letting go after it.
static void drawComp(Canvas& cv, const int16_t* v, Box b, uint32_t acc) {
    auto real = [&](int i) { return (float)fxReal(fxDef(FX_COMP, i), v[i]); };
    constexpr float kFloor = -60.0f, kCeil = 12.0f, kShownMs = 700.0f, kHitMs = 240.0f, kTailDb = -26.0f;
    const float thr = real(1), ratio = (float)compRatio(v[2]), attack = real(3), release = real(4), makeup = real(5), wet = real(6) / 100.0f;
    const bool on = v[0] != 0;
    const int sz = b.h - 24, sx = b.x + kPad, sy = b.y + 12;
    auto yOf = [&](float db) { return sy + jr((kCeil - (db < kFloor ? kFloor : db > kCeil ? kCeil : db)) / (kCeil - kFloor) * (float)sz); };
    auto cut = [&](float in) { return in > thr ? (in - thr) * (1.0f - 1.0f / ratio) : 0.0f; };
    int16_t* const ys = gColumns.a;
    cv.fill(sx, sy, sz, sz, kStepOff, 255, 4);
    for (int i = 0; i < sz; ++i) ys[i] = (int16_t)yOf(kFloor - kFloor * (float)i / (float)sz);
    cv.curve(sx, ys, sz, 1, kDim);
    for (int i = 0; i < sz; ++i) {
        const float in = kFloor - kFloor * (float)i / (float)sz;
        ys[i] = (int16_t)yOf(in + (makeup - cut(in)) * wet);
    }
    cv.curve(sx, ys, sz, 4, on ? acc : kDim, sy + sz, on ? acc : kDim, 0x30);
    cv.fill(sx + jr((thr - kFloor) / -kFloor * (float)sz), sy, 1, sz, kWarn, 160);
    const int hx = sx + sz + 24, hw = b.x + b.w - kPad - hx;
    if (hw < sz / 2) return;   // (a small box: the curve alone)
    int16_t* const in = gColumns.b;
    float g = 0.0f;
    const float step = kShownMs / (float)hw;
    for (int i = 0; i < hw; ++i) {
        const float t = (float)i * step, db = t < kHitMs ? 0.0f : kTailDb - (t - kHitMs) * 0.03f, want = cut(db);
        g += (want - g) * (1.0f - expf(-step / (want > g ? attack : release)));
        in[i] = (int16_t)yOf(db);
        ys[i] = (int16_t)yOf(db + (makeup - g) * wet);
    }
    cv.curve(hx, in, hw, 2, kDim);
    cv.curve(hx, ys, hw, 4, on ? acc : kDim, sy + sz, on ? acc : kDim, 0x30);
}

// AMP: its tone, low to high, LEVEL lifting all of it and DRIVE standing on it as the harmonics it adds.
static void drawAmp(Canvas& cv, const int16_t* v, Box b, uint32_t c) {
    auto real = [&](int i) { return (float)fxReal(fxDef(FX_AMP, i), v[i]); };
    static constexpr float kCabHz[] = {0.0f, 6500.0f, 5500.0f, 4500.0f};   // OFF, 1X12, 2X12, 4X12: where each stops
    static constexpr uint8_t kEvery[] = {24, 24, 12, 6, 18};         // OFF, CLEAN, CRUNCH, LEAD, BASS: the harder the model clips, the closer its harmonics
    constexpr float kSpan = 26.0f;   // dB either side of the middle
    const int pw = b.w - 2 * kPad, mid = b.y + b.h / 2, x0 = b.x + kPad;
    const float cab = kCabHz[clampi(v[6], 0, 3)], pres = real(5) * 0.03f;
    int16_t* const ys = gColumns.a;
    cv.fill(x0, mid, pw, 1, kTabLine);
    for (int i = 0; i < pw; ++i) {
        const float hz = 40.0f * powf(400.0f, (float)i / (float)(pw - 1)), l = hz / 140.0f, h = hz / 2800.0f, m = log2f(hz / 800.0f);
        float db = real(7) + real(2) / (1.0f + l * l) + real(3) * expf(-m * m / 2.0f) + (real(4) + pres) * (1.0f - 1.0f / (1.0f + h * h));
        if (cab > 0.0f) db -= 10.0f * log10f(1.0f + powf(hz / cab, 4.0f)) + 10.0f * log10f(1.0f + powf(80.0f / hz, 4.0f));
        db = db < -kSpan ? -kSpan : db > kSpan ? kSpan : db;
        ys[i] = (int16_t)(mid - jr(db * (float)(b.h / 2 - 8) / kSpan));
    }
    const bool on = v[0] != 0;
    if (on) bristles(cv, x0, ys, pw, real(1) / 100.0f, b.y + 6, c, kEvery[clampi(v[0], 0, 4)]);   // count-ok: LEAD and BASS are the last of the list above
    cv.curve(x0, ys, pw, 4, on ? c : kDim, b.y + b.h - 6, on ? c : kDim, 0x26);
}

// PUNCH: the filter it closes on the whole mix, the slice it repeats, cut finer as the knob turns, or the tape's pitch over two beats: falling to
// nothing sooner as the knob turns left, swaying further as it turns right. With the room, WIDTH under it: how far the mix
// reaches to each side, the ticks at as it was.
static void drawPunch(Canvas& cv, const int16_t* v, Box b, uint32_t acc) {
    const bool wide = b.w >= kWidth / 3;
    const int amount = punchAmount(v[kPunchAmount]), pw = b.w - 2 * kPad, x0 = b.x + kPad, foot = b.y + b.h - (wide ? 70 : 10), top = b.y + 12;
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
        cv.curve(x0, ys, pw, wide ? 4 : 3, c, foot, c, 0x30);
    } else if (v[kPunchModel] == 1) {   // count-ok: REPEAT (fx::FxPunch::Model)
        const int stop = fx::FxRepeat::stopOf(amount);   // count-ok: a quarter to a thirty-second, by where the knob sits
        const int parts = stop ? (1 << (stop - 1)) * (amount < 0 ? 3 : 2) : 1;          // count-ok: triplets on the left
        for (int k = 0; k < parts; ++k) {
            const int x = x0 + k * pw / parts, w = (k + 1) * pw / parts - k * pw / parts - 4;
            cv.fill(x, top, w > 2 ? w : 2, foot - top, mix(kBox, c, k ? 110 : 0), 255, 4);
        }
    } else {
        constexpr float kSpan = 40.0f;   // dB shown under the line
        const FilterShape s(amount, jr(fxReal(fxDef(FX_PUNCH, kPunchReso), v[kPunchReso]) * 10.0));
        const int flat = top + (foot - top) / 3;
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < pw; ++i) {
            const int y = flat - jr(s.db(hzAt((float)i / (float)pw)) * (float)(foot - flat) / kSpan);
            ys[i] = (int16_t)(y < top ? top : y > foot ? foot : y);
        }
        cv.curve(x0, ys, pw, wide ? 4 : 3, c, foot, c, 0x30);
    }
    if (!wide) return;
    const int cx = b.x + b.w / 2, y = b.y + b.h - 38, unit = pw / 4 - 14, reach = jr(unit * mixWidth(v[kPunchWidth]));
    cv.fill(cx - unit, y - 10, 2, 32, kDim);
    cv.fill(cx + unit, y - 10, 2, 32, kDim);
    cv.fill(cx - reach, y, 2 * reach + 6, 12, acc, 255, 6);
    cv.text(F::kDisplay600_16, x0, y - 5, "L", kDim);
    cv.text(F::kDisplay600_16, x0 + pw, y - 5, "R", kDim, Align::Right);
}

void drawEffect(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, Box b, uint32_t acc) {
    if (view < SLOT_EFFECTS) { drawFxScene(cv, ui, f, view, b, acc); return; }   // (a send slot's effect is its view)
    const int part = ui.part();
    const int16_t* v = fxValues(ui.project().fx, view, part);
    cv.fill(b.x, b.y, b.w, b.h, kBox, 255, 6);
    cv.stroke(b.x, b.y, b.w, b.h, 1, kLine, false, 255, 6);
    switch (view) {
        case FX_COMP: drawComp(cv, v, b, acc); break;
        case FX_AMP: drawAmp(cv, v, b, kPartHex[part]); break;
        case FX_PUNCH: drawPunch(cv, v, b, acc); break;
        default: break;
    }
}

}  // namespace gfx::page
