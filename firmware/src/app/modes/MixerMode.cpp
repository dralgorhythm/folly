#include "app/modes/MixerMode.h"

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/FxMode.h"

namespace app {

namespace {
constexpr int kCompActive = 0, kCompMix = 6;   // count-ok: COMP's ACTIVE and MIX value indices (app/FxParams.cpp kComp)
}  // namespace

void MixerMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    if (pages_.beside()) pages_.bindings(b);
    else theatre_.bindings(b);
    if (!p_.ps.lockOn) return;
    static constexpr struct { BD bd; int8_t colour; } kOwn[] = {{BD::PartLevel, engines::colour::LEVEL}, {BD::LanePan, engines::colour::PAN}, {BD::LanePump, engines::colour::DUCK},
                                                              {BD::SendA, engines::colour::DELAY}, {BD::SendB, engines::colour::REVERB},
                                                              {BD::LaneLow, engines::colour::LOW}, {BD::LaneMid, engines::colour::MID}, {BD::LaneHigh, engines::colour::HIGH}, {BD::LaneComp, engines::colour::COMP},
                                                              {BD::LaneLowFreq, engines::colour::LOW_FREQ}, {BD::LaneHighFreq, engines::colour::HIGH_FREQ},
                                                              {BD::LaneLowCut, engines::colour::LOW_CUT}, {BD::LaneTilt, engines::colour::TILT}, {BD::LaneWidth, engines::colour::WIDTH}};
    for (int i = 0; i < FxMode::kKnobs; ++i)   // a step's lock is open: the lane's knobs are that step's
        for (const auto& o : kOwn) if (b[i].id == B::Table && b[i].bd == o.bd) { b[i] = Bind(); setBind(b, i, FxMode::LaneColour, o.colour); break; }
}

int MixerMode::compAmount() const {
    const FxSettings& fx = p_.project().fx;
    return fx.comp[kCompActive] ? fx.comp[kCompMix] : 0;
}

bool MixerMode::describe(const Bind& b, int i, Cell& c) const {
    if (b.id != MixComp) return pages_.beside() ? pages_.describe(b, i, c) : theatre_.describe(b, i, c);
    const int v = compAmount();
    c.label.add("COMP");
    if (pages_.beside()) c.col = MixPages::kEverything;
    if (v == 0) c.value.add("OFF");
    else c.value.num(v * 100 / 127).ch('%');
    c.bar = (float)v / 127.0f;
    if (p_.ps.lockOn) { c.dis = true; c.why = Toast::SetupNotLockable; }
    return true;
}

bool MixerMode::apply(const Bind& b, int d) {
    if (b.id != MixComp) return pages_.beside() ? pages_.apply(b, d) : fx_.apply(b, d);
    FxSettings& fx = p_.project().fx;
    const int v = clampi(compAmount() + d, 0, 127);
    fx.comp[kCompActive] = v > 0;   // 0 turns the compressor off; any amount turns it on at that MIX
    if (v > 0) fx.comp[kCompMix] = (int16_t)v;
    return true;
}

bool MixerMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    if (b.id != MixComp) return false;
    value = compAmount(); lo = 0; hi = 127;
    return true;
}

bool MixerMode::gap(const Bind& b, float& g) const { return pages_.beside() && b.id != MixComp ? pages_.gap(b, g) : fx_.gap(b, g); }

float MixerMode::bar(const Bind& b) const {
    if (b.id == MixComp) return (float)compAmount() / 127.0f;
    return pages_.beside() ? pages_.bar(b) : fx_.bar(b);
}

const void* MixerMode::value(const Bind& b) const {   // (COMP at 0 is the compressor off, and its first turn puts it on: two numbers)
    const FxSettings& fx = p_.project().fx;
    if (b.id == MixComp) return fx.comp[kCompActive] ? &fx.comp[kCompMix] : nullptr;
    return pages_.beside() ? pages_.value(b) : fx_.value(b);
}

// MIX's key again goes back: the panel map's rule (Ui::openPlace)
bool MixerMode::key(Key k) {
    if (k == Key::Clear && p_.ps.lockOn) return false;   // (the lock clears its own)
    if (pages_.beside()) return pages_.key(k);
    if (k != Key::Ok || !p_.ps.shift) return theatre_.key(k);
    const int to = theatre_.pageOf();
    if (to) pages_.open(to);
    else p_.say(Toast::NoPageBeside);
    return true;
}

}  // namespace app
