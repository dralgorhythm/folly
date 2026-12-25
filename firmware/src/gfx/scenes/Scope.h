#ifndef __GFX_SCENES_SCOPE_H
#define __GFX_SCENES_SCOPE_H

#include "gfx/Canvas.h"

// SCOPE, the page beside MIX, over core::unit::OpenWater (tools/art/open_water.py): what one lane sounds like, twice. Far off, a boat crosses in two bars and leaves land
// behind it, as high as the sound was where it passed; near by, the water is the wave itself, held still (gfx/Trace.h). The land sinks and goes into the dusk
// the longer ago it was. Each knob of the lane is in it:
//   LEVEL      how high land and water stand     PAN     where on the horizon the last light lies, and which side of a hill it is on
//   LOW, COMP  the land and the water, which are taken after them     HIGH    how deep the light lies on a hill: its share of highs
//   PUMP       presses the land where the kick falls, and the water      DELAY   the land again behind it, paler
//   REVERB     level mist, as high as what still rings     CHORUS (in a send's place)   the land's image in the water sways
namespace gfx {
namespace scenes {

struct ScopeIn {
    int lane = 0;
    uint32_t c = 0;                  // the lane's colour
    const int16_t* ring = nullptr;   // its sound (gfx/Spectrum.h), null: it can't be read
    int head = 0;
    float loud = 0.0f;               // 0..1 of full scale
    uint32_t nowMs = 0;
    bool playing = false;
    float through = 0.0f;            // how far it is in the two bars, 0..1
    float bpm = 120.0f;
    float gain = 0.0f;               // dB, its fader
    float pan = 0.0f;                // -1..1
    float pump = 0.0f, duck = 0.0f;  // 0..1: how much it is pushed, and how far down the push is now
    float echo = 0.0f, echoMs = 0.0f, again = 0.0f;   // DELAY's share, its time, and how much of each comes back
    float room = 0.0f, roomMs = 0.0f;                 // REVERB's
    float sway = 0.0f;                                // CHORUS's
};
void scope(Canvas& cv, const ScopeIn& in);

}  // namespace scenes
}  // namespace gfx

#endif
