#include "app/modes/TheatreKnobs.h"

#include "app/FxSettings.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/FxMode.h"
#include "app/modes/MixerMode.h"

namespace app {

namespace {
enum Gold : int { Filter, Width, Low, High, Comp, Length, Into, Main };   // the knobs' places
}   // namespace

bool TheatreKnobs::gold() const { return pages_.whole(); }

void TheatreKnobs::turned(int i) {
    if (!gold() && i == kPump) whyNoPump();
    if (gold() && i == Length) whyNoDepth();   // (no lane with PUMP: FxMode says that)
    if (gold() && i == Into) {
        const auto& on = p_.project().fx.slots;
        if ((on[0] != FX_DELAY && on[1] != FX_DELAY) || (on[0] != FX_REVERB && on[1] != FX_REVERB))
            p_.say(Toast::IntoNeedsBoth);
    }
}

void TheatreKnobs::whyNoPump() const {
    const int s = p_.curSound();
    if (p_.ps.knobKey) {
        const uint32_t in = chokedBy(p_.project(), s);
        if (in && !(in & ~(1u << s))) p_.say(Toast::ChokeAlone);
        return;
    }
    if (s == p_.project().fx.comp[kFxDuckSource]) p_.say(Toast::LaneIsPump, s + 1);
    else whyNoDepth();
}

void TheatreKnobs::whyNoDepth() const {
    if (!p_.project().fx.comp[kFxDuckDepth] && !fx_.stepsBring(fx_.lockKey(FxMode::pack(FX_COMP, kFxDuckDepth))))
        p_.say(Toast::PumpDepthOff);
}

void TheatreKnobs::bindings(Bind b[8]) const {
    if (gold()) {
        const auto all = [&](int i, int16_t v) { setBind(b, i, FxMode::FxParam, v); };
        all(Filter, FxMode::pack(FX_PUNCH, kPunchAmount));
        all(Width, FxMode::pack(FX_PUNCH, kPunchWidth));
        all(Low, FxMode::pack(FX_PUNCH, kPunchLow));
        all(High, FxMode::pack(FX_PUNCH, kPunchHigh));
        setBind(b, Comp, MixerMode::MixComp);
        all(Length, FxMode::pack(FX_COMP, kFxDuckRelease));
        all(Into, FxMode::pack(FX_PUNCH, kPunchInto));
        setBind(b, Main, BD::Master);
        return;
    }
    const bool behind = p_.ps.knobKey;
    const int s = p_.curSound();
    setBind(b, 0, BD::SendB, s);
    setBind(b, Width, behind ? BD::LaneWidth : BD::LanePan, s);
    setBind(b, Low, behind ? BD::LaneLowFreq : BD::LaneLow, s);
    setBind(b, High, behind ? BD::LaneHighFreq : BD::LaneHigh, s);
    setBind(b, Comp, BD::LaneComp, s);
    setBind(b, kPump, behind ? BD::LaneChoke : BD::LanePump, s);
    setBind(b, 6, BD::SendA, s);
    setBind(b, 7, BD::PartLevel, s);
}

bool TheatreKnobs::describe(const Bind& b, int i, Cell& c) const {
    if (b.id == FxMode::FxParam && i == Filter) return fx_.describeBand(b, c);   // as on HOME
    if (!fx_.describe(b, c)) return false;
    if (b.id == FxMode::FxParam && i == Length) {
        c.label.clear();
        c.label.add("PUMP LENGTH");
    }
    return true;
}

}   // namespace app
