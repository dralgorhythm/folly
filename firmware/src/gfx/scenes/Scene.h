#ifndef __GFX_SCENES_SCENE_H
#define __GFX_SCENES_SCENE_H

#include "gfx/HitFace.h"

// An engine's scene, on the first page of EXCITE and of BODY. Rule: every knob of those pages moves one thing in it,
// stopped or playing, and a hit plays out in it once, in the lane's colour. Its values are the sound's now
// (app::Ui::heardNow, scenes::swung). A scene is a file here and a row in Scenes.cpp; its still picture is a backdrop
// on the card under the engine's id (no file: plain ground).
namespace gfx {

using SceneDraw = void (*)(Canvas& cv, const HitFaceIn& in, uint32_t lane);

// The page's scene, or null. PRISM's are drawn by gfx/PrismFace.h, over its backdrop.
SceneDraw sceneOf(core::UnitId engine, const engines::PageDef& page);
bool hasScene(core::UnitId engine, const engines::PageDef& page);
SceneDraw samplerScene(int page);   // the sampler's pages are app/Params.h's

namespace scenes {
void rainGarden(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // DRUM
void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // STRING
void snowPorch(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // METAL
void autumnPond(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // MODAL
void aquarium(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // FM
void nextDoor(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // BOW
void rainField(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // GRAIN
void beach(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // the sampler's SAMPLE; `in.v`: the page's knobs
void beachWave(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // its FILTER
// ... and the mix's: BITS cuts terraces, RATE blocks (0..1); it stays up under KEEP LOW; GRIT MIX is the fire's light
void beachMix(Canvas& cv, const HitFaceIn& in, uint32_t lane, float bits, float rate, float keepHz = 0.0f,
              float grit = 1.0f);
// Fern, paws at (x, y): she looks up when a knob turns
void fernSits(Canvas& cv, const Backdrop& beachCast, int x, int y, uint32_t turnMs, bool right);
}

}   // namespace gfx

#endif
