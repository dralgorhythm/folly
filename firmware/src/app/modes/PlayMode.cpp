#include "app/modes/PlayMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"

namespace app {

void PlayMode::bindings(Bind b[8]) const {
    auto set = [&](int i, auto id, int arg = 0) { b[i] = Bind::of(id, arg); };
    set(0, BD::Tempo); set(1, BD::Swing); set(2, B::PlayedBy); set(3, B::PatternSel);
    set(4, B::Root); set(5, BD::LaneLevel); set(6, B::Length); set(7, B::Hits);
}

bool PlayMode::describe(const Bind& bd, int, Cell& c) {
    const Lane& ln = p_.lane();
    const bool smp = p_.isSamplerPart(ln.part);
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
            c.value.ch('P').num(p_.tp_.pat + 1);
            if (p_.tp_.nextPat >= 0) c.value.add(" " GLYPH_NEXT "P").num(p_.tp_.nextPat + 1);   // ▸
            return true;
        default: return false;
    }
}

bool PlayMode::apply(const Bind& bd, int d) {
    Lane& ln = p_.lane();
    const int sg = signOf(d);
    switch (bd.id) {
        case B::PlayedBy: {
            if (!p_.ps.shift) {
                Text t;
                t.add("HOLD SHIFT AND TURN T3 TO MOVE LANE ").num(p_.ps.sel + 1).add(" TO ANOTHER PART");
                p_.say(t.c_str());
                return true;
            }
            const int was = ln.part;
            ln.part = (uint8_t)clampi(ln.part + sg, 0, kParts - 1);
            if (ln.part == was) return true;
            p_.ps.part = ln.part;
            p_.toasts_.flash(p_.ps.sel, p_.clock_.nowMs());
            Text t;
            t.add("LANE ").num(p_.ps.sel + 1).add(" NOW PLAYS ON PART ").add(kPartName[ln.part])
                .add(p_.isSamplerPart(ln.part) ? " (SAMPLER: ITS OWN SAMPLE, NOTES = PITCH)" : " (SYNTH)");
            p_.say(t.c_str());
            return true;
        }
        case B::PatternSel: {
            const int next = p_.tp_.nextPat;
            p_.selectPattern((next >= 0 ? next : p_.tp_.pat) + sg);
            return true;
        }
        default: return false;
    }
}

bool PlayMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case B::PlayedBy: value = p_.lane().part; lo = 0; hi = kParts - 1; return true;
        case B::PatternSel: value = p_.tp_.nextPat >= 0 ? p_.tp_.nextPat : p_.tp_.pat; lo = 0; hi = kPatterns - 1; return true;
        default: return false;
    }
}

// the lanes are on show: the arrows and UP/DOWN pick one, L (already home) stays
bool PlayMode::key(Key k) {
    switch (k) {
        case Key::Lane: p_.setMode(Mode::Play); return true;
        case Key::Up: case Key::Left: p_.selectLane((p_.ps.sel + 9) % kLanes); return true;
        case Key::Down: case Key::Right: p_.selectLane((p_.ps.sel + 1) % kLanes); return true;
        default: return false;
    }
}

}  // namespace app
