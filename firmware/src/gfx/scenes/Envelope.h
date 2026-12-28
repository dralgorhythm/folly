#ifndef __GFX_SCENES_ENVELOPE_H
#define __GFX_SCENES_ENVELOPE_H

#include "gfx/scenes/Shapes.h"

// ATTACK, DECAY, SUSTAIN, RELEASE as a shape in a scene.
namespace gfx {
namespace scenes {

struct Envelope {
    int attack, decay, sustain, release;   // ms, ms, 0..1000, ms: the engines' units
    float at(float ageMs) const;
};

struct EnvelopeLine {
    int x[5], y[5];   // the start, the top, SUSTAIN's two ends, the end
    float ms[3];   // ATTACK, DECAY, RELEASE, at corners 1, 2 and 4
    // From x0 between rows `top` and `foot`; a time is `scale` px a fourth root of a ms, SUSTAIN `hold` px long at 0,
    // twice that at the top.
    EnvelopeLine(const Envelope& e, int x0, int top, int foot, float scale, int hold);
    static constexpr int kSkirt = 45;   // px of foothill, so that ATTACK at 0 is still a mountain
    int rowAt(int col) const;
    void draw(Canvas& cv, uint32_t lit, uint32_t body, uint32_t shade) const;   // lit from the left
};

}   // namespace scenes
}   // namespace gfx

#endif
