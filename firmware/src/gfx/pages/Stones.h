#ifndef __GFX_PAGES_STONES_H
#define __GFX_PAGES_STONES_H

#include <math.h>
#include <stdint.h>

#include "core/Capacity.h"

// SOURCE's standing stones as they are seen, one a hit (StonesSeen.cpp; Stones.cpp draws them). A knob sends the hits of a pattern somewhere else at once; here each
// stone goes there, a new one rises and one that is gone sinks, so a hand on HITS, ROTATE or PHRASE sees what it does to every one of them. The Ui
// keeps it from picture to picture.
namespace gfx::page {

inline float around(float v, float n) { v = (float)fmod(v, n); return v < 0.0f ? v + n : v; }   // into 0..n (fmod: the firmware has it already, fmodf would be 1 KB more)
inline void ease(float& v, float to, float part) { v = fabsf(to - v) < 0.01f ? to : v + (to - v) * part; }

struct StonesSeen {
    struct Stone {
        float at, loud, pitch, holds;   // where in the pass (steps), how loud 0..1, its note, how many steps it holds
        float up;                       // 0..1: how far out of the ground
        uint8_t times, shape;           // a ratchet's hits; which stone it is
        bool here;                      // the pattern has it; false: it sinks
    };
    static constexpr int kMost = cap::kMaxSteps + 24;   // a full lane, and some still sinking
    Stone stone[kMost];
    int count = 0, steps = 0;
    int lane = -1, kind = -1;   // whose they are: another lane's, or another kind of pattern's, just stand there
    uint32_t ms = 0;            // as of when
    float gap = 4.0f, low = 0.0f, high = 1.0f;   // the closest two, in steps, and a melody's lowest and highest note: what sizes them, eased too
    float lightX = 0.0f, lightY = 0.0f, shine = 0.0f;   // the light, and how much of it there is: it goes out in a moment at STOP
    static constexpr int kEdges = 4;
    float mist[kEdges] = {};    // NOTES: the notes REACH, RANGE, RANGE and REACH end at, from the lowest
    float part = 1.0f;          // how much of its way each thing went in this picture

    // On to `now`, towards a pattern of `n` hits (at most cap::kMaxSteps) over `len` steps.
    void follow(const Stone* hits, int n, int len, int onLane, int ofKind, uint32_t now);
};

}  // namespace gfx::page

#endif
