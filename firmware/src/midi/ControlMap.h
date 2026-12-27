#ifndef __MIDI_CONTROL_MAP_H
#define __MIDI_CONTROL_MAP_H

#include "core/Capacity.h"
#include "midi/MidiTypes.h"

// MIDI DIN control (#400; design 12.2): a pedalboard switcher or a controller drives the
// projects, the Grounds and the effects. A fixed map on every channel, in the constants below; what each does, for players, is docs/MIDI.md.
// The CCs sit in MIDI's undefined ranges (plus 69, the HX snapshot convention), so none is one a lane's notes already answer (1, 64, 120,
// 121, 123). The audio interrupt drains the DIN queue, so it hands these on (Instrument::setControlOut) and the main loop acts on them
// (Ui::midiControl, app/UiMidi.cpp).
namespace midi {

enum class Ctl : uint8_t { None, LoadSlot, Ground, SlotOn, Punch, Throw, InsertOn, ChordKey, Knob, Morph };

struct Control {
    Ctl what = Ctl::None;
    uint8_t index = 0;   // the card slot, Ground, send slot, lane or (ChordKey) MIDI note; Knob: a learned one (app/Learned.h), its place in the list
    uint8_t value = 0;   // PUNCH, MORPH: 0..127; the switches: 0 off, 1 on
    uint8_t slot = 0;    // THROW: the send slot
};

struct ControlMap {
    static constexpr int kSlots = 30;             // card slots PC reaches (app::kCardSlots)
    static constexpr uint8_t kGroundCC = 69;
    static constexpr uint8_t kSlotCC = 85;        // + send slot
    static constexpr uint8_t kPunchCC = 87;
    static constexpr uint8_t kMorphCC = 89;
    static constexpr uint8_t kThrowCC = 20;       // + lane, into slot A; + 32 too, into slot B
    static constexpr uint8_t kThrowB = 32;
    static constexpr uint8_t kInsertCC = 102;     // + lane
    static_assert(kSlotCC + cap::kSendSlots <= kPunchCC, "the slot switches run into PUNCH");
    static_assert(kThrowCC + cap::kLanes <= 32 && kInsertCC + cap::kLanes <= 120, "a lane CC left MIDI's undefined range");
    static_assert(cap::kSendSlots == 2 && kThrowCC + kThrowB + cap::kLanes <= 64, "a slot B throw ran into the pedals");   // count-ok: A and B; CC64 is sustain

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
        if (cc == kMorphCC) return set(out, Ctl::Morph, 0, v);
        if (const uint8_t lane = (uint8_t)((cc & ~kThrowB) - kThrowCC); lane < cap::kLanes && cc < 2 * kThrowB) {   // count-ok: slot A's range, then slot B's
            out.slot = cc >= kThrowB ? 1 : 0;
            return set(out, Ctl::Throw, lane, on);
        }
        if (cc >= kInsertCC && cc < kInsertCC + cap::kLanes) return set(out, Ctl::InsertOn, (uint8_t)(cc - kInsertCC), on);
        return false;
    }
    // Whether `e` is the main loop's (the audio interrupt's test, kept small: it runs from ITCM): a PC, and every CC a lane's notes don't answer
    // themselves (1 the wheel, 64 the pedal, 120 and on the channel modes). The map's own and the learned ones are among them; the loop drops the rest.
    static bool is(const Event& e) {
        if (e.type == Type::ProgramChange) return true;
        return e.type == Type::ControlChange && e.data1 != 1 && e.data1 != 64 && e.data1 < 120;   // count-ok: MIDI's CC numbers
    }

    // A fader of 14 bits sends two controllers, the coarse half's number and 32 over it: the coarse one of a fine one, or -2. And the ones that only name what another sets
    static constexpr int halfOf(int cc) { return cc >= 32 && cc < 64 ? cc - 32 : -2; }   // count-ok: MIDI's
    static constexpr bool names(int cc) { return cc >= 96 && cc <= 101; }                // count-ok: MIDI's NRPN, RPN and their steps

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
