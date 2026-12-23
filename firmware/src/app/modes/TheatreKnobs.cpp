#include "app/modes/TheatreKnobs.h"

#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/FxMode.h"
#include "app/modes/MixerMode.h"

namespace app {

namespace {
enum Gold : int { Filter, Width, Low, High, Comp, Length, Into, Main };   // the knobs' places while SHIFT is held
constexpr const char* kSoon[2][TheatreKnobs::kKnobs] = {   // count-ok: the lane's and everything's: named, and without a value yet (#1186, #1242)
    {nullptr, nullptr, "LOW", "HIGH", "COMP", nullptr, nullptr, nullptr}, {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "INTO REVERB", nullptr}};
}  // namespace

bool TheatreKnobs::settle(uint32_t now, bool shift) {
    const uint8_t was = gold_;
    for (int i = 0; i < kKnobs; ++i) {
        const uint8_t bit = (uint8_t)(1u << i);
        if (turning_ & bit && now - at_[i] < kRestMs) continue;
        turning_ &= (uint8_t)~bit;
        gold_ = (uint8_t)(shift ? gold_ | bit : gold_ & ~bit);
    }
    return gold_ != was;
}

void TheatreKnobs::turned(int i, uint32_t now) {
    turning_ |= (uint8_t)(1u << i);
    at_[i] = now;
    if (gold(i)) last_ = (int8_t)i;
    else if (i == kPump) whyNoPump();
}

void TheatreKnobs::whyNoPump() const {   // the lane's PUMP turned, and nothing would be heard
    const int16_t* const comp = p_.project().fx.comp;
    const int s = p_.curSound(), key = fx_.lockKey(FxMode::pack(FX_COMP, kFxDuckDepth));
    if (s == comp[kFxDuckSource]) { p_.say(Toast::LaneIsPump, s + 1); return; }
    if (comp[kFxDuckDepth]) return;
    const Ground& g = p_.pattern();
    for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].key == key) return;   // (its steps bring it)
    p_.say(Toast::PumpDepthOff);
}

void TheatreKnobs::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    const int s = p_.curSound();
    const auto lane = [&](int i, BD bd) { if (!gold(i)) setBind(b, i, bd, s); };
    lane(0, BD::PartLevel); lane(1, BD::LanePan); lane(kPump, BD::LanePump); lane(6, BD::SendA); lane(7, BD::SendB);
    const auto all = [&](int i, int16_t v) { if (gold(i)) setBind(b, i, FxMode::FxParam, v); };
    all(Filter, FxMode::pack(FX_PUNCH, kPunchAmount));
    all(Width, FxMode::pack(FX_PUNCH, kPunchWidth));
    all(Low, FxMode::pack(FX_PUNCH, kPunchLow));
    all(High, FxMode::pack(FX_PUNCH, kPunchHigh));
    all(Length, FxMode::pack(FX_COMP, kFxDuckRelease));
    if (gold(Comp)) setBind(b, Comp, MixerMode::MixComp);
    if (gold(Main)) setBind(b, Main, BD::Master);
}

bool TheatreKnobs::describe(const Bind& b, int i, Cell& c) const {
    if (b.id == B::None && kSoon[gold(i)][i]) {
        c.label.add(kSoon[gold(i)][i]);
        c.dis = true;
        c.why = Toast::NothingOnKnob;
        return true;
    }
    if (!fx_.describe(b, i, c)) return false;
    const char* own = b.id != FxMode::FxParam ? nullptr : i == Filter ? fxDef(FX_PUNCH, kPunchModel).list[clampi(p_.project().fx.punch[kPunchModel], 0, kPunchModels - 1)] : i == Length ? "LENGTH" : nullptr;   // the knob is what it does: FILTER, REPEAT, TAPE
    if (own) { c.label.clear(); c.label.add(own); }
    return true;
}

int TheatreKnobs::pageOf() const {
    static constexpr uint8_t kPage[kKnobs] = {MixPages::Filter, 0, MixPages::Eq, MixPages::Eq, MixPages::Comp, MixPages::Pump, MixPages::SendA, 0};
    return kPage[last_];
}

bool TheatreKnobs::key(Key k) {
    if (k != Key::Clear || p_.ps.shift) return false;
    p_.say(Toast::ClearWorksBeside);
    return true;
}

}  // namespace app
