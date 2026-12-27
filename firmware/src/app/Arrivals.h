// What runs on a cable, seen by the main loop: the audio interrupt counts each clock and pulse and stamps the last (Transport::ticksIn and the three after
// it), and from two of those CABLES says that a clock is there and how fast, whether or not Folly follows it. The speed goes by the stamps and never by when
// the main loop looks: a picture can keep it away for 30 ms.
#ifndef FOLLY_APP_ARRIVALS_H
#define FOLLY_APP_ARRIVALS_H

#include <stdint.h>

namespace app {

struct Arrivals {
    static constexpr uint32_t kGone = 2100, kFirst = 500, kWindow = 2000;   // ms. kGone, before the speed is known: a little over the slowest there is, a pulse a beat at 30 BPM
    static constexpr uint32_t kFine = 4;   // stamps a ms

    // One more, at `at` (in stamps): the count in the low byte, the stamp over it, one word so that the two belong together
    static constexpr uint32_t more(uint32_t word, uint32_t at) { return at << 8 | ((word + 1) & 255); }

    bool on = false;
    uint16_t perMinute = 0;   // 0: not known yet; the last one's when it has stopped
    uint32_t count = 0;       // since it came on, or since again()

    // The main loop's, at every pass. True: something a page shows has changed. `likely`: how fast it goes before it is measured, for what Folly sends
    bool look(uint32_t word, uint32_t ms, uint32_t likely = 0) {
        const uint8_t come = (uint8_t)(word - last_);
        last_ = (uint8_t)word;
        if (!come) {
            if (!on || ms - at_ < (perMinute ? 150000u / perMinute + 100 : kGone)) return false;   // (two and a half times what lies between two, once that is known)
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
        if (const uint32_t gone = ((word >> 8) - from_) & 0xffffff; gone >= kFine * (exact_ ? kWindow : kFirst)) {   // (from one arrival to another, so a slow pulse is measured as well as a tick)
            const uint32_t fast = (uint32_t)(((uint64_t)counted_ * (60000u * kFine * kParts) + gone / 2) / gone), off = fast > exact_ ? fast - exact_ : exact_ - fast;
            if (!whole_ || off > exact_ / 250) exact_ = fast;   // (a steady clock between two numbers keeps the one it has: it is measured to a part in a thousand)
            whole_ = gone >= kFine * kWindow;
            const uint32_t round = (exact_ + kParts / 2) / kParts;
            perMinute = (uint16_t)(round > 0xffff ? 0xffff : round);
            from_ = word >> 8;
            counted_ = 0;
        }
        return true;
    }
    void again() { first_ = true; }   // a run begins: the next one is its first
    // How many have come, and how far it is to the next, for what runs along a wire
    float at(uint32_t ms) const {
        const float part = (float)(ms - at_) * (float)perMinute / 60000.0f;
        return (float)count + (part < 1.0f ? part : 1.0f);
    }

private:
    static constexpr uint32_t kParts = 16;
    uint8_t last_ = 0;
    bool first_ = false, whole_ = false;   // whole_: measured over a whole window, not the first short one
    uint32_t at_ = 0, from_ = 0, counted_ = 0, exact_ = 0;   // exact_: a minute's, in sixteenths
};

}  // namespace app

#endif
