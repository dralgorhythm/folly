// A knob's name away from its page: a taught controller's row, the song's changes, UNDO. The words are the page's own
// (tests/app/test_knob_words.cpp holds them together).
#pragma once
#include "app/Fmt.h"
#include "app/Learned.h"
#include "app/Model.h"

namespace app {

struct KnobWords {
    Text knob, page;
};   // "HOLD", "PUMP"; no lane number

// A knob of an engine, effect or World that is not here now goes by its own row.
KnobWords knobWords(const Project& pj, const SongKnob& k);

KnobWords knobWords(const Project& pj, int ground, const KnobRef& r);   // a controller's: MAIN and MORPH too

// What a controller that learned no knob does (docs/MIDI.md): "CC 20, CH 1 throws lane 1 into DELAY ..."
void untaught(const Project& pj, int cc, int channel, Text& out);

const char* colourLabel(const Project& pj, int i);   // the two sends go by what their slot holds

}   // namespace app
