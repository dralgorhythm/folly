// How many values one click of a knob is worth. A slow click is always one; from `slow` clicks a second each is worth
// more, up to `most` at `fast` (app/KeyFeel.h). The speed is the slower of the last two waits, so one click read late
// is not taken for a quick hand.
#pragma once
#include <stdint.h>

namespace app {

class QuickTurn {
   public:
    // + to the right. Calls with the same `ms` are one read.
    int values(int knob, int clicks, uint32_t ms, float most, float slow, float fast) {
        const int way = clicks < 0 ? -1 : 1, n = clicks * way;
        if (knob != knob_ || way != way_ || ms - at_ >= kRest) {
            *this = QuickTurn();
            knob_ = (int8_t)knob;
            way_ = (int8_t)way;
            at_ = ms;
            read_ = n;
            return clicks;
        }
        if (ms != at_) {
            before_ = wait_ / (float)read_;
            wait_ = (float)(ms - at_);
            read_ = 0;
            at_ = ms;
        }
        read_ += n;
        const float now = wait_ / (float)read_, slower = now > before_ ? now : before_;
        const float speed = slower > 0.0f ? 1000.0f / slower : 0.0f;
        if (speed <= slow) {
            part_ = 0.0f;
            return clicks;
        }
        const float worth = speed >= fast ? most : 1.0f + (most - 1.0f) * (speed - slow) / (fast - slow);
        part_ += worth * (float)n;
        const int whole = (int)part_;
        part_ -= (float)whole;
        return whole * way;
    }

   private:
    static constexpr uint32_t kRest = 250;   // ms without a click: starts afresh
    int8_t knob_ = -1, way_ = 0;
    int read_ = 1;   // clicks of the last read
    uint32_t at_ = 0;
    float wait_ = (float)kRest, before_ = (float)kRest;   // ms before the last read; ms a click of the one before
    float part_ = 0.0f;
};

}   // namespace app
