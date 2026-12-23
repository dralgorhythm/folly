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
// step is, RATE how wide a paddy, WET how far up the water has been let in, TONE where the shade begins: over it the high pitches lie dull.
struct Crush {
    float bits = 16.0f, hz = 22050.0f;
    float corner = 20000.0f;   // Hz, TONE
    float wet = 1.0f;          // 0..1
};
void riceHill(Canvas& cv, const Heard& heard, const Crush& to, const Moves& moves);

}  // namespace scenes
}  // namespace gfx

#endif
