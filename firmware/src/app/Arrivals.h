// What comes in on a socket, seen by the main loop: the audio interrupt only counts (Transport::ticksIn, pulsesIn), and from two counts and the time
// between them CABLES says that a clock is there and how fast, whether or not Folly follows it.
#ifndef FOLLY_APP_ARRIVALS_H
#define FOLLY_APP_ARRIVALS_H

#include <stdint.h>

namespace app {

struct Arrivals {
    static constexpr uint32_t kGone = 2100, kFirst = 400, kWindow = 2000;   // ms. kGone, before the speed is known: a little over the slowest there is, a pulse a beat at 30 BPM

    bool on = false;
    uint16_t perMinute = 0;   // 0: not known yet; the last one's when it has stopped
    uint32_t count = 0;       // since it came on

    // The main loop's, at every pass. True: something a page shows has changed
    bool look(uint8_t now, uint32_t ms) {
        const uint8_t more = (uint8_t)(now - last_);
        last_ = now;
        if (!more) {
            if (!on || ms - at_ < (perMinute ? 150000u / perMinute + 100 : kGone)) return false;   // (two and a half times what lies between two, once that is known)
            on = false;
            return true;
        }
        at_ = ms;
        if (!on) {
            on = true;
            count = counted_ = 0;
            perMinute = 0;
            from_ = ms;
            return true;
        }
        count += more;
        counted_ += more;
        if (const uint32_t gone = ms - from_; gone >= (perMinute ? kWindow : kFirst)) {   // (from one arrival to another, so a slow pulse is measured as well as a tick)
            const uint32_t fast = (counted_ * 60000u + gone / 2) / gone;
            perMinute = (uint16_t)(fast > 0xffff ? 0xffff : fast);
            from_ = ms;
            counted_ = 0;
        }
        return true;
    }
    // How many have come, and how far it is to the next, for what runs along a wire
    float at(uint32_t ms) const {
        const float part = (float)(ms - at_) * (float)perMinute / 60000.0f;
        return (float)count + (part < 1.0f ? part : 1.0f);
    }

private:
    uint8_t last_ = 0;
    uint32_t at_ = 0, from_ = 0, counted_ = 0;
};

}  // namespace app

#endif
