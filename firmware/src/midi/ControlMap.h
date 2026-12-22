#ifndef __MIDI_CONTROL_MAP_H
#define __MIDI_CONTROL_MAP_H

#include "core/Capacity.h"
#include "midi/MidiTypes.h"

// MIDI DIN control (#400; design 12.2, borrow B3 in research/effects-multifx-borrow.md): a pedalboard switcher or a controller drives the
// projects, the Grounds and the effects. A fixed map on every channel, in the constants below; what each does, for players, is docs/MIDI.md.
// The CCs sit in MIDI's undefined ranges (plus 69, the HX snapshot convention), so none is one a lane's notes already answer (1, 64, 120,
// 121, 123). The audio interrupt drains the DIN queue, so it hands these on (Instrument::setControlOut) and the main loop acts on them
// (Ui::midiControl, app/UiMidi.cpp).
namespace midi {

enum class Ctl : uint8_t { None, LoadSlot, Ground, SlotOn, Punch, Throw, InsertOn, ChordKey };

struct Control {
    Ctl what = Ctl::None;
    uint8_t index = 0;   // the card slot, Ground, send slot, lane or (ChordKey) MIDI note
    uint8_t value = 0;   // PUNCH: 0..127; the switches: 0 off, 1 on
};

struct ControlMap {
    static constexpr int kSlots = 30;             // card slots PC reaches (app::kCardSlots)
    static constexpr uint8_t kGroundCC = 69;
    static constexpr uint8_t kSlotCC = 85;        // + send slot
    static constexpr uint8_t kPunchCC = 87;
    static constexpr uint8_t kThrowCC = 20;       // + lane
    static constexpr uint8_t kInsertCC = 102;     // + lane
    static constexpr uint8_t kChordChannel = 16;  // notes on it (1..16) are the band's chord while no lane is on it (app/ChordKeys.h)
    static_assert(kSlotCC + cap::kSendSlots <= kPunchCC, "the slot switches run into PUNCH");
    static_assert(kThrowCC + cap::kLanes <= 32 && kInsertCC + cap::kLanes <= 120, "a lane CC left MIDI's undefined range");

    // Whether `e` is a control message, and which (a note only reaches this queue as a chord key: Instrument::chordNote). Out-of-range values (a PC past the card slots, a CC69 past the Grounds) are not.
    static bool map(const Event& e, Control& out) {
        if (e.type == Type::ProgramChange) {
            if (e.data1 >= kSlots) return false;
            return set(out, Ctl::LoadSlot, e.data1, 0);
        }
        if (e.type == Type::NoteOn) return set(out, Ctl::ChordKey, e.data1, e.data2);
        if (e.type != Type::ControlChange) return false;
        const uint8_t cc = e.data1, v = e.data2;
        const uint8_t on = v >= 64 ? 1 : 0;
        if (cc == kGroundCC) return v < cap::kGrounds && set(out, Ctl::Ground, v, 0);
        if (cc >= kSlotCC && cc < kSlotCC + cap::kSendSlots) return set(out, Ctl::SlotOn, (uint8_t)(cc - kSlotCC), on);
        if (cc == kPunchCC) return set(out, Ctl::Punch, 0, v);
        if (cc >= kThrowCC && cc < kThrowCC + cap::kLanes) return set(out, Ctl::Throw, (uint8_t)(cc - kThrowCC), on);
        if (cc >= kInsertCC && cc < kInsertCC + cap::kLanes) return set(out, Ctl::InsertOn, (uint8_t)(cc - kInsertCC), on);
        return false;
    }
    // Whether `e` belongs to the map at all (the audio interrupt's test, kept small: it runs from ITCM). A PC or a CC69 out of range is
    // the map's too, and map() then drops it: nothing else in the instrument answers a PC or those CCs.
    static bool is(const Event& e) {
        if (e.type == Type::ProgramChange) return true;
        if (e.type != Type::ControlChange) return false;
        const uint8_t cc = e.data1;
        return cc == kGroundCC || (cc >= kSlotCC && cc <= kPunchCC) || (uint8_t)(cc - kThrowCC) < cap::kLanes || (uint8_t)(cc - kInsertCC) < cap::kLanes;
    }

   private:
    static bool set(Control& out, Ctl what, uint8_t index, uint8_t value) {
        out.what = what;
        out.index = index;
        out.value = value;
        return true;
    }
};

}  // namespace midi

#endif
