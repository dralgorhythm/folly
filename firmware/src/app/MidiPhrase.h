#pragma once
// A phrase from a Standard MIDI File, read into the PhraseBank at start-up, never while playing:
// - the first track with notes; its first four bars, on a 4/4 sixteenth grid;
// - one note a step: the highest, or a bass's lowest; off the grid it keeps its timing as micro;
// - whole bars to the last note's end; the gate from the note's length (at most lim::kGate);
// - a lead's pitches as degrees of the project's key and scale, a bass's, chord's or arp's as chord tones of the key's
// I triad, from the tonic at or below the first note;
// - a chord part (KIND CHORD, or no KIND and most hits are three notes or more) gives its rhythm and one chord a bar
// (app/ChordKeys.h chordOf);
// - a drum file (channel 10, or KIND a drum) splits by General MIDI note into kick, snare, hat and perc.
// No file system: the fuzzer runs it.
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/Roles.h"

namespace app {

constexpr int kMidiPhrasesMax = 4;   // a drum file's

struct MidiPhraseOpts {
    Role kind = Role::None;   // None: a drum split if the notes are on channel 10, else a lead or a chord part
    int key = 0, scale = 0;   // the project's
    uint16_t id = 0;   // a split's next ones count up from it
    const char* name = "";   // cut to kPhraseName - 1; a split adds " K", " S", " H" or " P"
};

void midiPhrasesInit();   // the board must call it at start-up, before the heap is sealed
// Into `out` (room for kMidiPhrasesMax), sanitized. 0: unreadable, or no notes in its first four bars. `chords`: the
// first phrase's, length 0 if it is not a chord part.
int midiPhrases(const uint8_t* data, size_t n, const MidiPhraseOpts& o, Phrase* out, PhraseChords* chords = nullptr);

}   // namespace app
