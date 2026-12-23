#include <string.h>

#include "core/PictureId.h"
#include "app/FxParams.h"
#include "app/Params.h"
#include "fx/FxModels.h"
#include "gfx/HitFace.h"
#include "gfx/Names.h"
#include "gfx/Cast.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/EffectScenes.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Theatre.h"
#include "views/WorldView.h"

// The pages beside MIX (app/modes/MixPages.h): what is done to every lane, each as a place edge to edge under its title.
namespace gfx::page {

namespace {
constexpr uint32_t kGold = MixPages::kEverything;
constexpr uint32_t kEqKey = 0x4d45u << 8, kCompKey = 0x4d43u << 8, kPumpKey = 0x4d50u << 8;   // whose picture gfx::Heard keeps

void easedPunch(const Ui& ui, int16_t v[kPunchValues]) {
    memcpy(v, ui.project().fx.punch, sizeof(int16_t) * kPunchValues);
    ui.easedFx(v, kPunchValues, FX_PUNCH);
}

// The mix's filter as that page's knobs say it: MODEL, CUTOFF, RESO, DRIVE (gfx/scenes/Beach.cpp)
void beachOf(const int16_t mix[kPunchValues], int16_t v[cap::kSoundParams]) {
    constexpr float kLeast = 0.5f, kMost = 14.0f, kTop = 127.0f;   // what its RESO goes through
    const FilterShape s(fx::punchFilter(punchAmount(mix[kPunchAmount])), jr(fxReal(fxDef(FX_PUNCH, kPunchReso), mix[kPunchReso]) * 10.0));
    v[0] = s.highPass ? 2 : 0;   // count-ok: its models, low pass and high pass
    while (v[1] < (int)kTop && cutHz(v[1]) < s.hz) ++v[1];
    v[2] = (int16_t)clampi(jr((s.q - kLeast) * kTop / kMost), 0, (int)kTop);   // count-ok: RESO
    v[3] = mix[kPunchDrive];   // count-ok: DRIVE, the fire
}

// FILTER is the curve as a wave that comes in, the sampler's own FILTER scene on the mix's values
void drawFilter(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    int16_t mix[kPunchValues], v[cap::kSoundParams] = {};
    easedPunch(ui, mix);
    if (mix[kPunchModel]) { drawPunched(cv, f, mix, kGold, 0); return; }
    beachOf(mix, v);
    const HitFaceIn in{core::unit::Sampler, v, f.plays, f.sounding, f.hitAgeMs, kGold, &ui.samples(), f.turnMs, f.turnWay, f.moves, views::backdropOf(core::unit::Sampler + kCast)};
    scenes::beachMix(cv, in, kGold, (float)mix[kPunchBits] / 127.0f, (float)mix[kPunchRate] / 127.0f);
}

// A lane as it sounds now, dB: from its meter (it stands after the fader)
constexpr float kUnheard = -90.0f;
float laneDb(const UiFrameState& f, int lane) { return 20.0f * log10f(f.level[lane] + 1e-5f); }

// EQ, the long pool: the picked lane's jets in front, in its colour, and everything's behind them
void drawEq(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kFirst = FxMode::kKnobs / 2;   // count-ok: the mix's LOW's place, under the lane's
    const int me = ui.sel();
    int16_t v[kPunchValues];
    easedPunch(ui, v);
    theatre::Player lanes[cap::kLanes];
    float db[cap::kLanes];
    lanesNow(ui, lanes, db);
    Ensemble ten(f.nowMs, db, f.tp.playing);
    takeOne(ui, ten, me);
    uint8_t in[spectrum::kPitches];
    const bool heard = takeLane(ui, ten, me, in);
    scenes::Eq e;
    e.lanes = lanes;
    e.shown = me;
    for (int i = 0; i < theatre::kTones; ++i) {
        e.all[i] = toneDb(v[kPunchLow + i]);
        e.lane[i] = (float)ui.project().sounds[me].colour[engines::colour::LOW + i] * 0.1f;
    }
    const int row = f.active >= kFirst ? 1 : 0, part = f.active - row * kFirst;
    if (part >= 0 && part < theatre::kTones) e.turned = row * theatre::kTones + part;
    scenes::fountains(cv, Heard(kEqKey + (uint32_t)me, f.nowMs, heard ? in : nullptr, nullptr, f.tp.playing), &ten, e, f.moves);
}

void easedComp(const Ui& ui, int16_t v[kCompValues]) {
    memcpy(v, ui.project().fx.comp, sizeof(int16_t) * kCompValues);
    ui.easedFx(v, kCompValues, FX_COMP);
}
float compReal(const int16_t* v, int i) { return (float)fxReal(fxDef(FX_COMP, i), v[i]); }

// COMP, the cider press. What it takes away is worked out here from the lanes' meters, as fx/FxComp.cpp would (its own number comes with #1241).
void drawPress(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    enum { ACTIVE, THRESH, RATIO, ATTACK, RELEASE, MAKEUP, MIX, LOW_CUT };   // (app/FxParams.cpp)
    int16_t v[kCompValues];
    easedComp(ui, v);
    scenes::Comp c;
    c.threshDb = compReal(v, THRESH);
    c.ratio = compRatio(v[RATIO]);
    c.attackMs = compReal(v, ATTACK);
    c.releaseMs = compReal(v, RELEASE);
    c.lowCutHz = compReal(v, LOW_CUT);
    c.makeupDb = compReal(v, MAKEUP);
    c.mix = v[ACTIVE] ? compReal(v, MIX) * 0.01f : 0.0f;
    float power = 0.0f;
    for (const float l : f.level) power += l * l;
    c.levelDb = 10.0f * log10f(power + 1e-9f);
    const float over = c.levelDb - c.threshDb;
    c.takenDb = v[ACTIVE] && over > 0.0f ? over * (1.0f - 1.0f / c.ratio) : 0.0f;
    const Heard clock(kCompKey, f.nowMs, nullptr);
    scenes::ciderPress(cv, views::backdropOf(core::unit::CiderPress + kCast), c, f.moves, clock.dtMs(), clock.opened());
}

// PUMP, the sunflowers: a flower a lane, and the lane that pushes them is the sun
void drawPump(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    int16_t v[kCompValues];
    easedComp(ui, v);
    const float depth = compReal(v, kFxDuckDepth) * 0.01f;
    float lane[cap::kLanes];
    uint32_t colours[cap::kLanes];
    for (int l = 0; l < cap::kLanes; ++l) {
        lane[l] = (float)ui.project().sounds[l].colour[engines::colour::DUCK] * 0.001f * depth;
        colours[l] = kPartHex[l];
    }
    scenes::Pump p;
    p.by = clampi(v[kFxDuckSource], 0, cap::kLanes - 1);
    p.shown = ui.sel() == p.by ? -1 : ui.sel();
    p.lengthMs = compReal(v, kFxDuckRelease);
    p.follow = compReal(v, kFxFollow) * 0.01f;
    p.lane = lane;
    p.colours = colours;
    p.dip = depth > 0.0f ? f.duck / depth : 0.0f;
    p.pushDb = depth > 0.0f ? laneDb(f, p.by) + 20.0f * log10f(depth) : kUnheard;   // (at DEPTH 0 its kick moves nobody: the sun stays small)
    const Heard clock(kPumpKey, f.nowMs, nullptr);
    scenes::sunField(cv, views::backdropOf(core::unit::SunField + kCast), p, f.moves, clock.dtMs(), clock.opened());
}

}  // namespace

// What belongs to MIX stands between the theatre's curtains, in gold
static const Backdrop* onStage(core::UnitId place) { return theatre::inColour(views::backdropOf(place), theatre::kGold); }

const Backdrop* mixBackdrop(const Ui& ui) {
    static constexpr core::UnitId kUnits[SLOT_EFFECTS] = {core::unit::FxDelay, core::unit::FxReverb, core::unit::FxChorus};
    const MixPages& p = ui.mixPages();
    switch (p.page()) {
        case MixPages::Theatre: return theatre::inColour(views::backdropOf(core::unit::Theatre), ui.shift() ? theatre::kGold : kPartHex[ui.sel()]);
        case MixPages::SendA: case MixPages::SendB: return views::backdropOf(kUnits[p.view()]);
        case MixPages::Eq: return onStage(core::unit::Fountains);
        case MixPages::Comp: return onStage(core::unit::CiderPress);
        case MixPages::Pump: return onStage(core::unit::SunField);
        default: return views::backdropOf(core::unit::Sampler);
    }
}

void drawMixPage(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const MixPages& p = ui.mixPages();
    switch (p.page()) {
        case MixPages::Filter: drawFilter(cv, ui, f); break;
        case MixPages::Eq: drawEq(cv, ui, f); break;
        case MixPages::Comp: drawPress(cv, ui, f); break;
        case MixPages::Pump: drawPump(cv, ui, f); break;
        default: drawFxScene(cv, ui, f, p.view(), {0, 0, kWidth, kHeight}); break;
    }
    if (p.off() >= 0 && ui.pattern().fxOff >> p.off() & 1) {   // off in this Ground: the place in the dark, and the words that say so
        cv.fill(0, kMainTop, kWidth, kMainH, kBox, 150);
        Text t;
        t.add("OFF IN G").num((int)(&ui.pattern() - ui.project().grounds) + 1);
        says(cv, t.c_str());
    } else if (const char* const first = f.active >= 0 ? p.waitsFor(f.active) : nullptr) says(cv, first);
    Text t;
    if (p.models()) t.add(GLYPH_OK "  ");
    if (p.choosing()) {
        cv.fill(names::kPadX, names::kTopY, kWidth - 2 * names::kPadX, 2 * names::kLine + 4, names::kPaper, 215, 12);
        names::draw(cv, kGold, kWidth / 2, names::kTopY + 5, p.choices(), p.choice(), 26, [&](int i) { return p.choiceName(i); });
        t.add("DONE");
        cv.text(F::kDisplay600_16, kWidth - 3 * names::kPadX, names::kTopY + 5 + names::kLine, t.c_str(), kGold, Align::Right, 5);
        return;
    }
    p.title(t);
    names::title(cv, t.c_str(), kGold);
}

}  // namespace gfx::page
