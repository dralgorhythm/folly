#ifndef __GFX_SCENES_REEDS_H
#define __GFX_SCENES_REEDS_H

#include <math.h>

#include "gfx/Canvas.h"
#include "gfx/Moves.h"

// An envelope as a bed of plants on a place's own ground: the grass is as tall as the envelope is there, and the
// plants before it as tall as what is heard. The note runs through as a light and a gust.
namespace gfx {
namespace scenes {

enum class Head : uint8_t { Cattail, Horsetail, Umbel, Tulip, Oat };
struct Crop {
    uint32_t back, foot, body, light,
        sun;   // the far row, gaps at the foot, the near row, tips, tips the light touches
    uint32_t stem, stemLit;
    uint32_t ground, edge;   // the bank it stands on while the key is down
    int16_t sunX, reach;   // where the place's light comes from, and how far it gilds, in art px
    Head head;
};
constexpr int kReedCols = 320, kReedFoot = 141, kReedTall = 48;   // art px
struct Stand {
    int first, letGo;   // the columns of the hit and of the key going up; kReedCols: the end changes nothing
    int from = 0, to = 0;   // the part that the knob being turned shapes
    float at = -100.0f, loud = 0.0f;   // the note: its column, how strongly it sounds there (0..1)
    bool rests = true;   // no note plays: every head shows its colour
};
// Heights by column, in 1/16 art px, for the caller to fill before reeds(): the envelope's and what is heard.
int16_t* reedGrass();
int16_t* reedHeard();
// 0..1: a hit is there at once, though what is heard of a first note comes up over 140 ms
inline float arrived(const Moves& m) { return fmaxf(m.heard, 1.0f - (float)m.past[0] / 300.0f); }
void reeds(Canvas& cv, const Crop& c, const Stand& s, const Moves& m, uint32_t lane);

}   // namespace scenes
}   // namespace gfx

#endif
