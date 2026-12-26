#include "app/FxParams.h"
#include "fx/FxPunch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Scope.h"
#include "gfx/scenes/TheatrePlay.h"

// MIX, the paper theatre: the lane picked in front, in its colour, the others behind it, and while the knob key is held, or behind nine dots, all of them in gold. What stands there is
// the sound (app/modes/TheatreKnobs.h has the knobs, gfx/scenes/TheatrePlay.h the picture). SCOPE beside it has the same knobs. Another page is on show: MixPage.cpp.
namespace gfx::page {

namespace {
theatre::Back backOf(const Ui& ui, int slot, float sent) {   // what the lane's send comes back as
    const FxSettings& fx = ui.project().fx;
    const int bpm = bpmOf(ui.project(), ui.pattern());
    switch (fx.slots[slot]) {
        case FX_DELAY: return {theatre::Back::Echo, sent, (float)delayMs(fx.delay[0], fx.delay[1], bpm), (float)fxReal(fxDef(FX_DELAY, 2), fx.delay[2]) * 0.01f};
        case FX_REVERB: return {theatre::Back::Room, sent, 400.0f + 5000.0f * fxPlace(fx, FX_REVERB, 1, fx.reverb[1]), 0.0f};
        default: return {theatre::Back::Swim, sent, 3000.0f, 0.0f};
    }
}

void drawScope(Canvas& cv, const Ui& ui, const UiFrameState& f, const theatre::Player& lane) {   // the lane on show, on the water
    scenes::ScopeIn in;
    in.lane = ui.sel();
    in.c = lane.c;
    in.ring = ui.laneScope(in.lane, in.head);
    in.loud = ui.laneLoud(in.lane);
    in.nowMs = f.nowMs;
    in.playing = f.tp.playing;
    constexpr int kSteps = 2 * cap::kStepsPerBar;   // counted from PLAY: a Ground of one bar or three doesn't turn the boat back
    if (f.tp.gstep >= 0) in.through = ((float)(f.tp.gstep % kSteps) + (float)f.tp.stepPart / 256.0f) / (float)kSteps;
    in.bpm = (float)bpmOf(ui.project(), ui.pattern());
    in.gain = lane.gain;
    in.pan = lane.pan;
    in.pump = lane.pump;
    in.duck = f.duck;
    const int16_t* const own = ui.project().sounds[in.lane].colour;
    for (int slot = 0; slot < 2; ++slot) {   // count-ok: the lane's two sends
        const theatre::Back b = backOf(ui, slot, (float)clampi(own[slot ? engines::colour::REVERB : engines::colour::DELAY], 0, 1000) * 0.001f);
        if (b.kind == theatre::Back::Echo) { in.echo = b.amount; in.echoMs = b.ms; in.again = b.again; }
        else if (b.kind == theatre::Back::Room) { in.room = b.amount; in.roomMs = b.ms; }
        else in.sway = b.amount;
    }
    scenes::scope(cv, in);
}
}  // namespace

void drawMixer(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    if (ui.mixPages().beside()) { drawMixPage(cv, ui, f); return; }
    const Project& pj = ui.project();
    const FxSettings& fx = pj.fx;
    const int me = ui.sel(), src = clampi(fx.comp[kFxDuckSource], 0, kLanes - 1);

    theatre::Player lanes[kLanes];
    float db[kLanes];
    lanesNow(ui, lanes, db);
    if (ui.mixPages().page() == MixPages::Scope) { drawScope(cv, ui, f, lanes[me]); return; }

    theatre::Whole w;
    w.lanes = lanes;
    w.picked = me;
    w.playing = f.tp.playing;
    w.all = ui.knobShift() || ui.wholeMix();
    w.duck = f.duck;
    const float punch = (float)punchAmount(fx.punch[kPunchAmount]) / 1000.0f;   // -1..1
    (fx.punch[kPunchModel] == fx::FxPunch::REPEAT ? w.repeat : fx.punch[kPunchModel] == fx::FxPunch::TAPE ? w.tape : w.filter) = punch;
    w.tone[0] = toneDb(fx.punch[kPunchLow]);
    w.tone[1] = toneDb(fx.punch[kPunchMid]);
    w.tone[2] = toneDb(fx.punch[kPunchHigh]);
    w.meet = meetOf(fx.punch);
    w.into = (float)fx.punch[kPunchInto] / 127.0f;
    w.width = mixWidth(fx.punch[kPunchWidth]);
    w.comp = fx.comp[0] ? (float)fx.comp[6] / 127.0f : 0.0f;   // count-ok: COMP's ACTIVE and MIX (app/FxParams.cpp kComp)
    w.lengthMs = (float)fxReal(fxDef(FX_COMP, kFxDuckRelease), fx.comp[kFxDuckRelease]);
    w.main = (float)pj.master / 127.0f;
    w.play.c = lanes[me].c;
    w.play.moves = f.moves;
    w.play.pump = lanes[me].pump;
    w.play.pumps = kPartHex[src];
    const int16_t* const mine = pj.sounds[me].colour;
    for (int t = 0; t < theatre::kTones; ++t) w.play.tone[t] = (float)mine[engines::colour::LOW + t] * 0.1f;   // LOW, MID, HIGH
    w.play.meet = meetOf(pj.sounds[me]);
    w.play.comp = (float)mine[engines::colour::COMP] * 0.001f;
    w.play.back[0] = backOf(ui, 0, (float)clampi(mine[engines::colour::DELAY], 0, 1000) * 0.001f);
    w.play.back[1] = backOf(ui, 1, (float)clampi(mine[engines::colour::REVERB], 0, 1000) * 0.001f);
    const int part = f.active == 2 ? 0 : f.active == 3 ? 2 : -1;   // count-ok: LOW's place and HIGH's, and the tone each is
    (ui.theatre() && f.active >= 0 && ui.theatre()->gold(f.active) ? w.turned : w.play.turned) = part;

    Ensemble ten(f.nowMs, db, f.tp.playing);
    uint8_t in[spectrum::kPitches];
    takeOne(ui, ten, me);
    float was[Heard::kSpan];
    theatre::openWith(ten, me, was);
    const bool heard = takeLane(ui, ten, me, in);
    const Heard front(0x7e000000u + (uint32_t)me, f.nowMs, heard ? in : nullptr, was, f.tp.playing);
    theatre::playAll(cv, front, ten, w);
    openEdge(cv, w.all ? theatre::kGold : lanes[me].c);

    Str<12> whose;
    if (w.all) whose.add("EVERYTHING");
    else whose.add("LANE ").num(me + 1);
    Text what;
    if (!w.all) { if (samplerOf(pj, me)) sampleName(what, ui, me); else what.add(soundName(pj.sounds[me].engine, pj.sounds[me].preset, pj.sounds[me].role)); }
    theatre::sign(cv, whose.c_str(), what.c_str(), w.all ? theatre::kGold : lanes[me].c);
}

}  // namespace gfx::page
