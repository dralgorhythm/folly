#include "app/modes/RowMode.h"

#include "app/Panel.h"
#include "app/Row.h"

namespace app {

int RowMode::cursor() const {
    const int n = p_.project().rowLen;
    return n == 0 ? 0 : cursor_ < n ? cursor_ : n - 1;
}

void RowMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    setBind(b, 0, SlotGround);
    setBind(b, 1, SlotTimes);
    setBind(b, 2, RowLoop);
}

bool RowMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    const RowSlot& s = pj.row[cursor()];
    const bool none = !pj.rowLen;   // an empty row: the slot's knobs are greyed and say why when turned
    switch (bd.id) {
        case SlotGround:
            c.label.add("GROUND");
            if (none) { c.value.add("-"); c.dis = true; c.why = Toast::NoSlotYet; }
            else c.value.ch('G').num(s.ground + 1);
            return true;
        case SlotTimes:
            c.label.add("TIMES");
            if (none) { c.value.add("-"); c.dis = true; c.why = Toast::NoSlotYet; }
            else c.value.ch('x').num(s.times);
            return true;
        case RowLoop: c.label.add("LOOP"); c.value.add(pj.rowLoop ? "ON" : "OFF"); return true;
        default: return false;
    }
}

bool RowMode::apply(const Bind& bd, int d) {
    Project& pj = p_.project();
    RowSlot& s = pj.row[cursor()];
    if (!pj.rowLen && bd.id != RowLoop) return bd.id == SlotGround || bd.id == SlotTimes;   // (greyed: Ui has said why)
    switch (bd.id) {   // (one byte each: the sequencer reads whichever value is there at the wrap)
        case SlotGround: s.ground = (uint8_t)clampi(s.ground + d, 0, kGrounds - 1); break;
        case SlotTimes: s.times = (uint8_t)clampi(s.times + d, lim::kRowTimes.lo, lim::kRowTimes.hi); break;
        case RowLoop: pj.rowLoop = d > 0 ? 1 : 0; break;
        default: return false;
    }
    p_.dirty();
    return true;
}

bool RowMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Project& pj = p_.project();
    const RowSlot& s = pj.row[cursor()];
    switch (bd.id) {
        case SlotGround: value = s.ground; lo = 0; hi = kGrounds - 1; return true;
        case SlotTimes: value = s.times; lo = lim::kRowTimes.lo; hi = lim::kRowTimes.hi; return true;
        case RowLoop: value = pj.rowLoop; lo = 0; hi = 1; return true;
        default: return false;
    }
}

// A slot goes in at `at`, under a hold: the sequencer's cursor reads the row at its step lines.
bool RowMode::insert(int at, int ground, int times) {
    Project& pj = p_.project();
    const AudioHold hold(p_.engine());
    if (!rowSlotInsert(pj, at, ground)) return false;
    pj.row[at].times = (uint8_t)times;
    if (pj.rowLen == 1) p_.exportSession().setSong(kRowSong);   // the first slot: EXPORT makes the song now (design 13.1)
    return true;
}

void RowMode::writeGround(int ground) {
    Project& pj = p_.project();
    ground = clampi(ground, 0, kGrounds - 1);
    if (cursor_ >= pj.rowLen) {   // past the end (or an empty row): typing adds a slot
        if (!insert(pj.rowLen, ground, 1)) { p_.say(Toast::RowFull); return; }
        cursor_ = pj.rowLen;
    } else {
        pj.row[cursor_].ground = (uint8_t)ground;
        ++cursor_;
    }
    p_.dirty();
}

bool RowMode::key(Key k) {
    Project& pj = p_.project();
    const int n = pj.rowLen, at = cursor();
    switch (k) {
        case Key::Up: case Key::Down:   // + and −: the slot (the list pattern, design 11.2)
            if (!n) return true;
            cursor_ = (uint8_t)clampi(at + (k == Key::Down ? 1 : -1), 0, n - 1);
            p_.dirty();
            return true;
        case Key::Ok:   // a copy of the slot, after it; an empty row starts with the Ground on show
            if (!insert(n ? at + 1 : 0, n ? pj.row[at].ground : p_.transport().pat, n ? pj.row[at].times : 1)) { p_.say(Toast::RowFull); return true; }
            cursor_ = (uint8_t)(n ? at + 1 : 0);
            p_.say(Toast::SlotAdded, cursor_ + 1);
            return true;
        case Key::Clear:
            if (!n) return true;
            {
                Str<24> what;
                what.add("SLOT ").num(at + 1).add(" REMOVED");
                p_.undoing().name(what.c_str(), true);   // (the song is the whole project's: UNDO brings the slot and its changes back)
                const AudioHold hold(p_.engine());
                rowSlotRemove(pj, at);
            }
            cursor_ = (uint8_t)(at < pj.rowLen ? at : pj.rowLen ? pj.rowLen - 1 : 0);
            p_.say(Toast::SlotRemoved, at + 1);
            return true;
        default: return false;
    }
}

}  // namespace app
