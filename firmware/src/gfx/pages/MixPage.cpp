#include <string.h>

#include "app/FxParams.h"
#include "app/Params.h"
#include "fx/FxModels.h"
#include "fx/FxTone.h"
#include "gfx/HitFace.h"
#include "gfx/Names.h"
#include "gfx/Cast.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Theatre.h"
#include "views/WorldView.h"

// The pages beside MIX (app/modes/MixPages.h): what is done to every lane, each as a place edge to edge under its title.
namespace gfx::page {

namespace {
constexpr uint32_t kGold = MixPages::kEverything;

void easedPunch(const Ui& ui, int16_t v[kPunchValues]) {
    memcpy(v, ui.project().fx.punch, sizeof(int16_t) * kPunchValues);
    ui.easedFx(v, kPunchValues, FX_PUNCH);
}

// The mix's filter as that page's knobs say it: MODEL, CUTOFF, RESO (gfx/scenes/Beach.cpp)
void beachOf(const int16_t mix[kPunchValues], int16_t v[cap::kSoundParams]) {
    constexpr float kLeast = 0.5f, kMost = 14.0f, kTop = 127.0f;   // what its RESO goes through
    const FilterShape s(fx::punchFilter(punchAmount(mix[kPunchAmount])), jr(fxReal(fxDef(FX_PUNCH, kPunchReso), mix[kPunchReso]) * 10.0));
    v[0] = s.highPass ? 2 : 0;   // count-ok: its models, low pass and high pass
    while (v[1] < (int)kTop && cutHz(v[1]) < s.hz) ++v[1];
    v[2] = (int16_t)clampi(jr((s.q - kLeast) * kTop / kMost), 0, (int)kTop);   // count-ok: RESO
}

// FILTER is the curve as a wave that comes in, the sampler's own FILTER scene on the mix's values
void drawFilter(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    int16_t mix[kPunchValues], v[cap::kSoundParams] = {};
    easedPunch(ui, mix);
    if (mix[kPunchModel]) { drawPunched(cv, f, mix, kGold, 0); return; }
    beachOf(mix, v);
    const HitFaceIn in{core::unit::Sampler, v, f.plays, f.sounding, f.hitAgeMs, kGold, &ui.samples(), f.turnMs, f.turnWay, f.moves, views::backdropOf(core::unit::Sampler + kCast)};
    scenes::beachWave(cv, in, kGold);
    if (f.active == 1 && !punchAmount(ui.project().fx.punch[kPunchAmount])) says(cv, "TURN FILTER TO HEAR RESO");   // count-ok: RESO's place
}

// EQ: the mix as a surface that rises where a knob lifts it and sinks where one takes away (fx/FxTone.h's two corners)
void drawEq(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    int16_t v[kPunchValues];
    easedPunch(ui, v);
    const auto gain = [](int stored) { return powf(10.0f, toneDb(stored) * 0.05f); };
    const float low = gain(v[kPunchLow]), mid = gain(v[kPunchMid]), high = gain(v[kPunchHigh]);
    Surface s{f.moves, 0.0f, 8.0f + 14.0f * f.moves.heard, {}};
    s.tone([&](float hz) {   // the parts are what a one-pole at each corner lets by, and add up to the sound
        const float a = hz / fx::FxTone::kLowHz, b = hz / fx::FxTone::kHighHz, la = 1.0f / (1.0f + a * a), lb = 1.0f / (1.0f + b * b);
        const float re = low * la + mid * (lb - la) + high * (1.0f - lb), im = -low * a * la + mid * (a * la - b * lb) + high * b * lb;
        return 10.0f * log10f(re * re + im * im + 1e-9f);
    });
    s.shape();
    s.line(cv, 5, mix(kWhite, kGold, 110), kGold, 0x34);
}

void drawPump(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const int src = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1), li = ui.sel();
    int16_t v[] = {pj.fx.comp[kFxDuckDepth], pj.fx.comp[kFxDuckRelease], pj.sounds[ui.part()].colour[engines::colour::DUCK]};
    ui.easedFx(v, 3, FX_SENDS);   // count-ok: the three above (a view with no list in it, that no page shows)
    const float deep = li == src ? 0.0f : (float)v[2] * 0.001f * (float)fxReal(fxDef(FX_COMP, kFxDuckDepth), v[0]) * 0.01f;
    drawDuck(cv, f, deep, (float)fxReal(fxDef(FX_COMP, kFxDuckRelease), v[1]), kPartHex[src], kPartHex[li], 0);
    if (li == src) says(cv, "THIS LANE PUMPS: PICK ONE IT PUSHES");
}
}  // namespace

const Backdrop* mixBackdrop(const Ui& ui) {
    static constexpr core::UnitId kUnits[SLOT_EFFECTS] = {core::unit::FxDelay, core::unit::FxReverb, core::unit::FxChorus};
    const MixPages& p = ui.mixPages();
    switch (p.page()) {
        case MixPages::Theatre: return theatre::inColour(views::backdropOf(core::unit::Theatre), ui.shift() ? theatre::kGold : kPartHex[ui.sel()]);
        case MixPages::SendA: case MixPages::SendB: return views::backdropOf(kUnits[p.view()]);
        case MixPages::Filter: if (!p.model()) return views::backdropOf(core::unit::Sampler); [[fallthrough]];
        default: return byNight(views::backdropOf(ui.project().sounds[ui.part()].engine));
    }
}

void drawMixPage(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const MixPages& p = ui.mixPages();
    switch (p.page()) {
        case MixPages::Filter: drawFilter(cv, ui, f); break;
        case MixPages::Eq: drawEq(cv, ui, f); break;
        case MixPages::Comp: drawMixComp(cv, ui, f, kGold); break;
        case MixPages::Pump: drawPump(cv, ui, f); break;
        default: drawFxScene(cv, ui, f, p.view(), {0, 0, kWidth, kHeight}); break;
    }
    if (p.off() >= 0 && ui.pattern().fxOff >> p.off() & 1) {   // off in this Ground: the place in the dark, and the words that say so
        cv.fill(0, kMainTop, kWidth, kMainH, kBox, 150);
        Text t;
        t.add("OFF IN G").num((int)(&ui.pattern() - ui.project().grounds) + 1);
        says(cv, t.c_str());
    }
    Text t;
    if (p.models()) t.add(GLYPH_OK "  ");
    if (p.choosing()) {
        cv.fill(names::kPadX, names::kTopY, kWidth - 2 * names::kPadX, 2 * names::kLine + 4, names::kPaper, 215, 12);
        names::draw(cv, kGold, kWidth / 2, names::kTopY + 5, p.models(), p.model(), 26, [&](int i) { return p.modelName(i); });
        t.add("DONE");
        cv.text(F::kDisplay600_16, kWidth - 3 * names::kPadX, names::kTopY + 5 + names::kLine, t.c_str(), kGold, Align::Right, 5);
        return;
    }
    p.title(t);
    names::title(cv, t.c_str(), kGold);
}

}  // namespace gfx::page
