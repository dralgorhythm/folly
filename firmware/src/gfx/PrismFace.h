#ifndef __GFX_PRISMFACE_H
#define __GFX_PRISMFACE_H

#include <stdint.h>

#include "engines/Engine.h"
#include "gfx/Canvas.h"
#include "gfx/Moves.h"

namespace audio { class WaveBanks; }

namespace gfx {

// The play faces of PRISM's pages: each draws what its knobs do to the sound. The waves are the engine's own (a short render of the patch), so a
// picture can't drift from what plays; the filters, envelopes and LFO are drawn from the formulas engines/Prism.cpp compiles.
struct PrismFaceIn {
    const int16_t* v;                 // the patch as it plays: engines::prism::kParams values, an open step's locks over them
    int cutoff;                       // CUTOFF as it is set: `v` has it where a take, LISTEN or a pedal has it now
    uint32_t clockMs;                 // the lane's own clock: where an LFO that runs free is
    const audio::WaveBanks* banks;    // the card's wavetable banks, or null (WAVETABLE then draws its built-in tables, as it plays)
    bool playing;
    bool sounding;         // ... and a note of the lane sounds now: what lasts as long as the note does goes by this, not by its age
    uint32_t ageMs;                   // since the lane last played a note; read only while playing
    int turning;                      // the knob being turned, or -1: when it waits for something, the page says what
    uint32_t acc;
    uint32_t turnMs;       // since a knob last turned
    int turnWay;           // ... and which way
    Moves moves;           // what its scene goes by
    float chase;           // the runner on the first knob's bar (UiFrameState::chase)
    int chaseWay;          // ... and which way it is running, 0: it sits
    const Backdrop* cast;  // the scene's figures (gfx/Cast.h), or null
    Swap swap{};           // the list knob that changed the picture last
};
void drawPrismFace(Canvas& cv, const engines::PageDef& page, const PrismFaceIn& in);

}  // namespace gfx

#endif
