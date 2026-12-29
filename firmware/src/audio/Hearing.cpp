#include "audio/Hearing.h"

#include <string.h>

namespace audio {

void Hearing::block(const LineIn& line, const float* lane, int frames, const BarNow& now, int late) {
    float both[LineIn::kMost];
    const uint8_t source = source_;
    const float* x = channel_ == Right ? line.right() : line.left();
    if (source == Lane) {
        late = 0;
        if (!lane) memset(both, 0, sizeof both);
        x = lane ? lane : both;
    } else if (channel_ == Both) {
        const float* const r = line.right();
        for (int i = 0; i < frames; ++i) both[i] = 0.5f * (x[i] + r[i]);
        x = both;
    }
    strip.block(x, frames, now, late);
    marks.block(strip, x, frames);
}

}   // namespace audio
