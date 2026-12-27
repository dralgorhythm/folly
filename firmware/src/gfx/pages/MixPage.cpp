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
    const FilterShape s(fx::punchFilter(punchAmount(mix[kPunchAmount])), scenes::nearest((float)fxReal(fxDef(FX_PUNCH, kPunchReso), mix[kPunchReso]) * 10.0f));
    v[0] = s.highPass ? 2 : 0;   // count-ok: its models, low pass and high pass
    while (v[1] < (int)kTop && cutHz(v[1]) < s.hz) ++v[1];
    v[2] = (int16_t)clampi(scenes::nearest((s.q - kLeast) * kTop / kMost), 0, (int)kTop);   // count-ok: RESO
    v[3] = mix[kPunchDrive];   // count-ok: DRIVE, the fire
}

// FILTER is the curve as a wave that comes in, the sampler's own FILTER scene on the mix's values
void drawFilter(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    int16_t mix[kPunchValues], v[cap::kSoundParams] = {};
    easedPunch(ui, mix);
    if (mix[kPunchModel]) { drawPunched(cv, f, mix, kGold, 0); return; }
    beachOf(mix, v);
    const HitFaceIn in{core::unit::Sampler, v, f.plays, f.sounding, f.hitAgeMs, kGold, &ui.samples(), f.turnMs, f.turnWay, f.moves, views::backdropOf(core::unit::Sampler + kCast)};
    scenes::beachMix(cv, in, kGold, (float)mix[kPunchBits] / 127.0f, (float)mix[kPunchRate] / 127.0f, lowHz(kPunchKeepLow, mix[kPunchKeepLow]), (float)mix[kPunchGritMix] / 127.0f);
}

// A lane as it sounds now, dB: from its meter (it stands after the fader)
constexpr float kUnheard = -90.0f;
float laneDb(const UiFrameState& f, int lane) { return 20.0f * log10f(f.level[lane] + 1e-5f); }

// EQ, the long pool: the picked lane's jets in front, in its colour, and everything's behind them
void drawEq(Canvas& cv, const Ui& ui, const UiFrameState& f) {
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
    const int16_t* const own = ui.project().sounds[me].colour;
    const float tilt = tiltDb(v[kPunchTilt]), leans = (float)own[engines::colour::TILT] * 0.1f;
    e.all[0] -= tilt, e.all[theatre::kTones - 1] += tilt, e.lane[0] -= leans, e.lane[theatre::kTones - 1] += leans;
    e.allCut = lowHz(kPunchLowCut, v[kPunchLowCut]);
    e.allMono = lowHz(kPunchMonoLow, v[kPunchMonoLow]);
    e.laneCut = own[engines::colour::LOW_CUT] > 20 ? (float)own[engines::colour::LOW_CUT] : 0.0f;   // count-ok: the foot of the knob
    e.laneWide = (float)own[engines::colour::WIDTH] * 0.01f;
    e.allMeet = meetOf(v);
    e.laneMeet = meetOf(ui.project().sounds[me]);
    static constexpr int8_t kPart[] = {0, 1, 2, -1, 0, -1, 2, -1};   // count-ok: the part each of its knobs is about, a level's or the frequency's under it
    if (f.active >= 0 && kPart[f.active] >= 0) e.turned = (ui.wholeMix() != ui.mixPages().over() ? theatre::kTones : 0) + kPart[f.active];
    scenes::fountains(cv, Heard(kEqKey + (uint32_t)me, f.nowMs, heard ? in : nullptr, nullptr, f.tp.playing), ten, e, f.moves);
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
    c.mostDb = compMost(v[kFxMost]);
    c.takenDb = v[ACTIVE] && over > 0.0f ? fminf(over * (1.0f - 1.0f / c.ratio), c.mostDb) : 0.0f;
    const Heard clock(kCompKey, f.nowMs, nullptr);
    scenes::ciderPress(cv, views::backdropOf(core::unit::CiderPress + kCast), c, f.moves, clock.dtMs(), clock.opened());
}

