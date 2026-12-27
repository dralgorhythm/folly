#ifndef __MIDI_CONTROL_MAP_H
#define __MIDI_CONTROL_MAP_H

#include "core/Capacity.h"
#include "midi/MidiTypes.h"

// MIDI DIN control: a fixed map on every channel (for players: docs/MIDI.md). The CCs sit in MIDI's undefined ranges (plus 69, the HX snapshot
// convention), so none collides with one a lane's notes answer (1, 64, 120, 121, 123).
// The audio interrupt drains the DIN queue and hands these on; the main loop acts on them (Ui::midiControl).
namespace midi {

enum class Ctl : uint8_t { None, LoadSlot, Ground, SlotOn, Punch, Throw, InsertOn, ChordKey, Knob, Morph };

struct Control {
    Ctl what = Ctl::None;
    uint8_t index = 0;   // card slot, Ground, send slot, lane or (ChordKey) MIDI note; Knob: the place in the learned list (app/Learned.h)
    uint8_t value = 0;   // PUNCH, MORPH: 0..127; the switches: 0 off, 1 on
    uint8_t slot = 0;    // THROW: the send slot
};

struct ControlMap {
    static constexpr int kSlots = 30;             // card slots PC reaches (app::kCardSlots)
    static constexpr uint8_t kGroundCC = 69;
    static constexpr uint8_t kSlotCC = 85;        // + send slot
    static constexpr uint8_t kPunchCC = 87;
    static constexpr uint8_t kMorphCC = 89;
    static constexpr uint8_t kThrowCC = 20;       // + lane, into slot A; + kThrowB too, into slot B
    static constexpr uint8_t kThrowB = 32;
    static constexpr uint8_t kInsertCC = 102;     // + lane
    static_assert(kSlotCC + cap::kSendSlots <= kPunchCC, "the slot switches run into PUNCH");
    static_assert(kThrowCC + cap::kLanes <= 32 && kInsertCC + cap::kLanes <= 120, "a lane CC left MIDI's undefined range");
    static_assert(cap::kSendSlots == 2 && kThrowCC + kThrowB + cap::kLanes <= 64, "a slot B throw ran into the pedals");   // count-ok: A and B; CC64 is sustain

    // Whether `e` is a control message, and which. False for a value out of range. A note only reaches this queue as a chord key (Instrument::chordNote).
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
    // Whether `e` is the main loop's: a PC, and every CC a lane's notes don't answer (1 the wheel, 64 the pedal, 120 up the channel modes).
    // Runs in the audio interrupt from ITCM: keep it small. The loop drops what nobody maps.
    static bool is(const Event& e) {
        if (e.type == Type::ProgramChange) return true;
        return e.type == Type::ControlChange && e.data1 != 1 && e.data1 != 64 && e.data1 < 120;   // count-ok: MIDI's CC numbers
    }

    // A 14-bit fader sends two CCs, the coarse half and 32 over it: a fine one's coarse CC, or -2.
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
