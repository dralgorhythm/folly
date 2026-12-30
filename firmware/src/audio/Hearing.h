#pragma once
#include <stdint.h>

#include "audio/LineIn.h"
#include "audio/Marks.h"
#include "audio/Strip.h"

// What Folly listens to all the time: the source, and the strip and the marks made of it. Both hosts: audio/Turn.h.
namespace audio {

class Hearing {
   public:
    enum Source : uint8_t { Nothing, Line, Lane };
    enum Channel : uint8_t { Both, Left, Right };   // as Recorder's

    // Main loop, with the audio held
    void init(int16_t* own, uint32_t rate) {
        strip.init(own, rate);
        marks.init((float)rate);
    }
    // Main loop. The host wants LineIn for as long as the source is Line (LineIn::Strip)
    void listen(Source s, Channel c) {
        strip.gate(s == Line);
        strip.ofLane(s == Lane);
        strip.cancel(false);
        channel_ = c, source_ = s;
    }
    bool on() const { return source_ != Nothing; }
    bool on(Source s) const { return source_ == s; }

    // Audio interrupt, while on(), after the line input had the block. `now`: the bar line of the block last rendered.
    // `late`: samples from there to its sound in this one, 0 for a lane. `lane`: AudioRenderer::heardLane().
    void block(const LineIn& line, const float* lane, int frames, const BarNow& now, int late);

    Strip strip;
    Marks marks;

   private:
    static constexpr uint32_t kLong = 16384;   // samples: 0.37 s
    void compare(float sum, float apart, int frames);
    float sum_ = 0.0f, apart_ = 0.0f;   // the energy of both sides together, and of what they differ by
    uint32_t seen_ = 0;
    volatile uint8_t source_ = Nothing, channel_ = Both;
};

}   // namespace audio
