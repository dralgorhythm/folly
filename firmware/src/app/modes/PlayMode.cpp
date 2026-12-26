#include "app/modes/PlayMode.h"

#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/Thin.h"
#include "app/Toasts.h"

namespace app {

void PlayMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings' signature, the panel's eight knobs
    const int s = p_.ps.sel;
    setBind(b, 0, p_.ps.shift ? BD::Swing : BD::Tempo);
    setBind(b, 1, FxMode::FxParam, FxMode::pack(FX_PUNCH, kPunchAmount));
    setBind(b, 2, BD::Energy);
    setBind(b, 3, BD::Master);
    setBind(b, 4, BD::SendA, s);
    setBind(b, 5, BD::PartLevel, s);
    setBind(b, 6, Thin);
    setBind(b, 7, BD::LaneFilter, s);
}

bool PlayMode::counted() const { return heardFrom(p_.lane()) <= SRC_EUCLID; }

bool PlayMode::describe(const Bind& b, int, Cell& c) const {
    if (b.id == FxMode::FxParam) {
        fx_.describe(b, c);
        c.label.clear();
        c.label.add("ALL ").add(fxDef(FX_PUNCH, kPunchModel).list[clampi(p_.project().fx.punch[kPunchModel], 0, kPunchModels - 1)]);
        return true;
    }
    if (b.id != Thin) return false;
    const int v = p_.lane().rests;
    c.label.add("THIN ").num(p_.ps.sel + 1);
    c.bar = bar(b);
    if (heardFrom(p_.lane()) == SRC_FOLLOW) {   // (it plays what the lane it follows does)
        c.value.add("-");
        c.dis = true;
        c.why = Toast::LaneFollows;
        return true;
    }
    int n = 0;
    const int left = v && counted() ? thinLeft(p_.pattern(), p_.ps.sel, n) : 0;
    if (!v) c.value.add("OFF");
    else if (n) c.value.num(left).add(" OF ").num(n);
    else c.value.num(v).ch('%');
    return true;
}

// A click goes on until a hit more rests, or one fewer: a hit is what is heard, and a percent of sixteen is none
void PlayMode::thin(int d) {
    constexpr int kUncounted = 5;   // percent a click where nobody can count them
    uint8_t& v = p_.lane().rests;
    int n = 0;
    int was = counted() ? thinLeft(p_.pattern(), p_.ps.sel, n) : 0;
    if (!n) { v = (uint8_t)clampi(v + d * kUncounted, 0, kThinAll); return; }
    for (const int way = d > 0 ? 1 : -1; d; d -= way) {
        const uint8_t from = v;
        int left = was;
        while (left == was && v != (way > 0 ? kThinAll : 0)) { v = (uint8_t)(v + way); left = thinLeft(p_.pattern(), p_.ps.sel, n); }
        if (left == was && way > 0) v = from;   // (the strongest stays)
        if (left == n) v = 0;
        was = left;
    }
}

bool PlayMode::apply(const Bind& b, int d) {
    if (b.id == FxMode::FxParam) return fx_.apply(b, d);
    if (b.id != Thin) return false;
    if (heardFrom(p_.lane()) != SRC_FOLLOW) thin(d);
    return true;
}

bool PlayMode::gap(const Bind& b, float& g) const {
    if (b.id != Thin) return fx_.gap(b, g);
    int n = 0;
    if (counted()) thinLeft(p_.pattern(), p_.ps.sel, n);
    g = n ? 1.0f / (float)n : 0.05f;
    return true;
}
float PlayMode::bar(const Bind& b) const { return b.id == Thin ? (float)p_.lane().rests / (float)kThinAll : fx_.bar(b); }

// the lanes are on show: UP and DOWN pick one, ◁ ▷ the Ground (SHIFT + ▷ a copy of this one in the next empty one), L (already home) stays
bool PlayMode::key(Key k) {
    switch (k) {
        case Key::Lane: p_.setMode(Mode::Play); return true;
        case Key::Left: case Key::Right: {
            if (k == Key::Right && p_.ps.shift) { p_.copyGroundOn(); return true; }
            const Transport& tp = p_.transport();
            p_.selectPattern(clampi((tp.nextPat >= 0 ? tp.nextPat : tp.pat) + (k == Key::Right ? 1 : -1), 0, kGrounds - 1));
            return true;
        }
        case Key::Up: p_.selectLane((p_.ps.sel + 9) % kLanes); return true;
        case Key::Down: p_.selectLane((p_.ps.sel + 1) % kLanes); return true;
        default: return false;
    }
}

}  // namespace app
