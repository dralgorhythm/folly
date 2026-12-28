#ifndef __GFX_PRISMFACE_H
#define __GFX_PRISMFACE_H

#include <stdint.h>

#include "engines/Engine.h"
#include "gfx/Canvas.h"
#include "gfx/Moves.h"

namespace audio {
class WaveBanks;
}

namespace gfx {

// The play faces of PRISM's pages. The waves are a short render of the patch by the engine itself; the filters and
// envelopes are drawn from the formulas engines/Prism.cpp compiles.
struct PrismFaceIn {
    // engines::prism::kParams values as they play, an open step's locks over them
    const int16_t* v;
    int cutoff;   // CUTOFF as it is set: in `v` a take, LISTEN or a pedal may have moved it
    // the card's wavetable banks; null: the built-in tables
    const audio::WaveBanks* banks;
    bool playing;
    // a note of the lane sounds now: what lasts as long as the note must go by this, not by its age
    bool sounding;
    uint32_t ageMs;   // since the lane's last note; read only while playing
    uint32_t acc;
    uint32_t turnMs;   // since a knob last turned
    TurnWay turnWay;
    Moves moves;
    float chase;   // the runner on the first knob's bar (UiFrameState::chase)
    int chaseWay;   // the way it runs, 0: it sits
    const Backdrop* cast;   // the scene's figures (gfx/Cast.h), or null
    Swap swap{};   // the list knob that changed the picture last
};
void drawPrismFace(Canvas& cv, const engines::PageDef& page, const PrismFaceIn& in);

}   // namespace gfx

#endif
