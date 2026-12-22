#ifndef __GFX_HITFACE_H
#define __GFX_HITFACE_H

#include <stdint.h>

#include "core/Id.h"
#include "engines/Engine.h"
#include "gfx/Canvas.h"

namespace app { struct SampleLib; }

namespace gfx {

// The play faces of the struck engines (DRUM, METAL, MODAL, FM, STRING) and of GRAIN: the hit itself, played by the engine and drawn from its
// first sample, with a head that runs along it on every note. A page whose knobs come in two rows of the same shape shows two hits, a row each.
struct HitFaceIn {
    core::UnitId engine;
    const int16_t* v;      // the engine's values as they play, an open step's locks over them
    bool playing;
    uint32_t ageMs;        // since the lane last played a note; read only while playing
    uint32_t acc;
    const app::SampleLib* samples;   // what GRAIN reads
};
// False: this engine's page has no picture here.
bool drawHitFace(Canvas& cv, const engines::PageDef& page, const HitFaceIn& in);

}  // namespace gfx

#endif
