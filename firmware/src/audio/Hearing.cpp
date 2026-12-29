#include "audio/Hearing.h"

namespace audio {

void Hearing::block(const LineIn& line, int frames, const BarNow& now, int late) {
    float both[LineIn::kMost];
    const float* x = channel_ == Right ? line.right() : line.left();
    if (channel_ == Both) {
        const float* const r = line.right();
        for (int i = 0; i < frames; ++i) both[i] = 0.5f * (x[i] + r[i]);
        x = both;
    }
    strip.block(x, frames, now, late);
    marks.block(strip, x, frames);
}

}   // namespace audio
