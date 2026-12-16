#include "app/modes/ProjectMode.h"

#include "app/MidiMap.h"
#include "app/Ui.h"

namespace app {

void ProjectMode::bindings(Bind b[8]) const {
    auto set = [&](int i, B id) { b[i].id = id; };
    if (sub_ == 1) { set(0, B::MidiLane); set(1, B::MidiCh); set(2, B::MidiNote); set(3, B::MidiShared); return; }
    if (sub_ == 2) { set(4, B::ExportSong); set(5, B::ExportKindB); return; }
    set(0, B::KeyB); set(1, B::ScaleB); set(2, B::Tempo); set(3, B::Swing); set(4, B::CardSlot);
}

bool ProjectMode::describe(const Bind& bd, int, Cell& c) {
    const Project& pj = ui_.pj_;
    switch (bd.id) {
        case B::ExportSong: c.label.add("SONG"); c.value.add("SONG ").num(ui_.exportSess_.song() + 1); return true;
        case B::ExportKindB: { static const char* const kKinds[kExportKinds] = {"SONG WAV", "STEMS", "MIDI FILE"}; c.label.add("EXPORT"); c.value.add(kKinds[ui_.exportSess_.kind()]); return true; }
        case B::KeyB: c.label.add("KEY"); c.value.add(kNoteNames[pj.key]); return true;
        case B::ScaleB: c.label.add("SCALE"); c.value.add(kScales[pj.scale].name); return true;
        case B::CardSlot: {
            SlotInfo si;
            if (ui_.slot_ < 0) {
                c.label.add("FACTORY");
                c.value.ch('F').num(ui_.slot_ + kFactoryProjects + 1);
                return true;
            }
            c.label.add("CARD SLOT");
            c.value.num(ui_.slot_ + 1);
            if (!ui_.cardSlots_.info(ui_.slot_, si)) c.value.add(" EMPTY");
            return true;
        }
        case B::MidiLane:
            c.label.add("LANE"); c.value.add("LANE ").num(midiLane_ + 1); c.col = kPartHex[ui_.pattern().lanes[midiLane_].part];
            return true;
        case B::MidiCh: {
            const int ch = pj.midi[midiLane_].ch;
            c.label.add("MIDI CH");
            if (ch) c.value.add("CH ").num(ch); else c.value.add("OFF");
            return true;
        }
        case B::MidiNote: {
            // what the note is for: on a shared channel the lane's own note; alone, a sampler lane's untransposed note; a synth lane
            // alone on its channel plays every note, so it has none
            const LaneMidi& m = pj.midi[midiLane_];
            const bool shared = m.ch && lanesOnChannel(pj, m.ch) > 1, smp = ui_.isSamplerPart(ui_.pattern().lanes[midiLane_].part);
            // (a synth lane alone keeps its note for when it shares the channel)
            c.label.add(smp && !shared ? "BASE NOTE" : "TRIG NOTE");
            c.value.num(m.note).ch(' ');
            noteName(c.value, m.note);
            c.dis = !m.ch;
            return true;
        }
        case B::MidiShared: {
            const int ch = pj.midi[midiLane_].ch, n = ch ? lanesOnChannel(pj, ch) : 0;
            c.label.add("ON CHANNEL");
            if (!ch) c.value.add("\xE2\x80\x93");
            else if (n == 1) c.value.add("ALONE");
            else c.value.num(n).add(" LANES");
            c.ro = true;
            return true;
        }
        default: return false;
    }
}

bool ProjectMode::apply(const Bind& bd, int d) {
    Project& pj = ui_.pj_;
    const int sg = signOf(d);
    switch (bd.id) {
        case B::KeyB: pj.key = (uint8_t)mod(pj.key + sg, 12); return true;
        case B::ScaleB: pj.scale = (uint8_t)clampi(pj.scale + sg, 0, kScaleCount - 1); return true;
        case B::CardSlot: ui_.slot_ = clampi(ui_.slot_ + sg, -kFactoryProjects, kCardSlots - 1); return true;
        case B::ExportSong: ui_.exportSess_.setSong(clampi(ui_.exportSess_.song() + sg, 0, kSongs - 1)); return true;
        case B::ExportKindB: ui_.exportSess_.setKind(clampi(ui_.exportSess_.kind() + sg, 0, kExportKinds - 1)); return true;
        case B::MidiLane: midiLane_ = clampi(midiLane_ + sg, 0, kLanes - 1); return true;
        case B::MidiCh: pj.midi[midiLane_].ch = (uint8_t)clampi(pj.midi[midiLane_].ch + sg, 0, 16); return true;
        case B::MidiNote: pj.midi[midiLane_].note = (uint8_t)clampi(pj.midi[midiLane_].note + d, 0, 127); return true;
        default: return false;
    }
}

bool ProjectMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Project& pj = ui_.pj_;
    switch (bd.id) {
        case B::ExportSong: value = ui_.exportSess_.song(); lo = 0; hi = kSongs - 1; return true;
        case B::ExportKindB: value = ui_.exportSess_.kind(); lo = 0; hi = kExportKinds - 1; return true;
        case B::KeyB: value = pj.key; lo = 0; hi = 11; return true;
        case B::ScaleB: value = pj.scale; lo = 0; hi = kScaleCount - 1; return true;
        case B::CardSlot: value = ui_.slot_; lo = -kFactoryProjects; hi = kCardSlots - 1; return true;
        case B::MidiLane: value = midiLane_; lo = 0; hi = kLanes - 1; return true;
        case B::MidiCh: value = pj.midi[midiLane_].ch; lo = 0; hi = 16; return true;
        case B::MidiNote: value = pj.midi[midiLane_].note; lo = 0; hi = 127; return true;
        default: return false;
    }
}

bool ProjectMode::key(Key k) {
    switch (k) {
        case Key::Info: cycleView(); return true;
        case Key::Up: case Key::Down: {   // the list: the lane in the MIDI view, else the card's slots
            const int dir = k == Key::Up ? -1 : 1;
            if (sub_ == 1) midiLane_ = clampi(midiLane_ + dir, 0, kLanes - 1);
            else ui_.slot_ = clampi(ui_.slot_ + dir, -kFactoryProjects, kCardSlots - 1);
            ui_.dirty();
            return true;
        }
        case Key::Ok:
            if (sub_ == 2) { ui_.exportSong(); return true; }
            if (sub_ == 1) { ui_.say("LOAD AND SAVE ARE IN PROJECT 1/3: PRESS INFO"); return true; }   // the MIDI view
            if (ui_.shift_) ui_.saveSlot(); else ui_.loadSlot();
            ui_.dirty();
            return true;
        case Key::Clear: if (ui_.shift_) return false; ui_.deleteSlot(); return true;   // (SHIFT + CLEAR is the undo: the same everywhere)
        default: return false;
    }
}

void ProjectMode::cycleView() {
    static const char* const kViews[3] = {"PROJECT 1/3: KEY AND CARD", "PROJECT 2/3: MIDI", "PROJECT 3/3: EXPORT"};
    sub_ = (sub_ + 1) % 3;
    ui_.say(kViews[sub_]);
}

}  // namespace app
