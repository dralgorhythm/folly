#include "app/Ui.h"

// MIDI DIN control (#400; the map is midi/ControlMap.h, the table for players docs/MIDI.md). A switcher or controller does what the panel's own
// keys do, through the same paths: PC is a slot LOAD (stops what plays; one undo takes it back), CC69 picks a Ground (playing, it queues for the
// end of this one), PUNCH is the FX desk's knob, a THROW is a latched throw into slot A (the screen shows it; FX + the lane key lets it go too).
// The slot and insert switches are the device's, not the project's: they hold across loads and Grounds until the controller flips them back.
namespace app {

static_assert(midi::ControlMap::kSlots == kCardSlots, "PC reaches every card slot, and only those");

void Ui::midiControl(const midi::Control& c) {
    if (exportSess_.running()) return;   // the whole instrument is busy (as for the keys)
    undo_.begin(clock_.nowMs(), Undo::kRunMidi + ((uint32_t)c.what + 1) * 256 + (uint32_t)c.index * 8192);
    switch (c.what) {
        case midi::Ctl::LoadSlot:
            slot_ = c.index;
            loadNow();   // (no question: nobody is at the panel to answer it, and UNDO goes back)
            return;
        case midi::Ctl::Ground:
            selectPattern(c.index);
            return;
        case midi::Ctl::Punch: {
            int16_t& v = pj_.fx.punch[kPunchAmount];
            undo_.name("PUNCH");
            if (v != c.value) { v = (int16_t)c.value; dirty(); }   // (no toast: a pedal sweeps, and the desk draws the knob)
            return;
        }
        case midi::Ctl::Throw: {
            const uint32_t bit = 1u << c.index;
            const bool was = (throwLatch_[0] | throwHeld_[0]) & bit;
            if (c.value) throwLatch_[0] |= bit;
            else { throwLatch_[0] &= ~bit; throwHeld_[0] &= ~bit; }
            if (was == (c.value != 0)) return;   // (a controller repeats itself: say it once)
            throwSet(c.index, 0, c.value != 0);
            say(c.value ? Toast::ThrownA : Toast::ThrowOff, c.index + 1);
            return;
        }
        case midi::Ctl::SlotOn:
            engine_.slotOn(c.index, c.value != 0);
            say(c.value ? Toast::SendOn : Toast::SendOff, c.index ? "B" : "A");
            return;
        case midi::Ctl::InsertOn:
            engine_.insertOn(c.index, c.value != 0);
            say(c.value ? Toast::InsertOn : Toast::InsertOff, c.index + 1);
            return;
        case midi::Ctl::None: return;
    }
}

}  // namespace app
