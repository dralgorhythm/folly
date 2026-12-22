#include "app/modes/PlayMode.h"

#include "app/Panel.h"

namespace app {

// design 5, HOME: the band on top (TEMPO SWING ENERGY MAIN), the selected lane below
void PlayMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings' signature, the panel's eight knobs
    setBind(b, 0, BD::Tempo); setBind(b, 1, BD::Swing); setBind(b, 2, BD::Energy); setBind(b, 3, BD::Master);
    setBind(b, 4, B::Root); setBind(b, 5, BD::LaneLevel); setBind(b, 6, B::Length); setBind(b, 7, BD::LaneFilter);
}

// every HOME knob is a table row or one of Ui's shared knobs: nothing of its own to describe, turn or place
bool PlayMode::describe(const Bind&, int, Cell&) const { return false; }
bool PlayMode::apply(const Bind&, int) { return false; }
bool PlayMode::place(const Bind&, int&, int&, int&) const { return false; }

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
