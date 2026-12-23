// A quick turn goes further: how many values one click of a knob is worth, from how fast the clicks come. The encoder has 24 clicks a turn and most
// knobs have over a hundred values. A slow click is one value, always. From kSlow clicks a second on each is worth more, up to kMost at kFast, where a turn
// goes from one end of a knob to the other. Nothing moves without a click, and a hand that slows down or turns back is slow at once: the speed
// is the slower of the last two waits, so one click read late, with the next one close behind it, is not taken for a quick hand.
// The board and the browser both come through here (Ui::handTurn), on the panel's own clock. ctest quick_turn.
#pragma once
#include <stdint.h>

namespace app {

class QuickTurn {
   public:
    static constexpr float kSlow = 16.0f, kFast = 48.0f, kMost = 6.0f;   // clicks a second; values a click (as far as SHIFT and a turn)

    // `clicks` read at `ms`, + to the right: the values they are worth. Clicks read at one moment are one read, however many calls bring them.
    int values(int knob, int clicks, uint32_t ms, float most = kMost, float slow = kSlow, float fast = kFast) {
        const int way = clicks < 0 ? -1 : 1, n = clicks * way;
        if (knob != knob_ || way != way_ || ms - at_ >= kRest) { *this = QuickTurn(); knob_ = (int8_t)knob; way_ = (int8_t)way; at_ = ms; read_ = n; return clicks; }
        if (ms != at_) { before_ = wait_ / (float)read_; wait_ = (float)(ms - at_); read_ = 0; at_ = ms; }
        read_ += n;
        const float now = wait_ / (float)read_, slower = now > before_ ? now : before_;
        const float speed = slower > 0.0f ? 1000.0f / slower : 0.0f;
        if (speed <= slow) { part_ = 0.0f; return clicks; }
        const float worth = speed >= fast ? most : 1.0f + (most - 1.0f) * (speed - slow) / (fast - slow);
        part_ += worth * (float)n;
        const int whole = (int)part_;
        part_ -= (float)whole;
        return whole * way;
    }

   private:
    static constexpr uint32_t kRest = 250;   // ms without a click: the next one starts afresh
    int8_t knob_ = -1, way_ = 0;
    int read_ = 1;                            // clicks of the last read
    uint32_t at_ = 0;                         // ... when that was
    float wait_ = (float)kRest, before_ = (float)kRest;   // ms from the read before to the last one; ms a click of the read before
    float part_ = 0.0f;                       // what is left of a value
};

}  // namespace app
