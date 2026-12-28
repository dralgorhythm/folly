#ifndef __BOARD_KNOB_H
#define __BOARD_KNOB_H

#include <stdint.h>

namespace board {

// One quadrature encoder (PEC12R, 24 cycles a turn), both lines sampled from a timer interrupt, on purpose not read on
// edges: every one of a cycle's four transitions counts, so a bounce is a step out and a step back and cancels, and a
// late read does no harm. Header-only: ctest knob.
class Knob {
   public:
    static constexpr int kHz = 4;   // samples per millisecond
    static constexpr int kSettle = 2;   // a line has moved once it reads the same this many times
    static constexpr int kStepsPerDetent = 4;   // one whole cycle

    // Since power-on. One raw count far under the other is a line that does not switch; many `unsure`, or steps both
    // ways in a one-way turn, a line that chatters. raw level changes; steps each way; both lines moved at once
    struct Stats {
        uint32_t rawA = 0, rawB = 0, right = 0, left = 0, unsure = 0;
    };

    void start(uint8_t ab) { ab_ = raw_ = ab; }   // A in bit 1, B in bit 0
    bool still(uint8_t ab) const { return ab == ab_ && ab == raw_ && !(waitA_ | waitB_); }

    // One sample; returns the detents it completed (-1, 0, 1).
    int sample(uint8_t ab) {
        const uint8_t changed = ab ^ raw_;
        raw_ = ab;
        stats_.rawA += changed >> 1;
        stats_.rawB += changed & 1;
        uint8_t next = ab_;
        if (!((ab ^ ab_) & 2)) waitA_ = 0;
        else if (++waitA_ >= kSettle) {
            waitA_ = 0;
            next ^= 2;
        }
        if (!((ab ^ ab_) & 1)) waitB_ = 0;
        else if (++waitB_ >= kSettle) {
            waitB_ = 0;
            next ^= 1;
        }
        if (next == ab_) return 0;
        // [before][now]; 2 = both moved
        static constexpr int8_t kStep[16] = {0, -1, 1, 2, 1, 0, 2, -1, -1, 2, 0, 1, 2, 1, -1, 0};
        int d = kStep[ab_ << 2 | next];
        ab_ = next;
        if (d == 2) {   // a sample was missed: two steps, the way the knob has been going
            ++stats_.unsure;
            d = trend_ > 0 ? 2 : trend_ < 0 ? -2 : 0;
        } else {
            if (d > 0) ++stats_.right;
            else ++stats_.left;
            const int t = trend_ + d;
            trend_ = (int8_t)(t > kTrend ? kTrend : t < -kTrend ? -kTrend : t);
        }
        // A detent needs a whole cycle either way from the last one, so a knob at rest on an edge cannot flicker
        // between two values.
        steps_ = (int8_t)(steps_ + d);
        if (steps_ >= kStepsPerDetent) {
            steps_ = (int8_t)(steps_ - kStepsPerDetent);
            return 1;
        }
        if (steps_ <= -kStepsPerDetent) {
            steps_ = (int8_t)(steps_ + kStepsPerDetent);
            return -1;
        }
        return 0;
    }

    const Stats& stats() const { return stats_; }

   private:
    static constexpr int kTrend = 6;
    uint8_t ab_ = 0, raw_ = 0, waitA_ = 0, waitB_ = 0;
    int8_t steps_ = 0, trend_ = 0;
    Stats stats_;
};

}   // namespace board

#endif
