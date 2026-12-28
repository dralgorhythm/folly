#ifndef __CODEC_SETTLE_H
#define __CODEC_SETTLE_H

#include <stdint.h>

// The codec's waits as times to look at, in place of HAL_Delay: what is due next, asked every pass of the main loop.
// Dac.cpp does the register writes; this only keeps the clock, so the host can test it.
namespace codec {

enum class Due : uint8_t { Nothing, Outputs, LineInDigital, LineInOpen };

class Settle {
   public:
    // the reference voltage's slow ramp (SMALL_POP): the outputs must stay muted until it is up
    static constexpr uint32_t kVagMs = 400;
    // an unmute that did not hold is tried again: a lost write must not mean a silent board
    static constexpr uint32_t kRetryMs = 100;
    // the first time the line input also charges its coupling capacitors
    static constexpr uint32_t kLineFirstMs = 400;
    static constexpr uint32_t kLineMs = 100, kDigitalMs = 50;

    void poweredOn(uint32_t ms) {
        muted_ = true;
        outFrom_ = ms;
        outWait_ = kVagMs;
    }
    void stillMuted(uint32_t ms) {
        muted_ = true;
        outFrom_ = ms;
        outWait_ = kRetryMs;
    }
    void lineInOn(uint32_t ms) {
        line_ = Due::LineInDigital;
        lineFrom_ = ms;
        lineWait_ = charged_ ? kLineMs : kLineFirstMs;
    }
    void lineInOff() { line_ = Due::Nothing; }
    bool lineInSettles() const { return line_ != Due::Nothing; }

    // Each one is handed out once. `ms` may be older than the start of a wait: a pass takes its time before the hands
    // act.
    Due due(uint32_t ms) {
        if (muted_ && over(ms, outFrom_, outWait_)) {
            muted_ = false;
            return Due::Outputs;
        }
        if (line_ == Due::Nothing || !over(ms, lineFrom_, lineWait_)) return Due::Nothing;
        const Due d = line_;
        line_ = d == Due::LineInDigital ? Due::LineInOpen : Due::Nothing;
        lineFrom_ = ms;
        lineWait_ = kDigitalMs;
        charged_ = true;   // only once the wait is over: a page left sooner starts the long one again
        return d;
    }

   private:
    static bool over(uint32_t ms, uint32_t from, uint32_t wait) { return (int32_t)(ms - from) >= (int32_t)wait; }
    bool muted_ = false, charged_ = false;
    Due line_ = Due::Nothing;
    uint32_t outFrom_ = 0, outWait_ = 0, lineFrom_ = 0, lineWait_ = 0;
};

}   // namespace codec

#endif
