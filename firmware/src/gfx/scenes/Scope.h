#ifndef __GFX_SCENES_SCOPE_H
#define __GFX_SCENES_SCOPE_H

#include "gfx/Canvas.h"

// SCOPE, the page beside MIX, over core::unit::OpenWater: one lane's sound, twice. A boat crosses in two bars and leaves land as high as the sound was; near by,
// the water is the wave itself (gfx/Trace.h).
//   LEVEL      how high both stand     PAN     where the last light lies
//   LOW, COMP  land and water, taken after them     HIGH    how deep the light lies on a hill
//   PUMP       presses both where the kick falls      DELAY   the land again, paler
//   REVERB     mist, as high as what still rings     CHORUS (in a send's place)   the land's image sways
namespace gfx {
namespace scenes {

struct ScopeIn {
    int lane = 0;
    uint32_t c = 0;
    const int16_t* ring = nullptr;   // its sound (gfx/Spectrum.h); null: it can't be read
    int head = 0;
    float loud = 0.0f;               // 0..1 of full scale
    uint32_t nowMs = 0;
    bool playing = false;
    float through = 0.0f;            // of the two bars, 0..1
    float bpm = 120.0f;
    float gain = 0.0f;               // dB, its fader
    float pan = 0.0f;                // -1..1
    float pump = 0.0f, duck = 0.0f;  // 0..1: how much it is pushed, and how far down now
    float echo = 0.0f, echoMs = 0.0f, again = 0.0f;   // DELAY's share, its time, its feedback
    float room = 0.0f, roomMs = 0.0f;                 // REVERB's
    float sway = 0.0f;                                // CHORUS's
};
void scope(Canvas& cv, const ScopeIn& in);

}  // namespace scenes
}  // namespace gfx

#endif
