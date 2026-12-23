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

// AMP, core::unit::Forge (tools/art/forge.py): a forge in the evening, and the iron on the anvil is the sound. DRIVE is how hot fire and iron are, and it
// stays hot between the hits; BASS, MID and TREBLE how thick each third of the iron is; PRESENCE how far the sparks fly; CAB the size of the room; WET
// takes it from cold iron to iron out of the fire. The hammer comes down on the hits.
struct Amp {
    float drive = 0.0f;        // 0..1
    float tone[3] = {};        // dB: BASS, MID, TREBLE
    float presence = 0.0f;     // 0..1
    float cab = 0.0f;          // 0..1, the smallest to the largest
    float wet = 1.0f;          // 0..1
};
void forge(Canvas& cv, const Heard& heard, const Amp& to, const Moves& moves);

// COMP, core::unit::CiderPress and its cast (tools/art/cider_press.py): a cider press, and it goes by loudness, not by pitch. The apples stand as high as
// the sound; the plate hangs at THRESH and stops them; the jar fills by what was squeezed out. RATIO is how thick the plate is, ATTACK the spring over it,
// RELEASE the jar's gate, LOW CUT takes the pumpkins out of the basket, MAKE-UP jacks it all up, and what MIX leaves alone lies in the crate.
struct Comp {
    float threshDb = 0.0f, ratio = 1.0f, attackMs = 1.0f, releaseMs = 100.0f, lowCutHz = 20.0f, makeupDb = 0.0f;
    float mix = 1.0f;          // 0..1
    float levelDb = -90.0f;    // how loud what comes in is now
    float takenDb = 0.0f;      // how much is taken away now, over 0
};
void ciderPress(Canvas& cv, const Backdrop* cast, const Comp& to, const Moves& moves, float dtMs, bool opened);

}  // namespace scenes
}  // namespace gfx

#endif
