#pragma once
#include <stdint.h>

#include "audio/LineIn.h"
#include "audio/Marks.h"
#include "audio/Strip.h"

// What Folly listens to all the time: the source, and the strip and the marks made of it. Both hosts call block().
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
        channel_ = c, source_ = s;
    }
    bool on() const { return source_ != Nothing; }

    // Audio interrupt, while on(), after the line input had the block. `late`: samples from a bar line to its sound
    // in the input. `lane`: AudioRenderer::heardLane(), which is never late.
    void block(const LineIn& line, const float* lane, int frames, const BarNow& now, int late);

    Strip strip;
    Marks marks;

   private:
    volatile uint8_t source_ = Nothing, channel_ = Both;
};

}   // namespace audio
