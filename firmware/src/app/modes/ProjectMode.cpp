#include "app/modes/ProjectMode.h"

#include "app/Fmt.h"
#include "app/MidiMap.h"
#include "app/Panel.h"

namespace app {

void ProjectMode::bindings(Bind b[8]) const {
    auto set = [&](int i, auto id, int arg = 0) { b[i] = Bind::of(id, arg); };
    if (sub_ == 1) { set(0, B::MidiLane); set(1, BD::MidiCh); set(2, BD::MidiNote); set(3, B::MidiShared); return; }
    if (sub_ == 2) { set(4, B::ExportSong); set(5, B::ExportKindB); return; }
    set(0, BD::Key); set(1, BD::Scale); set(2, BD::Tempo); set(3, BD::Swing); set(4, B::CardSlot);
}

bool ProjectMode::describe(const Bind& bd, int, Cell& c) {
    const Project& pj = p_.pj_;
    switch (bd.id) {
        case B::ExportSong: c.label.add("SONG"); c.value.add("SONG ").num(p_.exportSess_.song() + 1); return true;
        case B::ExportKindB: { static const char* const kKinds[kExportKinds] = {"SONG WAV", "STEMS", "MIDI FILE"}; c.label.add("EXPORT"); c.value.add(kKinds[p_.exportSess_.kind()]); return true; }
        case B::CardSlot: {
            SlotInfo si;
            if (p_.slot_ < 0) {
                c.label.add("FACTORY");
                c.value.ch('F').num(p_.slot_ + kFactoryProjects + 1);
                return true;
            }
            c.label.add("CARD SLOT");
            c.value.num(p_.slot_ + 1);
            if (!p_.cardSlots_.info(p_.slot_, si)) c.value.add(" EMPTY");
            return true;
        }
        case B::MidiLane:
            c.label.add("LANE"); c.value.add("LANE ").num(midiLane_ + 1); c.col = kPartHex[p_.pattern().lanes[midiLane_].part];
            return true;
        case B::MidiShared: {
            const int ch = pj.midi[midiLane_].ch, n = ch ? lanesOnChannel(pj, ch) : 0;
            c.label.add("ON CHANNEL");
            if (!ch) c.value.add(GLYPH_ENDASH);
            else if (n == 1) c.value.add("ALONE");
            else c.value.num(n).add(" LANES");
            c.ro = true;
            return true;
        }
        default: return false;
    }
}

bool ProjectMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case B::CardSlot: p_.slot_ = clampi(p_.slot_ + sg, -kFactoryProjects, kCardSlots - 1); return true;
        case B::ExportSong: p_.exportSess_.setSong(clampi(p_.exportSess_.song() + sg, 0, kSongs - 1)); return true;
        case B::ExportKindB: p_.exportSess_.setKind(clampi(p_.exportSess_.kind() + sg, 0, kExportKinds - 1)); return true;
        case B::MidiLane: midiLane_ = clampi(midiLane_ + sg, 0, kLanes - 1); return true;
        default: return false;
    }
}

bool ProjectMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case B::ExportSong: value = p_.exportSess_.song(); lo = 0; hi = kSongs - 1; return true;
        case B::ExportKindB: value = p_.exportSess_.kind(); lo = 0; hi = kExportKinds - 1; return true;
        case B::CardSlot: value = p_.slot_; lo = -kFactoryProjects; hi = kCardSlots - 1; return true;
        case B::MidiLane: value = midiLane_; lo = 0; hi = kLanes - 1; return true;
        default: return false;
    }
}

bool ProjectMode::key(Key k) {
    switch (k) {
        case Key::Info: cycleView(); return true;
        case Key::Up: case Key::Down: {   // the list: the lane in the MIDI view, else the card's slots
            const int dir = k == Key::Up ? -1 : 1;
            if (sub_ == 1) midiLane_ = clampi(midiLane_ + dir, 0, kLanes - 1);
            else p_.slot_ = clampi(p_.slot_ + dir, -kFactoryProjects, kCardSlots - 1);
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (sub_ == 2) { p_.exportSong(); return true; }
            if (sub_ == 1) { p_.say("LOAD AND SAVE ARE IN PROJECT 1/3: PRESS INFO"); return true; }   // the MIDI view
            if (p_.ps.shift) p_.saveSlot(); else p_.loadSlot();
            p_.dirty();
            return true;
        case Key::Clear: if (p_.ps.shift) return false; p_.deleteSlot(); return true;   // (SHIFT + CLEAR is the undo: the same everywhere)
        default: return false;
    }
}

void ProjectMode::cycleView() {
    static const char* const kViews[3] = {"PROJECT 1/3: KEY AND CARD", "PROJECT 2/3: MIDI", "PROJECT 3/3: EXPORT"};
    sub_ = (sub_ + 1) % 3;
    p_.say(kViews[sub_]);
}

}  // namespace app
