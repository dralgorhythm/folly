// What a knob is called where the player turns it, for everything that names one away from its page: the row of a taught controller, the song's
// changes, UNDO. The words are the page's own: tests/app/test_knob_words.cpp turns every knob there is and holds the two together.
#pragma once
#include "app/Fmt.h"
#include "app/Learned.h"
#include "app/Model.h"

namespace app {

struct KnobWords { Text knob, page; };   // "HOLD", "PUMP". A lane's number is not in them

// A knob of an engine, an effect or a World that is not here now is called by its own row.
KnobWords knobWords(const Project& pj, const SongKnob& k);

KnobWords knobWords(const Project& pj, int ground, const KnobRef& r);   // a controller's: MAIN and MORPH too

// A controller that has learned no knob, and what it does all the same (midi/ControlMap.h, docs/MIDI.md): "CC 20, CH 1 throws lane 1 into DELAY ..."
void untaught(const Project& pj, int cc, int channel, Text& out);

const char* colourLabel(const Project& pj, int i);   // a lane's COLOUR value: its two sends go by what their slot holds

}  // namespace app
