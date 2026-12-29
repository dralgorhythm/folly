#include "audio/Hearing.h"

#include <string.h>

namespace audio {

static constexpr float kApart = 1e-5f;   // -50 dB: something is played
static constexpr float kLeft = 0.01f;   // 20 dB less than it: next to nothing of it is heard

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
        float sum = 0.0f, apart = 0.0f;
        for (int i = 0; i < frames; ++i) {
            both[i] = 0.5f * (x[i] + r[i]);
            const float d = 0.5f * (x[i] - r[i]);
            sum += both[i] * both[i];
            apart += d * d;
        }
        x = both;
        compare(sum, apart, frames);
    }
    strip.block(x, frames, now, late);
    marks.block(strip, x, frames);
}

// A balanced plug has the sound on one side and the same upside down on the other. No stereo is like that for long.
void Hearing::compare(float sum, float apart, int frames) {
    sum_ += sum, apart_ += apart;
    if ((seen_ += (uint32_t)frames) < kLong) return;
    strip.cancel(apart_ > kApart * (float)kLong && sum_ < apart_ * kLeft);
    sum_ = apart_ = 0.0f;
    seen_ = 0;
}

}   // namespace audio
