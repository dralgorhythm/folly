#ifndef __GFX_HITFACE_H
#define __GFX_HITFACE_H

#include <stdint.h>

#include "core/Id.h"
#include "engines/Engine.h"
#include "gfx/Bench.h"
#include "gfx/Moves.h"
#include "gfx/Canvas.h"

namespace app {
struct SampleLib;
}

namespace gfx {

// What DRUM's second EXCITE page (each layer played alone by the engine) and the scenes (gfx/scenes) read.
struct HitFaceIn {
    core::UnitId engine;
    const int16_t* v;   // as they play, an open step's locks over them
    bool playing;
    // a note of the lane sounds now: what lasts as long as the note must go by this, not by its age
    bool sounding;
    uint32_t ageMs;   // since the lane's last note; read only while playing
    uint32_t acc;
    const app::SampleLib* samples;
    uint32_t turnMs = 100000;   // since a knob last turned
    TurnWay turnWay;
    Moves moves{};
    const Backdrop* cast = nullptr;   // the scene's figures (gfx/Cast.h), or null
    Swap swap{};   // the list knob that changed the picture last
    const LiveIn* live = nullptr;
    float loopIn = 0.0f;   // the sampler's: how much of START to END plays once, 0..1
    const Backdrop* room = nullptr;   // the page's own, for a scene that moves a piece of it
    int turning = -1;   // the knob a hand is on, by its place on the page
    uint32_t nowMs = 0;
};
// False: this engine's page has no picture here.
bool drawHitFace(Canvas& cv, const engines::PageDef& page, const HitFaceIn& in);

}   // namespace gfx

#endif
