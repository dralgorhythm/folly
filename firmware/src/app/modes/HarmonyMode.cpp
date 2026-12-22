#include "app/modes/HarmonyMode.h"

#include "app/Panel.h"

namespace app {

void HarmonyMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    static constexpr BD kRows[] = {BD::Key, BD::Scale, BD::ProgStack, BD::ProgSpread, BD::ProgRate, BD::ProgLength, BD::ProgWander, BD::ProgAdvance};
    for (int i = 0; i < (int)(sizeof(kRows) / sizeof(kRows[0])); ++i) setBind(b, i, kRows[i]);
}

int HarmonyMode::slot() const {
    const int len = clampi(p_.pattern().prog.length, 1, cap::kChordSlots);
    return slot_ < len ? slot_ : len - 1;
}

void HarmonyMode::writeSlot(int degree, bool borrow) {
    Progression& pg = p_.pattern().prog;
    const int len = clampi(pg.length, 1, cap::kChordSlots), s = slot();
    pg.slots[s].degree = (uint8_t)clampi(degree, lim::kChordDegree.lo, lim::kChordDegree.hi);
    pg.slots[s].flags = (uint8_t)(borrow ? pg.slots[s].flags | kSlotBorrow : pg.slots[s].flags & ~kSlotBorrow);
    slot_ = (uint8_t)((s + 1) % len);
    p_.dirty();
}

void HarmonyMode::setFace(int f) {
    face_ = (uint8_t)(f == LIST ? LIST : HARMONY);
    p_.dirty();
}

bool HarmonyMode::key(Key k) {
    Progression& pg = p_.pattern().prog;
    const int len = clampi(pg.length, 1, cap::kChordSlots);
    switch (k) {
        case Key::Left: case Key::Right:   // SHIFT + an arrow: the slot cursor (the arrows alone are the faces)
            if (!p_.ps.shift) return false;
            slot_ = (uint8_t)((slot() + (k == Key::Right ? 1 : len - 1)) % len);
            p_.dirty();
            return true;
        case Key::Up: case Key::Down: {   // + and −: the slot's degree, I..VII round
            ChordSlot& s = pg.slots[slot()];
            const int n = lim::kChordDegree.hi + 1;
            s.degree = (uint8_t)mod(s.degree + (k == Key::Up ? 1 : -1), n);
            if (p_.transport().playing && p_.transport().chordSlot == slot()) {   // (its panel shows the chord that sounds until the next one)
                const Project& pj = p_.project();
                const int scale = s.flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale;
                int iv[kMaxChordNotes];
                Str<12> name;
                chordName(name, degreeNote(pj.key, scale, s.degree), chordType(iv, diatonicChord(scale, s.degree, kTriad + pg.stack, iv)));
                p_.say(Toast::SlotIsNow, name.c_str(), slot() + 1);
            }
            p_.dirty();
            return true;
        }
        case Key::Ok:
            pg.slots[slot()].flags ^= kSlotBorrow;
            p_.say(pg.slots[slot()].flags & kSlotBorrow ? Toast::Borrowed : Toast::InKey);
            return true;
        default: return false;
    }
}

}  // namespace app
