#ifndef __GFX_SCENES_SCENE_H
#define __GFX_SCENES_SCENE_H

#include "gfx/HitFace.h"

// An engine's scene: a small place where its sound is made, drawn on the first page of EXCITE and of BODY in the worlds' style (design 12.1).
// The waveform faces (gfx/HitFace.h) show what came out; a scene shows why: every knob of those two pages moves one thing in it that can be
// named, stopped or playing, and a hit plays out in it once, in the lane's colour. A scene is one file beside this one and a row in Scenes.cpp;
// its still picture is a backdrop on the card under the engine's own id (no file: the scene stands on the plain ground).
namespace gfx {

using SceneDraw = void (*)(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // `lane`: the lane's colour

// The scene this page of the engine shows, or null.
SceneDraw sceneOf(core::UnitId engine, const engines::PageDef& page);

namespace scenes {
void rainGarden(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // DRUM
void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane);     // STRING
void snowPorch(Canvas& cv, const HitFaceIn& in, uint32_t lane);    // METAL
void autumnPond(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // MODAL
void observatory(Canvas& cv, const HitFaceIn& in, uint32_t lane);  // FM
}

}  // namespace gfx

#endif
