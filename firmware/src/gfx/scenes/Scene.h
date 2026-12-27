#ifndef __GFX_SCENES_SCENE_H
#define __GFX_SCENES_SCENE_H

#include "gfx/HitFace.h"

// An engine's scene: a small place where its sound is made, drawn on the first page of EXCITE and of BODY in the worlds' style (design 12.1).
// The waveform faces (gfx/HitFace.h) show what came out; a scene shows why: every knob of those two pages moves one thing in it that can be
// named, stopped or playing, and a hit plays out in it once, in the lane's colour. The values it draws are the sound's as they are this moment: LISTEN,
// a take, a card, TEMP or a pedal move the scene as they move the sound (app::Ui::heardNow), and so does BOW's vibrato (scenes::swung). A scene is one file beside this one and a row in Scenes.cpp;
// its still picture is a backdrop on the card under the engine's own id (no file: the scene stands on the plain ground).
namespace gfx {

using SceneDraw = void (*)(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // `lane`: the lane's colour

// The scene this page of the engine shows, or null. PRISM's are drawn by its own faces (gfx/PrismFace.h), over its backdrop all the same.
SceneDraw sceneOf(core::UnitId engine, const engines::PageDef& page);
bool hasScene(core::UnitId engine, const engines::PageDef& page);
SceneDraw samplerScene(int page);   // the sampler's pages are app/Params.h's, not an engine's

namespace scenes {
void rainGarden(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // DRUM
void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane);     // STRING
void snowPorch(Canvas& cv, const HitFaceIn& in, uint32_t lane);    // METAL
void autumnPond(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // MODAL
void aquarium(Canvas& cv, const HitFaceIn& in, uint32_t lane);  // FM
void nextDoor(Canvas& cv, const HitFaceIn& in, uint32_t lane);  // BOW
void rainField(Canvas& cv, const HitFaceIn& in, uint32_t lane);    // GRAIN
void beach(Canvas& cv, const HitFaceIn& in, uint32_t lane);     // the sampler's SAMPLE; `in.v` is the page's knobs
void beachWave(Canvas& cv, const HitFaceIn& in, uint32_t lane);   // its FILTER
void beachMix(Canvas& cv, const HitFaceIn& in, uint32_t lane, float bits, float rate, float keepHz = 0.0f, float grit = 1.0f);   // ... and the mix's: BITS cuts the wave into terraces, RATE into blocks (0..1); under KEEP LOW it stays up; GRIT MIX is how far the fire's light lies
void fernSits(Canvas& cv, const Backdrop& beachCast, int x, int y, uint32_t turnMs, bool right);   // Fern off the beach's sheet, her paws at (x, y): she looks up when a knob turns
}

}  // namespace gfx

#endif
