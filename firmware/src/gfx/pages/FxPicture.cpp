#include "gfx/pages/FxPicture.h"

#include <string.h>

#include "fx/FxModels.h"
#include "fx/FxRepeat.h"
#include "gfx/pages/Surface.h"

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

// ---- what is done to a sound over time: COMP, DUCK. The right edge is now, and what was heard goes away to the left, so a hit is seen as it is
// heard and its shape follows it. Where nothing has played for a while a few hits stand there, for the knobs to show on.
namespace {
using scenes::nearest;
constexpr int kSide = 316, kMid = kSide + (kWidth - kSide) / 2;   // beside the list
constexpr int kNowX = kWidth - 18, kEvery = scenes::kPx, kWakeCols = (kNowX - kSide) / kEvery, kFromX = kNowX - kWakeCols * kEvery, kSettles = 50;   // (columns past the edge, where a level finds its height)
constexpr float kPace = 0.5f, kColMs = (float)kEvery / kPace;   // px a ms

struct Wake {
    static constexpr int kStood = 3;   // hits that stand there
    float ms[Moves::kPast + kStood], size[Moves::kPast + kStood];
    int n = 0;
    explicit Wake(const Moves& m) {
        constexpr float kLongMs = 1600.0f, kComesMs = 800.0f, kApartMs = 400.0f;
        const auto add = [&](float at, float all) { ms[n] = at; size[n++] = all; };
        float last = 0.0f;
        for (const uint32_t ago : m.past) {
            const float gap = (float)ago - last;
            if (gap > kLongMs) {
                const float in = gap < kLongMs + kComesMs ? (gap - kLongMs) / kComesMs : 1.0f;
                for (int k = 1; k <= kStood; ++k) add(last + kApartMs * (float)k, in);
                break;
            }
            add((float)ago, 1.0f);
            last = (float)ago;
        }
    }
    static float rise(float since) { constexpr float kUpMs = 36.0f; return since <= 0.0f ? 0.0f : since < kUpMs ? since / kUpMs : 1.0f; }   // soft, for the eye: a front that slides and does not flash
    // The most any of them is worth `at` ms ago, as `f(since)` has it, 0..1.
    template <class F> float most(float at, F f) const {
        float top = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float since = ms[i] - at, v = since > 0.0f ? size[i] * rise(since) * f(since) : 0.0f;
            top = v > top ? v : top;
        }
        return top;
    }
};
// Column `i` at height `y`, from the one before it (to its left, and older), which stood at `last`
void across(int16_t* ys, int i, float y, float& last) {
    if (i < kWakeCols) for (int k = 0; k < kEvery; ++k) ys[kNowX - (i + 1) * kEvery + k] = (int16_t)nearest(last + (y - last) * (float)k / (float)kEvery);
    last = y;
}
void ball(Canvas& cv, float x, float y, float r, uint32_t c) {
    if (const int n = nearest(r); n > 0) cv.fill(nearest(x) - n, nearest(y) - n, 2 * n, 2 * n, c, 255, n);
}
}  // namespace

