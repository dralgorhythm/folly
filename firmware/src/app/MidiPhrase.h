#pragma once
// A phrase from a Standard MIDI File (issue F05 #311; design section 15, T38): the card's /PHRASES folder holds plain .mid files, read at
// start-up into the PhraseBank, never while playing. The rules, simple on purpose (trim the file in a DAW first):
//   - the first track with notes; its first four bars (cap::kPhraseSteps 16ths); a 4/4 sixteenth grid from the file's division;
//   - one note a step: the highest for a lead, chord or arp, the lowest for a bass; off the grid it keeps its timing as micro (24 ticks a step);
//   - the length: whole bars to the last note's end; a gate from the note's length (32nds of a step, at most lim::kGate);
//   - pitches as the phrase KIND plays them (app/Roles.h): a lead's as degrees of the project's key and scale (the nearest scale note), from
//     the tonic at or below the first note; a bass's, chord's or arp's as chord tones of the key's I triad (the nearest), the same way;
//   - a chord part (KIND CHORD, or no KIND and most of its hits are three notes or more) gives its rhythm, every hit the Ground's chord, and
//     its chords: one a bar (where a bar has two, the first), up to cap::kPhraseChords bars, read as chords of the key (app/ChordKeys.h chordOf);
//   - a drum file (notes on channel 10, or KIND a drum) splits by General MIDI note into a kick, snare, hat and perc phrase (those it has).
// Bytes in, phrases out: no file system, so the fuzzer runs it as it is (tests/fuzz/fuzz_midi.cpp).
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/PhraseChords.h"
#include "app/Roles.h"

namespace app {

constexpr int kMidiPhrasesMax = 4;   // the most one file gives: a drum file's kick, snare, hat and perc

struct MidiPhraseOpts {
    Role kind = Role::None;   // a phrase KIND; NONE: a drum split if the notes are on channel 10, else a lead
    int key = 0, scale = 0;   // the project's (pj.key, pj.scale): what a melodic phrase's degrees are of
    uint16_t id = 0;          // the first phrase's id; a split's next ones count up from it
    const char* name = "";    // the phrase's name (upper-cased, cut to kPhraseName - 1); a split adds " K", " S", " H" or " P"
};

// The phrases in `data` (`n` bytes) into `out` (room for kMidiPhrasesMax), each sanitized: how many, 0 for a file it cannot read or one
// with no notes in its first four bars.
void midiPhrasesInit();   // takes its memory: at start-up on the board, whose heap is sealed after it (else at first use)
// `chords`: the first phrase's, length 0 if it is not a chord part.
int midiPhrases(const uint8_t* data, size_t n, const MidiPhraseOpts& o, Phrase* out, PhraseChords* chords = nullptr);

}  // namespace app
