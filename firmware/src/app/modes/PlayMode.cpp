#include "app/modes/PlayMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"

namespace app {

void PlayMode::bindings(Bind b[8]) const {
    setBind(b, 0, BD::Tempo); setBind(b, 1, BD::Swing); setBind(b, 2, PlayedBy); setBind(b, 3, PatternSel);
    setBind(b, 4, B::Root); setBind(b, 5, BD::LaneLevel); setBind(b, 6, B::Length); setBind(b, 7, B::Hits);
}

bool PlayMode::describe(const Bind& bd, int, Cell& c) const {
    const Lane& ln = p_.lane();
    const bool smp = p_.isSamplerPart(soundOf(ln));
    switch (bd.id) {
        case PlayedBy:
            c.label.add("PLAYED BY");
            c.value.add(kPartName[ln.part]).add(smp ? " SAMPLE" : " SYNTH");
            c.col = kPartHex[soundOf(ln)];
            c.tag.add("SHIFT");
            c.costTag = true;
            return true;
        case PatternSel:
            c.label.add("PATTERN");
            c.value.ch('P').num(p_.transport().pat + 1);
            if (p_.transport().nextPat >= 0) c.value.add(" " GLYPH_NEXT "P").num(p_.transport().nextPat + 1);   // ▸
            return true;
        default: return false;
    }
}

bool PlayMode::apply(const Bind& bd, int d) {
    Lane& ln = p_.lane();
    const int sg = signOf(d);
    switch (bd.id) {
        case PlayedBy: {
            if (!p_.ps.shift) {
                Text t;
                t.add("HOLD SHIFT AND TURN T3 TO MOVE LANE ").num(p_.ps.sel + 1).add(" TO ANOTHER PART");
                p_.say(t.c_str());
                return true;
            }
            const int was = ln.part;
            ln.part = (uint8_t)clampi(ln.part + sg, 0, kSounds - 1);
            if (ln.part == was) return true;
            p_.ps.part = ln.part;
            p_.toasts().flash(p_.ps.sel, p_.clock().nowMs());
            Text t;
            t.add("LANE ").num(p_.ps.sel + 1).add(" NOW PLAYS ON PART ").add(kPartName[ln.part])
                .add(p_.isSamplerPart(soundOf(ln)) ? " (SAMPLER: ITS OWN SAMPLE, NOTES = PITCH)" : " (SYNTH)");
            p_.say(t.c_str());
            return true;
        }
        case PatternSel: {
            const int next = p_.transport().nextPat;
            p_.selectPattern((next >= 0 ? next : p_.transport().pat) + sg);
            return true;
        }
        default: return false;
    }
}

bool PlayMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case PlayedBy: value = p_.lane().part; lo = 0; hi = kSounds - 1; return true;
        case PatternSel: value = p_.transport().nextPat >= 0 ? p_.transport().nextPat : p_.transport().pat; lo = 0; hi = kPatterns - 1; return true;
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
