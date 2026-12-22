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

// the lanes are on show: the arrows and UP/DOWN pick one, L (already home) stays
bool PlayMode::key(Key k) {
    switch (k) {
        case Key::Lane: p_.setMode(Mode::Play); return true;
        case Key::Left: case Key::Right:
            if (p_.ps.shift) return false;   // SHIFT + ◁ ▷: the Ground (Ui::pressKey)
            p_.selectLane((p_.ps.sel + (k == Key::Right ? 1 : kLanes - 1)) % kLanes);
            return true;
        case Key::Up: p_.selectLane((p_.ps.sel + 9) % kLanes); return true;
        case Key::Down: p_.selectLane((p_.ps.sel + 1) % kLanes); return true;
        default: return false;
    }
}

}  // namespace app