// COMP: the mix as it comes (the thin line) and as it leaves. THRESH is the bar it is pressed down to, RATIO how flat; ATTACK lets a hit's front through,
// RELEASE is how long it takes to come up again, SC HPF lets the low hits off, MAKEUP lifts all of it, and MIX lets back what came. (ATTACK is drawn slower than it is: its first milliseconds are heard but would be under a pixel.) The bar lights
// while it presses.
static void drawComp(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc) {
    auto real = [&](int i) { return (float)fxReal(fxDef(FX_COMP, i), v[i]); };
    constexpr float kUnity = 236.0f, kADb = 3.0f, kBed = -34.0f, kFadeMs = 330.0f;   // the row of 0 dB, rows a dB, what lies under the hits, how they fade to it
    const float thr = real(1), slope = 1.0f - 1.0f / (float)compRatio(v[2]), attack = 14.0f * logf(1.0f + 2.0f * real(3)), release = real(4), makeup = real(5), wet = real(6) / 100.0f;
    const float light = 5.0f * log2f(real(7) / 20.0f);   // dB a low hit loses on its way to what listens, by SC HPF
    const bool on = v[0] != 0;
    const uint32_t c = on ? acc : kDim;
    const Wake w(f.moves);
    const float in = 1.0f - expf(-kColMs / attack), out = 1.0f - expf(-kColMs / release);
    const auto row = [&](float db) { const float y = kUnity - kADb * db; return y < (float)kHigh ? (float)kHigh : y > 416.0f ? 416.0f : y; };
    int16_t *const ys = gColumns.a, *const came = gColumns.b;
    float g = 0.0f, last = 0.0f, lastCame = 0.0f;
    for (int i = kWakeCols + kSettles; i >= 0; --i) {   // from the oldest to now
        const float db = kBed - kBed * w.most((float)i * kColMs, [&](float since) { return expf(-since / kFadeMs); });
        const float over = db - light - thr, want = over > 0.0f ? over * slope : 0.0f;
        g += (want - g) * (want > g ? in : out);
        if (i > kWakeCols) continue;
        across(came, i, row(db), lastCame);
        across(ys, i, row(on ? db + (makeup - g) * wet : db), last);
    }
    constexpr int kLong = kWakeCols * kEvery;
    const float pressed = on ? (g > 12.0f ? 1.0f : g / 12.0f) : 0.0f;
    const int bar = nearest(row(thr + light)), thick = 3 + nearest(5.0f * pressed);
    cv.curve(kFromX, ys + kFromX, kLong, 5, mix(kWhite, c, on ? 90 : 0), kMainTop + kMainH, c, 0x34);
    cv.curve(kFromX, came + kFromX, kLong, kEvery, mix(kWhite, c, 40));
    cv.fill(kFromX, bar - thick, kLong, thick, mix(kEmber, c, nearest(255.0f * pressed)), on ? 170 : 90);   // it rests on what it presses
    ball(cv, (float)kNowX, last, 11.0f + 4.0f * f.moves.heard, kWhite);
    if (!on && f.active > 0) says(cv, "TURN ACTIVE TO HEAR COMP", kMid);
}

// DUCK: the lane on screen, pressed down by every hit of the source, which lies in the dent it made. DUCK and DEPTH are how deep, RELEASE how long it
// takes to come up again.
void drawDuck(Canvas& cv, const UiFrameState& f, float deep, float releaseMs, uint32_t source, uint32_t lane) {
    constexpr float kTop = 206.0f, kDeep = 200.0f, kBall = 13.0f;
    const Wake w(f.moves);
    int16_t* const ys = gColumns.a;
    float last = 0.0f;
    for (int i = kWakeCols; i >= 0; --i) across(ys, i, kTop + kDeep * deep * w.most((float)i * kColMs, [&](float since) { return expf(-since / releaseMs); }), last);
    cv.curve(kFromX, ys + kFromX, kWakeCols * kEvery, 5, mix(kWhite, lane, 90), kMainTop + kMainH, lane, 0x40);
    for (int i = 0; i < w.n; ++i) {
        const float x = (float)kNowX - (w.ms[i] - 36.0f) * kPace, r = kBall * w.size[i] * Wake::rise(w.ms[i]);   // (where the dent is deepest)
        const int at = nearest(x);
        if (at - (int)kBall > kFromX) ball(cv, x, (float)ys[at < kNowX ? at : kNowX - 1] - r - 2.0f, r, source);
    }
    ball(cv, (float)kNowX, last, 9.0f, kWhite);
}

