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
    static constexpr int kSkirt = 45;   // px of foothill before the start, so that ATTACK at 0 is still a mountain
    int rowAt(int col) const;           // its outline: up to the top, down as a level falls, along SUSTAIN and down again
    void draw(Canvas& cv, uint32_t lit, uint32_t body, uint32_t shade) const;   // a rock in art pixels, the light on its left side
};

}  // namespace scenes
}  // namespace gfx

#endif
