// A clock or pulse on a cable, for CABLES, whether or not Folly follows it. The audio interrupt counts and stamps each
// arrival (Transport::ticksIn and the three after it); the main loop looks. The speed must come from the stamps, never
// from when the main loop looks: a picture can keep it away for 30 ms.
#ifndef FOLLY_APP_ARRIVALS_H
#define FOLLY_APP_ARRIVALS_H

#include <stdint.h>

namespace app {

struct Arrivals {
    // ms. kGone: a little over a pulse a beat at 30 BPM, the slowest there is
    static constexpr uint32_t kGone = 2100, kFirst = 500, kWindow = 2000;
    static constexpr uint32_t kFine = 4;   // stamps a ms

    // One more, at `at` (in stamps): count and stamp in one word, so the two are read together.
    static constexpr uint32_t more(uint32_t word, uint32_t at) { return at << 8 | ((word + 1) & 255); }

    bool on = false;
    uint16_t perMinute = 0;   // 0: not known yet; stopped, the last one's
    uint32_t count = 0;   // since it came on, or since again()

    // Main loop, every pass. True: something a page shows has changed. `likely`: the speed before it is measured.
    bool look(uint32_t word, uint32_t ms, uint32_t likely = 0) {
        const uint8_t come = (uint8_t)(word - last_);
        last_ = (uint8_t)word;
        if (!come) {
            // two and a half times the gap between two
            if (!on || ms - at_ < (perMinute ? 150000u / perMinute + 100 : kGone)) return false;
            on = false;
            return true;
        }
        at_ = ms;
        if (!on) {
            on = true;
            count = counted_ = exact_ = 0;
            whole_ = first_ = false;
            perMinute = (uint16_t)likely;
            from_ = word >> 8;
            return true;
        }
        count = first_ ? come - 1u : count + come;
        first_ = false;
        counted_ += come;
        // from one arrival to another, so a slow pulse is measured as well as a tick
        if (const uint32_t gone = ((word >> 8) - from_) & 0xffffff; gone >= kFine * (exact_ ? kWindow : kFirst)) {
            const uint32_t fast = (uint32_t)(((uint64_t)counted_ * (60000u * kFine * kShare) + gone / 2) / gone),
                           off = fast > exact_ ? fast - exact_ : exact_ - fast;
            // keeps a steady clock from flickering between two numbers
            if (!whole_ || off > exact_ / 250) exact_ = fast;
            whole_ = gone >= kFine * kWindow;
            const uint32_t round = (exact_ + kShare / 2) / kShare;
            perMinute = (uint16_t)(round > 0xffff ? 0xffff : round);
            from_ = word >> 8;
            counted_ = 0;
        }
        return true;
    }
    void again() { first_ = true; }   // the next one is a run's first
    // How many have come, and how far it is to the next.
    float at(uint32_t ms) const {
        const float part = (float)(ms - at_) * (float)perMinute / 60000.0f;
        return (float)count + (part < 1.0f ? part : 1.0f);
    }

   private:
    static constexpr uint32_t kShare = 16;
    uint8_t last_ = 0;
    bool first_ = false, whole_ = false;   // whole_: measured over a whole window
    uint32_t at_ = 0, from_ = 0, counted_ = 0, exact_ = 0;   // exact_: a minute's, in sixteenths
};

}   // namespace app

#endif