// AMP: the lane's tone as the amp plays it. BASS, MID, TREBLE, PRESENCE and CAB shape it, LEVEL lifts it, DRIVE sets it alight, and the harder the MODEL
// clips, the flatter its waves and the closer its flames.
static void drawAmp(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc) {
    auto real = [&](int i) { return (float)fxReal(fxDef(FX_AMP, i), v[i]); };
    static constexpr float kCabHz[] = {0.0f, 6500.0f, 5500.0f, 4500.0f};   // OFF, 1X12, 2X12, 4X12: where each stops
    static constexpr uint8_t kApart[] = {28, 28, 17, 11, 22};              // OFF, CLEAN, CRUNCH, LEAD, BASS
    static constexpr float kClips[] = {0.0f, 0.1f, 0.6f, 1.0f, 0.45f};
    const int model = clampi(v[0], 0, 4);   // count-ok: BASS is the last of the lists above
    const float drive = model ? real(1) / 100.0f : 0.0f, cab = kCabHz[clampi(v[6], 0, 3)], bass = real(2), mid = real(3), high = real(4) + real(5) * 0.09f;
    const uint32_t c = model ? mix(kEmber, acc, nearest(170.0f * drive)) : kDim;
    const Surface s{f.moves, model ? kPerDb * real(7) : 0.0f, (7.0f + 13.0f * f.moves.heard) * (1.0f + 0.9f * drive), {drive}, kSide, drive * kClips[model]};
    s.tone([&](float hz) {
        if (!model) return 0.0f;
        const float l = hz / 140.0f, h = hz / 2800.0f, m = log2f(hz / 800.0f);
        const float db = bass / (1.0f + l * l) + mid * expf(-m * m / 2.0f) + high * (1.0f - 1.0f / (1.0f + h * h));
        return cab > 0.0f ? db - 10.0f * log10f(1.0f + powf(hz / cab, 4.0f)) - 10.0f * log10f(1.0f + powf(80.0f / hz, 4.0f)) : db;
    });
    s.shape();
    s.flames(cv, drive, c, kApart[model]);
    s.line(cv, 5, mix(kWhite, c, model ? 110 : 0), c, 0x34);
    if (!model && f.active > 0) says(cv, "TURN MODEL TO HEAR THE AMP", kMid);
}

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

// MIX: PUNCH on the whole mix, and WIDTH under it, the two lights on the floor as far apart as the mix is wide.
static void drawMix(Canvas& cv, const UiFrameState& f, const int16_t* v, uint32_t acc) {
    const Moves& m = f.moves;
    const int amount = punchAmount(v[kPunchAmount]), model = v[kPunchModel];
    const float struck = scenes::ringing(m, 70.0f, 200.0f), reach = 130.0f * mixWidth(v[kPunchWidth]), wide = 96.0f * (1.0f + 0.35f * struck);
    const uint32_t lit = mix(kWhite, acc, nearest(85.0f + 60.0f * struck));
    pool(cv, (float)kMid, 2.0f * reach + wide, 20.0f, acc, 90);
    for (int side = -1; side <= 1; side += 2) pool(cv, (float)kMid + (float)side * reach, wide, 30.0f * (1.0f + 0.35f * struck), lit, 255);
    drawPunched(cv, f, v, acc, kSide);
    if (f.active == 1 && (model || !FilterShape(fx::punchFilter(amount), 0).on)) says(cv, model ? "SET PUNCH TO FILTER TO HEAR RESO" : "TURN PUNCH TO HEAR RESO", kMid);
}

Heard hear(const Ui& ui, const UiFrameState& f, uint32_t page, int lane) {
    uint8_t in[spectrum::kPitches];
    int head = 0;
    const int16_t* const ring = ui.laneScope(lane, head);
    if (ring) spectrum::of(ring, head, in);
    return Heard(page + (uint32_t)lane, f.nowMs, ring ? in : nullptr, nullptr, f.tp.playing);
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
static void drawPunch(Canvas& cv, const int16_t* v, Box b, uint32_t acc) {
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

void drawEffect(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, Box b, uint32_t acc) {
    if (view < SLOT_EFFECTS) { drawFxScene(cv, ui, f, view, b); return; }   // (a send slot's effect is its view)
    cv.fill(b.x, b.y, b.w, b.h, kBox, 255, 6);
    cv.stroke(b.x, b.y, b.w, b.h, 1, kLine, false, 255, 6);
    drawPunch(cv, fxValues(ui.project().fx, FX_PUNCH, 0), b, acc);
}

void drawRow(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, uint32_t acc) {
    const int part = ui.part();
    int16_t v[kPunchValues];
    const int n = view == FX_PUNCH ? kPunchValues : kFxParams;
    memcpy(v, fxValues(ui.project().fx, view, part), sizeof(int16_t) * (size_t)n);
    ui.easedFx(v, n, view);
    if (view == FX_COMP) drawComp(cv, f, v, acc);
    else if (view == FX_AMP) drawAmp(cv, f, v, kPartHex[part]);
    else drawMix(cv, f, v, acc);
}

}  // namespace gfx::page
