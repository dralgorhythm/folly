// The values a scene is drawn from, on their way to where they are now. A take, a card, TEMP let go or the MORPH pedal moves a value in steps (a 16th,
// a controller's 128), and LISTEN may hold one from hit to hit: drawn as they are, a scene would jump. Here they glide, in about a fifth of a
// second. The hand's own turn is there at once, and a choice (a MODEL, a TYPE) always is.
#pragma once
#include <math.h>
#include <stdint.h>

#include "core/Capacity.h"

namespace app {

class Ease {
   public:
    // `v`, the `n` values as they are, becomes what to draw at `now`. `what`: whose they are; another's begin where they stand, as they do with
    // `atOnce`. `choice(i)`: value i only jumps. `slow`: the values, a bit each, that take their time even then: knobs of a few wide steps.
    template <class Choice> void to(int16_t* v, int n, uint32_t what, uint32_t now, bool atOnce, Choice choice, uint32_t slow = 0) {
        constexpr float kMs = 55.0f, kGatherMs = 130.0f;   // (it gathers pace, so the first picture of a way is not half of it)
        const uint32_t gone = now - ms_;
        const bool other = what != what_ || !gone, fresh = other || (atOnce && !slow);
        if (!on_) began_ = ms_;
        const uint32_t under = now - began_;
        const float part = fresh ? 1.0f : (1.0f - expf(-(float)gone / kMs)) * ((float)under < kGatherMs ? (float)under / kGatherMs : 1.0f);
        on_ = false;
        for (int i = 0; i < n && i < cap::kSoundParams; ++i) {
            const int d = v[i] - at_[i], by = (int)lroundf((float)d * part);
            at_[i] = (int16_t)(at_[i] + (fresh || (atOnce && !(slow >> i & 1)) || (d && choice(i)) ? d : by ? by : d > 0 ? 1 : d < 0 ? -1 : 0));
            on_ |= at_[i] != v[i];
            v[i] = at_[i];
        }
        what_ = what;
        ms_ = now;
    }
    bool on() const { return on_; }   // still on their way: draw again

   private:
    int16_t at_[cap::kSoundParams] = {};
    uint32_t what_ = 0, ms_ = 0, began_ = 0;
    bool on_ = false;
};

}  // namespace app
