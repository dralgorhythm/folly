#include "app/Learned.h"
#include "app/OldLfo.h"
#include "app/Toasts.h"
#include "app/Ui.h"
#include "engines/ColourParams.h"
#include "engines/Points.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"

// MOD held + a knob: a mover reaches what the knob sets (W100). The knob itself stays where it is. Which one it moves and how far is MoversMode's; here
// is only what a knob on the panel is to a mover.
namespace app {

namespace {
constexpr uint8_t kNoTarget = 0xFF;

// The mover target behind a knob, on a lane whose sound is `s`; kNoTarget: nothing a mover reaches.
uint8_t targetOf(const KnobRef& k, const Sound& s) {
    namespace colour = engines::colour;
    if (k.kind == KnobRef::Effect) {   // a value of one of the lane's effects: its WET, or one its row declares
        const fx::lane::EffectDesc* const e = fx::lane::find(k.unit);
        const int record = k.index / kSlotStride, value = k.index % kSlotStride;
        if (value == fx::lane::WET) return slotTarget(record, 0);
        for (int p = 0; e && p < cap::kFxPoints; ++p) if (e->points[p].value == value) return slotTarget(record, 1 + p);
        return kNoTarget;
    }
    if (k.kind != KnobRef::Value) return kNoTarget;
    if (k.unit == core::unit::Colour) {
        switch (k.index) {
            case colour::FILTER: return MTGT_FILTER;
            case colour::LEVEL: return MTGT_LEVEL;
            case colour::PAN: return MTGT_PAN;
            case colour::DELAY: return MTGT_SEND_A;
            case colour::REVERB: return MTGT_SEND_B;
            case colour::LOW: case colour::MID: case colour::HIGH: case colour::COMP: return (uint8_t)(MTGT_LOW + k.index - colour::LOW);
            default: return kNoTarget;
        }
    }
    if (k.unit == core::unit::Sampler) {   // its own page's PITCH, FINE and LEVEL, and its FILTER's CUTOFF
        constexpr int kPitch = 4, kFine = 5, kLevel = 7;   // count-ok: ParamIds.h SMP.PITCH, SMP.FINE, SMP.LEVEL
        if (k.index == engines::kSamplerCutoff) return 0;
        return k.index == kPitch || k.index == kFine ? (uint8_t)MTGT_PITCH : k.index == kLevel ? (uint8_t)MTGT_LEVEL : kNoTarget;
    }
    const engines::EngineDesc* d = engines::find(s.engine);
    if (!d || k.unit != s.engine || k.index >= d->nParams) return kNoTarget;
    for (int p = 0; p < cap::kListenPoints; ++p)
        if (d->listen[p].name && (d->listen[p].knob[0] == k.index || d->listen[p].knob[1] == k.index)) return (uint8_t)p;
    const core::Display show = d->params[k.index].show;
    return (show == core::Display::Pitch || show == core::Display::Semis) && (d->flags & engines::kBends) ? (uint8_t)MTGT_PITCH : kNoTarget;
}
}  // namespace

// MOD opens on a lane that still plays its old LFO, which no page shows: it becomes a mover, or a line says what keeps it. With something to redo it
// waits for the first turn on the page (`turned`), which ends that anyway: to look at a page costs nothing.
void Ui::oldLfo(bool turned) {
    if (ps.mode != Mode::Movers || !hasOldLfo(sound().engine, sound().params) || (undo_.redos() && !turned)) return;
    app::OldLfo now;
    {
        const AudioHold hold(engine_);
        now = oldLfoMoves(pj_, ps.sel);
    }
    if (now == app::OldLfo::Moved && !turned) undo_.name("OLD LFO");
    if (now == app::OldLfo::Set) say(Toast::OldLfo);
    if (now == app::OldLfo::Full) say(Toast::MoversBusy);
}

void Ui::aimTurn(int enc, const Bind& bd, int d, const char* name) {
    if (aimed_.at != whichKnob(enc)) {   // another knob than the last click's, or the same on another lane or page: what is it?
        const KnobRef k = knobOf(bd, d, name);
        if (k.kind && k.unit == core::unit::Colour && k.at < kLanes && k.at != ps.sel) selectLane(k.at);   // (MIX: the lane whose knob it is)
        aimed_ = {whichKnob(enc), targetOf(k, sound())};
    }
    if (aimed_.target == kNoTarget || !moversMode_.reaches(aimed_.target)) { say(Toast::MoverCant, name); return; }
    undo_.begin(clock_.nowMs(), Undo::kRunKnob | whichKnob(enc) | 1u << 28);   // (28: a bit no other turn has)
    undo_.name("MOD");
    const int i = moversMode_.aim(aimed_.target, d);
    dirty();
    if (i < 0) { say(Toast::MoversBusy); return; }
    const Mover m = moversMode_.mover(i);
    Text t, what;
    moversMode_.sourceName(m.source, t);
    t.add(" TO ");
    moversMode_.targetName(m.target, what);
    what.ch(' ');
    moversMode_.depthText(m, what);
    if (t.n + what.n > kToastNameMax) t = what; else t.add(what.c_str());   // (how far is what the hand is turning: what moves it gives way)
    say(Toast::MoverAimed, t.c_str());
}

}  // namespace app
