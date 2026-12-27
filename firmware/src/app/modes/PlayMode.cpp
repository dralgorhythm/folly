#include "app/modes/PlayMode.h"

#include "app/FxParams.h"
#include "app/Panel.h"
#include "app/Thin.h"
#include "app/Toasts.h"
#include "engines/ColourParams.h"

namespace app {

namespace {
constexpr int8_t kAllReso = FxMode::pack(FX_PUNCH, kPunchReso), kAllPump = FxMode::pack(FX_COMP, kFxDuckDepth), kAllWidth = FxMode::pack(FX_PUNCH, kPunchWidth);
}

// A RESO behind a FILTER that is off is not heard: the lane's, or everything's
bool PlayMode::needsFilter(const Bind& b) const {
    const Sound& so = p_.sound();
    if (b.id == FxMode::LaneColour) return !engines::colour::filterOpen(so.colour[engines::colour::FILTER]) && !moved(so.movers, cap::kMovers, MTGT_FILTER);
    return b.id == FxMode::FxParam && b.arg == kAllReso && !punchAmount(p_.project().fx.punch[kPunchAmount]);
}

void PlayMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings' signature, the panel's eight knobs
    const int s = p_.ps.sel;
    if (p_.ps.knobKey) {   // what lies behind each of them
        setBind(b, 0, BD::Swing);
        setBind(b, 1, FxMode::FxParam, kAllReso);
        setBind(b, 2, FxMode::FxParam, kAllPump);
        setBind(b, 3, FxMode::FxParam, kAllWidth);
        setBind(b, 4, BD::SendB, s);
        setBind(b, 5, FxMode::LaneColour, engines::colour::RESO);
        setBind(b, 6, BD::LanePump, s);
        setBind(b, 7, BD::LanePan, s);
        return;
    }
    FxMode::bindBand(b);
    setBind(b, 4, BD::SendA, s);
    setBind(b, 5, BD::LaneFilter, s);
    setBind(b, 6, Thin);
    setBind(b, 7, BD::PartLevel, s);
}

bool PlayMode::counted() const { return heardFrom(p_.lane()) <= SRC_EUCLID || heardFrom(p_.lane()) == SRC_PHRASE; }

bool PlayMode::describe(const Bind& b, int, Cell& c) const {
    if (b.id == FxMode::LaneColour || (b.id == FxMode::FxParam && b.arg != FxMode::pack(FX_PUNCH, kPunchAmount))) {
        fx_.describe(b, c);
        c.idle = needsFilter(b) || (b.arg == kAllPump && b.id == FxMode::FxParam && !fx_.anyDuck());
        if (b.id == FxMode::LaneColour || b.arg == kAllWidth) return true;
        c.label.clear();
        c.label.add(b.arg == kAllReso ? "ALL RESO" : "ALL PUMP");
        return true;
    }
    if (fx_.describeBand(b, c)) return true;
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
    if (loopRuns(p_.project(), p_.lane(), p_.ps.sel)) { c.value.add("-"); c.dis = true; c.why = Toast::LoopHasItsTime; return true; }
    const ThinCut now = thinCut(p_.project(), p_.pattern(), p_.ps.sel);
    if (counted() && now.of < 2 && !v) { c.value.add("-"); c.dis = true; c.why = Toast::NothingToThin; return true; }   // count-ok: one hit always plays
    if (!v) c.value.add("OFF");
    else if (counted() && now.of > 1)   // count-ok: a lane emptied by hand keeps its THIN, in percent, till a turn left
        c.value.num(now.left).add(" OF ").num(now.of);
    else c.value.num(v).ch('%');
    return true;
}

// A click rests one hit more, or one fewer: a hit is what is heard, and a percent of sixteen is none
void PlayMode::thin(int d) {
    constexpr int kUncounted = 5;   // percent a click where nobody can count them
    uint8_t& v = p_.lane().rests;
    if (!counted()) { v = (uint8_t)clampi(v + d * kUncounted, 0, kThinAll); return; }
    const ThinCut now = thinCut(p_.project(), p_.pattern(), p_.ps.sel);
    if (now.of < 2) { if (d < 0) v = 0; return; }   // count-ok: one hit always plays
    const int was = now.of - now.left, held = clampi(was + d, 0, now.of - 1);
    if (held == was) return;   // (the end of its travel)
    const int next = held > 0 ? (held - 1) * kThinAll / now.of + 1 : 0;   // the least that rests so many (thinHeld)
    v = (uint8_t)clampi(next == v ? v + d : next, 0, kThinAll);   // (past a hundred hits a percent is more than one)
}

bool PlayMode::apply(const Bind& b, int d) {
    if (b.id == FxMode::FxParam || b.id == FxMode::LaneColour) {
        fx_.apply(b, d);
        if (needsFilter(b)) p_.say(Toast::TurnFirst, engines::colour::kParamDefs[engines::colour::FILTER].name);
        return true;
    }
    if (b.id != Thin) return false;
    thin(d);   // (greyed where it has nothing to rest: describe)
    return true;
}

bool PlayMode::gap(const Bind& b, float& g) const {
    if (b.id != Thin) return fx_.gap(b, g);
    const int n = counted() ? thinCut(p_.project(), p_.pattern(), p_.ps.sel).of : 0;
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
            const int dir = k == Key::Right ? 1 : -1;
            int to = (tp.nextPat >= 0 ? tp.nextPat : tp.pat) + dir;
            if (tp.playing) {   // (an arrow never brings silence: an empty Ground is gone to by its own key, L held)
                while (to >= 0 && to < kGrounds && to != tp.pat && groundEmpty(p_.project(), p_.project().grounds[to])) to += dir;
            }
            if (to < 0 || to >= kGrounds) { p_.say(dir < 0 ? Toast::LineStart : tp.playing ? Toast::NoMusicPast : Toast::LineEnd); return true; }
            p_.selectPattern(to);
            return true;
        }
        default: return false;
    }
}

}  // namespace app
