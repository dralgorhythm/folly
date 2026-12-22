#ifndef __BOARD_KNOB_H
#define __BOARD_KNOB_H

#include <stdint.h>

namespace board {

// One quadrature encoder (PEC12R, 24 cycles a turn) read by sampling both of its lines, kHz times a second, from a timer interrupt.
// The stock reader woke on A's edges and took the direction from B as it stood when the interrupt got its turn. A contact that bounces, or
// B read late behind the audio, made it miss steps or count them backwards. Here every one of the four transitions of a cycle counts, so a
// bounce is a step out and a step back and cancels, and a read that comes late is a read like any other. Header-only: ctest knob.
class Knob {
   public:
    static constexpr int kHz = 4;               // samples per millisecond
    static constexpr int kSettle = 2;           // a line has moved once it reads the same this many times
    static constexpr int kStepsPerDetent = 4;   // one whole cycle: as many detents a turn as before

    // For NEMDIAG.TXT, since power-on. A knob whose contacts are bad shows here: one raw count far under the other is a line that does
    // not switch, many `unsure` or steps both ways in a one-way turn is a line that chatters.
    struct Stats { uint32_t rawA = 0, rawB = 0, right = 0, left = 0, unsure = 0; };   // raw level changes; steps each way; both lines moved at once

    void start(uint8_t ab) { ab_ = raw_ = ab; }   // A in bit 1, B in bit 0
    bool still(uint8_t ab) const { return ab == ab_ && ab == raw_ && !(waitA_ | waitB_); }

    // One sample; the detents it completed (-1, 0, 1)
    int sample(uint8_t ab) {
        const uint8_t changed = ab ^ raw_;
        raw_ = ab;
        stats_.rawA += changed >> 1;
        stats_.rawB += changed & 1;
        uint8_t next = ab_;
        if (!((ab ^ ab_) & 2)) waitA_ = 0; else if (++waitA_ >= kSettle) { waitA_ = 0; next ^= 2; }
        if (!((ab ^ ab_) & 1)) waitB_ = 0; else if (++waitB_ >= kSettle) { waitB_ = 0; next ^= 1; }
        if (next == ab_) return 0;
        static constexpr int8_t kStep[16] = {0, -1, 1, 2, 1, 0, 2, -1, -1, 2, 0, 1, 2, 1, -1, 0};   // [before][now]; 2 = both moved
        int d = kStep[ab_ << 2 | next];
        ab_ = next;
        if (d == 2) {   // a sample was missed: two steps, the way the knob has been going
            ++stats_.unsure;
            d = trend_ > 0 ? 2 : trend_ < 0 ? -2 : 0;
        } else {
            if (d > 0) ++stats_.right; else ++stats_.left;
            const int t = trend_ + d;
            trend_ = (int8_t)(t > kTrend ? kTrend : t < -kTrend ? -kTrend : t);
        }
        // a detent needs a whole cycle either way from the last one, so a knob at rest on an edge cannot flicker between two values
        steps_ = (int8_t)(steps_ + d);
        if (steps_ >= kStepsPerDetent) { steps_ = (int8_t)(steps_ - kStepsPerDetent); return 1; }
        if (steps_ <= -kStepsPerDetent) { steps_ = (int8_t)(steps_ + kStepsPerDetent); return -1; }
        return 0;
    }

    const Stats& stats() const { return stats_; }

   private:
    static constexpr int kTrend = 6;
    uint8_t ab_ = 0, raw_ = 0, waitA_ = 0, waitB_ = 0;
    int8_t steps_ = 0, trend_ = 0;
    Stats stats_;
};

}  // namespace board

#endif
