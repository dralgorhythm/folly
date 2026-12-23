#ifndef __GFX_SCENES_EFFECTSCENES_H
#define __GFX_SCENES_EFFECTSCENES_H

#include "gfx/Heard.h"
#include "gfx/scenes/Shapes.h"

// The effects a lane's slot can hold, as places that are made of the lane's sound: low pitches at the left, high ones at the right, as tall as they are
// loud. Each takes the effect's real values as they are and lets the picture glide there, so a click is a move and not a cut. The still part of a place
// is a backdrop on the card under its own id (core/Id.h).
namespace gfx {
namespace scenes {

// CRUSH, core::unit::RiceHill (tools/art/rice_hill.py): one big hill at sunrise, and it is the sound. Clean, it is smooth and green. BITS is how tall a
// step is, RATE how wide a paddy, DRIVE dries the grass and wears the hilltops flat, TONE is where the shade begins: over it the high pitches lie dull;
// WET is how far up the water has been let in.
struct Crush {
    float coarse = 0.0f;       // 0..1, BITS' knob
    float held = 1.0f;         // samples, RATE: 1 to 64
    float drive = 0.0f;        // 0..1
    float corner = 20000.0f;   // Hz, TONE: down to 700
    float wet = 1.0f;          // 0..1
};
void riceHill(Canvas& cv, const Heard& heard, const Crush& to, const Moves& moves);

// AMP, core::unit::Forge (tools/art/forge.py): a forge in the evening, and the iron on the anvil is the sound. DRIVE is how hot fire and iron are, and it
// stays hot between the hits; BASS, MID and TREBLE how thick each third of the iron is; PRESENCE how far the sparks fly; CAB the size of the room, LEVEL how thick all of it is; WET
// takes it from cold iron to iron out of the fire. The hammer comes down on the hits.
struct Amp {
    float drive = 0.0f;        // 0..1
    float tone[3] = {};        // dB: BASS, MID, TREBLE   count-ok: the three
    float presence = 0.0f;     // 0..1
    float cab = 0.0f;          // 0..1, from OFF to the largest
    float levelDb = 0.0f;
    float wet = 1.0f;          // 0..1
};
void forge(Canvas& cv, const Heard& heard, const Amp& to, const Moves& moves);

}  // namespace scenes
}  // namespace gfx

#endif
