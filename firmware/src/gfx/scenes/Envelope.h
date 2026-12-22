#ifndef __GFX_SCENES_ENVELOPE_H
#define __GFX_SCENES_ENVELOPE_H

#include "gfx/scenes/Shapes.h"

// An ATTACK, DECAY, SUSTAIN, RELEASE as something that stands in a scene (a constellation, a range of hills): five corners read from the left.
namespace gfx {
namespace scenes {

struct Envelope {
    int attack, decay, sustain, release;   // ms, ms, 0..1000, ms: the engines' own units
    float at(float ageMs) const;           // how loud a held note is
};

struct EnvelopeLine {
    int x[5], y[5];   // count-ok: the start, the top, SUSTAIN's two ends, the end
    float ms[3];      // count-ok: ATTACK, DECAY, RELEASE, at corners 1, 2 and 4
    // From x0 between rows `top` and `foot`; a time is `scale` px for each fourth root of a ms, SUSTAIN `hold` px long at 0 and twice
    // that at the top.
    EnvelopeLine(const Envelope& e, int x0, int top, int foot, float scale, int hold);
    void draw(Canvas& cv, int thick, uint32_t c, int fill = -1) const;   // `fill`: the colour under it, or none
    bool head(float ageMs, int& hx, int& hy) const;   // where a note of this age is; false once it has come down to SUSTAIN
};

}  // namespace scenes
}  // namespace gfx

#endif
