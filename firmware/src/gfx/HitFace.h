#ifndef __GFX_HITFACE_H
#define __GFX_HITFACE_H

#include <stdint.h>

#include "core/Id.h"
#include "engines/Engine.h"
#include "gfx/Moves.h"
#include "gfx/Canvas.h"

namespace app { struct SampleLib; }

namespace gfx {

// The play face behind DRUM's scene (its second EXCITE page): the hit itself, each layer played alone by the engine and drawn from its first
// sample, with a head that runs along it on every note.
// What a face and a scene (gfx/scenes) read:
struct HitFaceIn {
    core::UnitId engine;
    const int16_t* v;      // the engine's values as they play, an open step's locks over them
    bool playing;
    bool sounding;         // ... and a note of the lane sounds now: what lasts as long as the note does goes by this, not by its age
    uint32_t ageMs;        // since the lane last played a note; read only while playing
    uint32_t acc;
    const app::SampleLib* samples;   // what GRAIN reads
    uint32_t turnMs = 100000;        // since a knob last turned
    int turnWay = 0;                 // ... and which way
    Moves moves{};                   // what its scene goes by
    const Backdrop* cast = nullptr;  // the scene's figures (gfx/Cast.h), or null
    Swap swap{};                     // the list knob that changed the picture last
    float cut = 0.0f;                // the sampler's FILTER: how far its LFO has the cutoff from where it is, in octaves
};
// False: this engine's page has no picture here.
bool drawHitFace(Canvas& cv, const engines::PageDef& page, const HitFaceIn& in);

}  // namespace gfx

#endif