// PUMP, the sunflowers: a flower a lane, and the lane that pushes them is the sun
// What LENGTH, ATTACK and HOLD make of a kick, 0..1, played once when one of them turns and no kick comes: the two short ones three times as slow, and
// with a short way back. A click meanwhile waits for the bow under way, and then there is one more, of the last value.
float shownBow(const UiFrameState& f, const int16_t* v) {
    enum { AtLength = 1, AtAttack = 4, AtHold };   // their places on the page
    constexpr uint32_t kQuietMs = 2000;
    constexpr float kSlower = 3.0f, kBackMs = 60.0f, kGone = 4.0f;   // (so many times its LENGTH, and it is up)
    static struct { uint32_t at = 0, click = 0, kickAt = 0; float down = 0.0f, held = 0.0f, back = 0.0f; bool on = false, waits = false; } b;
    const uint32_t click = f.nowMs - f.turnMs;
    if (f.duck > 0.01f) b.kickAt = f.nowMs;
    if (f.nowMs - b.kickAt < kQuietMs && b.kickAt) return b.on = b.waits = false, 0.0f;
    const bool length = f.active == AtLength;
    if ((length || f.active == AtAttack || f.active == AtHold) && (int32_t)(click - b.click) > 2) {   // (the clock may be read twice)
        b.click = click;
        b.waits = true;
    }
    if (!b.on && b.waits) {
        const float slow = length ? 1.0f : kSlower;
        b.on = true, b.waits = false, b.at = f.nowMs;
        b.down = slow * compReal(v, kFxDuckAttack), b.held = b.down + slow * compReal(v, kFxDuckHold), b.back = length ? compReal(v, kFxDuckRelease) : kBackMs;
    }
    const float gone = (float)(f.nowMs - b.at);
    if (gone > b.held + kGone * b.back) b.on = false;
    return !b.on ? 0.0f : gone < b.down ? gone / b.down : gone <= b.held ? 1.0f : expf((b.held - gone) / b.back);
}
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
    p.shown = ui.sel();
    if (p.shown == p.by) {   // the lane that pushes is the sun: the one it pushes most stands in front, so that every knob is seen on it
        p.shown = p.by ? 0 : 1;
        const auto pushed = [&](int l) { return ui.project().sounds[l].colour[engines::colour::DUCK]; };   // (its own amount: DEPTH at 0 doesn't change who it is)
        for (int l = 0; l < cap::kLanes; ++l) if (l != p.by && pushed(l) > pushed(p.shown)) p.shown = l;
    }
    p.lengthMs = compReal(v, kFxDuckRelease);
    p.follow = compReal(v, kFxFollow) * 0.01f;
    p.tails = compReal(v, kFxDuckTails) * 0.01f * depth;
    p.lane = lane;
    p.colours = colours;
    p.dip = fmaxf(depth > 0.0f ? f.duck / depth : 0.0f, shownBow(f, v));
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
        case MixPages::Theatre: case MixPages::Whole: return theatre::inColour(views::backdropOf(core::unit::Theatre), ui.knobShift() || ui.wholeMix() ? theatre::kGold : kPartHex[ui.sel()]);
        case MixPages::Scope: return views::backdropOf(core::unit::OpenWater);
        case MixPages::SendA: case MixPages::SendB: return views::backdropOf(kUnits[p.view()]);
        case MixPages::LaneEq: return theatre::inColour(views::backdropOf(core::unit::Fountains), kPartHex[ui.sel()]);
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
        case MixPages::LaneEq: case MixPages::Eq: drawEq(cv, ui, f); break;
        case MixPages::Comp: drawPress(cv, ui, f); break;
        case MixPages::Pump: drawPump(cv, ui, f); break;
        default: drawFxScene(cv, ui, f, p.view()); break;
    }
    if (ui.pattern().fxOff >> p.off() & 1) dimmed(cv);
    const uint32_t ink = p.whole() ? kGold : kPartHex[ui.sel()];
    openEdge(cv, ink);
    if (p.choosing()) {
        names::pick(cv, kGold, {p.choices(), p.choice(), -1}, [&](int i) { return p.choiceName(i); });
        names::level(cv, kGold);
        return;
    }
    Text t;
    if (p.level() || p.behind()) t.add(ui.upKey()).add("  ");
    p.title(t);
    names::title(cv, t.c_str(), ink);
}

}  // namespace gfx::page
