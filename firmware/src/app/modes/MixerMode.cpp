#include "app/modes/MixerMode.h"

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/modes/FxMode.h"

namespace app {

namespace {
constexpr int kCompActive = 0, kCompMix = 6;   // count-ok: COMP's ACTIVE and MIX value indices (app/FxParams.cpp kComp)
}  // namespace

void MixerMode::bindings(Bind b[8]) const {
    // ten sounds and eight knobs: the selected lane's sound (UP/DOWN and the lane keys pick it) on top, the whole mix below
    const int s = p_.curSound();
    setBind(b, 0, BD::PartLevel, s); setBind(b, 1, BD::LanePan, s); setBind(b, 2, BD::SendA, s); setBind(b, 3, BD::SendB, s);
    setBind(b, 4, BD::Master); setBind(b, 5, MixComp); setBind(b, 6, FxMode::FxParam, FxMode::pack(FX_PUNCH, kPunchAmount)); setBind(b, 7, MixWidth);
}

int MixerMode::compAmount() const {
    const FxSettings& fx = p_.project().fx;
    return fx.comp[kCompActive] ? fx.comp[kCompMix] : 0;
}

bool MixerMode::describe(const Bind& b, int i, Cell& c) const {
    if (b.id == FxMode::FxParam) return fx_.describe(b, i, c);
    if (b.id == MixWidth) { c.label.add("WIDTH"); c.value.add(GLYPH_ENDASH); c.dis = true; c.disabledMsg = "NO MASTER WIDTH YET"; return true; }
    if (b.id != MixComp) return false;
    const int v = compAmount();
    c.label.add("COMP");
    if (v == 0) c.value.add("OFF");
    else c.value.num(v * 100 / 127).ch('%');
    c.bar = (float)v / 127.0f;
    return true;
}

bool MixerMode::apply(const Bind& b, int d) {
    if (b.id == FxMode::FxParam) return fx_.apply(b, d);
    if (b.id != MixComp) return false;
    FxSettings& fx = p_.project().fx;
    const int v = clampi(compAmount() + d, 0, 127);
    fx.comp[kCompActive] = v > 0;   // 0 turns the compressor off; any amount turns it on at that MIX
    if (v > 0) fx.comp[kCompMix] = (int16_t)v;
    return true;
}

bool MixerMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    if (b.id == FxMode::FxParam) return fx_.place(b, value, lo, hi);
    if (b.id != MixComp) return false;
    value = compAmount(); lo = 0; hi = 127;
    return true;
}

bool MixerMode::gap(const Bind& b, float& g) const { return b.id == FxMode::FxParam && fx_.gap(b, g); }

float MixerMode::bar(const Bind& b) const {
    if (b.id == FxMode::FxParam) return fx_.bar(b);
    return b.id == MixComp ? (float)compAmount() / 127.0f : -1.0f;
}

// MIX's key again goes home: the panel map's rule (Ui::openPlace), so MIX has no keys of its own
bool MixerMode::key(Key) { return false; }

}  // namespace app
