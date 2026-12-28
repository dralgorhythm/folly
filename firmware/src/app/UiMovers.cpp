#include <string.h>

#include "app/FxSettings.h"
#include "app/Learned.h"
#include "app/Toasts.h"
#include "app/Ui.h"
#include "engines/ColourParams.h"
#include "engines/Points.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"

// MOD held + a knob: a mover reaches what the knob sets; the knob itself stays where it is. Which mover, and how far,
// is MoversMode's.
namespace app {

namespace {
constexpr uint8_t kNoTarget = 0xFF;

// kNoTarget: nothing a mover reaches.
uint8_t targetOf(const KnobRef& k, const Sound& s) {
    namespace colour = engines::colour;
    if (k.kind == KnobRef::Effect) {   // the effect's WET, or a value its row declares
        const fx::lane::EffectDesc* const e = fx::lane::find(k.unit);
        const int record = k.index / kSlotStride, value = k.index % kSlotStride;
        if (value == fx::lane::WET) return slotTarget(record, 0);
        for (int p = 0; e && p < cap::kFxPoints; ++p)
            if (e->points[p].value == value) return slotTarget(record, 1 + p);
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
            case colour::DUCK: return MTGT_PUMP;
            case colour::RESO: return MTGT_RESO;
            case colour::LOW_CUT:
            case colour::TILT:
            case colour::WIDTH: return (uint8_t)(MTGT_LOW_CUT + k.index - colour::LOW_CUT);
            case colour::LOW:
            case colour::MID:
            case colour::HIGH:
            case colour::COMP: return (uint8_t)(MTGT_LOW + k.index - colour::LOW);
            default: return kNoTarget;
        }
    }
    if (k.unit == core::unit::FxPunch) {
        switch (k.index) {
            case kPunchAmount: return MIX_FILTER;
            case kPunchReso: return MIX_RESO;
            case kPunchWidth: return MIX_WIDTH;
            case kPunchInto: return MIX_INTO;
            case kPunchLow:
            case kPunchMid:
            case kPunchHigh: return (uint8_t)(MIX_LOW + k.index - kPunchLow);
            default: return kNoTarget;
        }
    }
    if (k.unit == core::unit::FxComp) return k.index == kFxDuckDepth ? (uint8_t)MIX_PUMP : kNoTarget;
    if (k.unit == core::unit::Sampler) {   // its own page's PITCH, FINE and LEVEL, and its FILTER's CUTOFF
        constexpr int kPitch = 4, kFine = 5, kLevel = 7;   // ParamIds.h SMP.PITCH, SMP.FINE, SMP.LEVEL
        if (k.index == engines::kSamplerCutoff) return 0;
        return k.index == kPitch || k.index == kFine ? (uint8_t)MTGT_PITCH
            : k.index == kLevel                      ? (uint8_t)MTGT_LEVEL
                                                     : kNoTarget;
    }
    const engines::EngineDesc* d = engines::find(s.engine);
    if (!d || k.unit != s.engine || k.index >= d->nParams) return kNoTarget;
    for (int p = 0; p < cap::kListenPoints; ++p)
        if (d->listen[p].name && (d->listen[p].knob[0] == k.index || d->listen[p].knob[1] == k.index))
            return (uint8_t)p;
    // only TUNE: other knobs that read in notes are a filter's, one oscillator's or a bend's
    return !strcmp(d->params[k.index].name, "TUNE") && (d->flags & engines::kBends) ? (uint8_t)MTGT_PITCH : kNoTarget;
}
}   // namespace

void Ui::aimTurn(int enc, const Bind& bd, int d, const char* name) {
    if (aimed_.at != whichKnob(enc)) {   // another knob than the last click's, or the same on another lane or page
        const KnobRef k = knobOf(bd);
        // MIX: the lane whose knob it is
        if (k.kind && k.unit == core::unit::Colour && k.at < kLanes && k.at != ps.sel) selectLane(k.at);
        aimed_ = {whichKnob(enc), targetOf(k, sound())};
    }
    if (aimed_.target == kNoTarget || !moversMode_.reaches(aimed_.target, isMixTarget(aimed_.target))) {
        say(Toast::MoverCant, name);
        return;
    }
    undo_.begin(clock_.nowMs(), Undo::kRunKnob | whichKnob(enc) | 1u << 28);   // 28: a bit no other turn has
    Str<40> lab;   // as MOVERS calls the knob: TO FILTER, or ALL TO FILTER for the whole mix's
    Text to;
    moversMode_.targetName(aimed_.target, to);
    if (isMixTarget(aimed_.target)) lab.add("ALL ");
    // an effect and its knob fill the label: depthLabel
    if (aimed_.target < MTGT_SLOT || isMixTarget(aimed_.target)) lab.add("TO ");
    lab.add(to.c_str());
    undo_.name(lab.c_str());
    const int i = moversMode_.aim(aimed_.target, d);
    dirty();
    if (i < 0) {
        say(Toast::MoversBusy);
        return;
    }
    const Mover m = moversMode_.mover(i);
    Text t, what;
    moversMode_.sourceName(m.source, t);
    t.add(" TO ");
    moversMode_.targetName(m.target, what);
    what.ch(' ');
    moversMode_.depthText(m, what);
    // how far is what the hand is turning: what moves it gives way
    if (t.n + what.n >= kSampleNameLen) t = what;
    else t.add(what.c_str());
    say(Toast::MoverAimed, t.c_str());
}

}   // namespace app
