#include "app/modes/MixerMode.h"

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/FxMode.h"

namespace app {

namespace {
constexpr int kCompActive = 0, kCompMix = 6;   // count-ok: COMP's ACTIVE and MIX value indices (app/FxParams.cpp kComp)
}  // namespace

void MixerMode::bindings(Bind b[8]) const {
    if (face()) { pages_.bindings(b); return; }
    theatre_.bindings(b);
}

int MixerMode::compAmount() const {
    const FxSettings& fx = p_.project().fx;
    return fx.comp[kCompActive] ? fx.comp[kCompMix] : 0;
}

bool MixerMode::describe(const Bind& b, int i, Cell& c) const {
    if (b.id != MixComp) return face() ? pages_.describe(b, i, c) : theatre_.describe(b, i, c);
    const int v = compAmount();
    c.label.add("COMP");
    if (face()) c.col = MixPages::kEverything;
    if (v == 0) c.value.add("OFF");
    else c.value.num(v * 100 / 127).ch('%');
    c.bar = (float)v / 127.0f;
    return true;
}

bool MixerMode::apply(const Bind& b, int d) {
    if (b.id != MixComp) return face() ? pages_.apply(b, d) : b.id == FxMode::FxParam && fx_.apply(b, d);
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

bool MixerMode::gap(const Bind& b, float& g) const { return face() && b.id != MixComp ? pages_.gap(b, g) : b.id == FxMode::FxParam && fx_.gap(b, g); }

float MixerMode::bar(const Bind& b) const {
    if (b.id == MixComp) return (float)compAmount() / 127.0f;
    return face() ? pages_.bar(b) : b.id == FxMode::FxParam ? fx_.bar(b) : -1.0f;
}

// MIX's key again goes home: the panel map's rule (Ui::openPlace)
bool MixerMode::key(Key k) {
    if (face()) return pages_.key(k);
    if (k != Key::Ok || !p_.ps.shift) return theatre_.key(k);
    const int to = theatre_.pageOf();
    if (to) pages_.open(to);
    else p_.say(Toast::NoPageBeside);
    return true;
}

}  // namespace app
