#ifndef __APP_ACCENT_H
#define __APP_ACCENT_H

#include <stdint.h>

// ACCENT (LaneHead::accent, lim::kAccent): a lane's hits lifted and lowered by where they fall, whatever plays the lane. Over 0 the lifted
// places are every third step counted from PLAY, so the pattern moves over a bar of four and comes round every three bars; under 0 they are
// the beats. The size is how far: at 100 a lifted hit is as loud as a hit gets and the rest are at kAccentFloor of their own. 0: nothing.
// The sequencer applies it to a hit as it is queued (Sequencer::pushLeaning); pictures read the same two functions.
namespace app {

constexpr int kLiltStep = 5;            // a click of the knob, in %
constexpr float kAccentFloor = 0.4f;   // (-8 dB: under it a hat's quiet hits drop out of a mix, by ear on the host)

// Whether a hit on step `step` (counted from PLAY, the nearest to where the hit falls) is one ACCENT lifts
constexpr bool accentLifts(int accent, uint32_t step) { return step % (accent > 0 ? 3u : 4u) == 0; }

// The velocity a hit of `vel01` sounds with. Never over 1: a lift goes part of the way to the ceiling, not past it
constexpr float accented(int accent, uint32_t step, float vel01) {
    const float d = (float)(accent < 0 ? -accent : accent) * 0.01f;
    return accentLifts(accent, step) ? vel01 + (1.0f - vel01) * d : vel01 * (1.0f - d * (1.0f - kAccentFloor));
}

}  // namespace app

#endif
