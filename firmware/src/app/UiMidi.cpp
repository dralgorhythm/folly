#include "app/Ui.h"

// MIDI DIN control (#400; the map is midi/ControlMap.h, the table for players docs/MIDI.md). A switcher or controller does what the panel's own
// keys do, through the same paths: PC is a slot LOAD (stops what plays; one undo takes it back), CC69 picks a Ground (playing, it queues for the
// end of this one), PUNCH is the FX desk's knob, a THROW is a latched throw into slot A (the screen shows it; FX + the lane key lets it go too).
// The slot and insert switches are the device's, not the project's: they hold across loads and Grounds until the controller flips them back.
namespace app {

static_assert(midi::ControlMap::kSlots == kCardSlots, "PC reaches every card slot, and only those");

void Ui::midiControl(const midi::Control& c) {
    if (exportSess_.running()) return;   // the whole instrument is busy (as for the keys)
    if (c.what == midi::Ctl::ChordKey) {   // (chordKeys plays it, once the chord's keys are down)
        chordKeys_.strike(c.index, clock_.nowMs());
        if (infoDown_) infoUsed_ = true;
        return;
    }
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
            const bool was = (throws_.latch[0] | throws_.held[0]) & bit;
            if (c.value) throws_.latch[0] |= bit;
            else { throws_.latch[0] &= ~bit; throws_.held[0] &= ~bit; }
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
        case midi::Ctl::ChordKey: case midi::Ctl::None: return;
    }
}

void Ui::chordKeys(const NoteSet& down) {
    const ChordKeys::Say s = chordKeys_.poll(down, clock_.nowMs(), tp_.playing != 0, tp_.gstep);
    if (s == ChordKeys::Say::None || exportSess_.running()) return;
    const FoundChord c = chordOf(chordKeys_.chord(), pj_.key, pj_.scale);
    if (!c.ok() || c.degree > lim::kChordDegree.hi) { if (s != ChordKeys::Say::Hold) say(Toast::NoChordInKey); return; }
    if (s != ChordKeys::Say::Hold) undo_.begin(clock_.nowMs());   // (a chord is a gesture; held on, it is still that one)
    playChord(c.degree, c.borrow, s == ChordKeys::Say::Hold);
}

}  // namespace app
