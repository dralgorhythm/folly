#ifndef __APP_ACCENT_H
#define __APP_ACCENT_H

#include <stdint.h>

// A lane's hits lifted and lowered by where they fall. Over 0 every third step from PLAY is lifted, under 0 the beats; the size is how far: at 100 a lifted hit is
// at full and the rest at kAccentFloor of their own. 0: nothing. Applied as a hit is queued (Sequencer::pushLeaning).
namespace app {

constexpr int kLiltStep = 5;            // %
constexpr float kAccentFloor = 0.4f;   // -8 dB: not yet judged by ear on the board

// `step`: from PLAY, the nearest to the hit
constexpr bool accentLifts(int accent, uint32_t step) { return step % (accent > 0 ? 3u : 4u) == 0; }

// never over 1
constexpr float accented(int accent, uint32_t step, float vel01) {
    const float d = (float)(accent < 0 ? -accent : accent) * 0.01f;
    return accentLifts(accent, step) ? vel01 + (1.0f - vel01) * d : vel01 * (1.0f - d * (1.0f - kAccentFloor));
}

}  // namespace app

#endif
