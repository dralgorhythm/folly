#include "app/modes/PlayMode.h"

#include "app/Ui.h"

namespace app {

void PlayMode::bindings(Bind b[8]) const {
    auto set = [&](int i, B id) { b[i].id = id; };
    set(0, B::Tempo); set(1, B::Swing); set(2, B::PlayedBy); set(3, B::PatternSel);
    set(4, B::Root); set(5, B::Level); set(6, B::Length); set(7, B::Hits);
}

bool PlayMode::describe(const Bind& bd, int, Cell& c) {
    const Lane& ln = ui_.lane();
    const bool smp = ui_.isSamplerPart(ln.part);
    switch (bd.id) {
        case B::PlayedBy:
            c.label.add("PLAYED BY");
            c.value.add(kPartName[ln.part]).add(smp ? " SAMPLE" : " SYNTH");
            c.col = kPartHex[ln.part];
            c.tag.add("SHIFT");
            c.costTag = true;
            return true;
        case B::PatternSel:
            c.label.add("PATTERN");
            c.value.ch('P').num(ui_.tp_.pat + 1);
            if (ui_.tp_.nextPat >= 0) c.value.add(" \xE2\x96\xB8P").num(ui_.tp_.nextPat + 1);   // ▸
            return true;
        case B::Level: c.label.add("LEVEL"); c.value.num(ln.level); c.bar = ln.level / 127.0f; return true;
        default: return false;
    }
}

bool PlayMode::apply(const Bind& bd, int d) {
    Lane& ln = ui_.lane();
    const int sg = signOf(d);
    switch (bd.id) {
        case B::PlayedBy: {
            if (!ui_.shift_) {
                Text t;
                t.add("HOLD SHIFT AND TURN T3 TO MOVE LANE ").num(ui_.sel_ + 1).add(" TO ANOTHER PART");
                ui_.say(t.c_str());
                return true;
            }
            const int was = ln.part;
            ln.part = (uint8_t)clampi(ln.part + sg, 0, kParts - 1);
            if (ln.part == was) return true;
            ui_.part_ = ln.part;
            ui_.toasts_.flash(ui_.sel_, ui_.clock_.nowMs());
            Text t;
            t.add("LANE ").num(ui_.sel_ + 1).add(" NOW PLAYS ON PART ").add(kPartName[ln.part])
                .add(ui_.isSamplerPart(ln.part) ? " (SAMPLER: ITS OWN SAMPLE, NOTES = PITCH)" : " (SYNTH)");
            ui_.say(t.c_str());
            return true;
        }
        case B::PatternSel: {
            const int next = ui_.tp_.nextPat;
            ui_.selectPattern((next >= 0 ? next : ui_.tp_.pat) + sg);
            return true;
        }
        case B::Level: ln.level = (uint8_t)clampi(ln.level + d, 0, 127); return true;
        default: return false;
    }
}

bool PlayMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case B::PlayedBy: value = ui_.lane().part; lo = 0; hi = kParts - 1; return true;
        case B::PatternSel: value = ui_.tp_.nextPat >= 0 ? ui_.tp_.nextPat : ui_.tp_.pat; lo = 0; hi = kPatterns - 1; return true;
        default: return false;
    }
}

// the lanes are on show: the arrows and UP/DOWN pick one, L (already home) stays
bool PlayMode::key(Key k) {
    switch (k) {
        case Key::Lane: ui_.setMode(Mode::Play); return true;
        case Key::Up: case Key::Left: ui_.selectLane((ui_.sel_ + 9) % kLanes); return true;
        case Key::Down: case Key::Right: ui_.selectLane((ui_.sel_ + 1) % kLanes); return true;
        default: return false;
    }
}

}  // namespace app
