// How loud a song plays: what the next one is matched to when it comes in on the bar (app/SongSwap.h matches()), and what a save keeps of it
// (Project::loud). The power of the mix over 60 Hz in windows of 0.4 s, averaged over the last half minute; a window 8 dB under that average (a
// break, a stop) is left out. Within 1 dB of LUFS over the last 30 s on ten songs (audits/set-2-1222).
#pragma once
#include <math.h>
#include <stdint.h>

namespace audio {

class Loudness {
   public:
    void prepare(float sr) {
        keep_ = 1.0f - expf(-6.2832f * kLowHz * kStride / sr);   // count-ok: two pi
        windowN_ = (int)(sr * kWindowS / kStride);
        forget();
    }
    void forget() { sum_ = avg_ = 0.0f; n_ = windows_ = 0; }
    // the mix as it goes out; `gain`: what the match put on it. True: value() is new
    bool take(const float* l, const float* r, int frames, float gain) {
        float a = low_[0], b = low_[1], sum = sum_;
        for (int i = 0; i < frames; i += kStride) {   // (one frame in four has the same power)
            a += keep_ * (l[i] - a);
            b += keep_ * (r[i] - b);
            const float x = l[i] - a, y = r[i] - b;
            sum += x * x + y * y;
        }
        low_[0] = a;
        low_[1] = b;
        sum_ = sum;
        n_ += (frames + kStride - 1) / kStride;
        return n_ >= windowN_ && window(gain);
    }
    uint8_t value() const {   // quarter dB below full scale; 0: not enough heard yet
        if (windows_ < kEnough) return 0;
        const float q = -40.0f * log10f(avg_);
        return q < 1.0f ? 1 : q > 255.0f ? 255 : (uint8_t)(q + 0.5f);
    }

   private:
    static constexpr int kStride = 4, kEnough = 15, kMost = 75;   // windows: 6 s before it says anything, 30 s remembered
    static constexpr float kLowHz = 60.0f, kWindowS = 0.4f, kLeast = 1e-6f, kUnder = 0.16f;   // -60 dB; -8 dB
    __attribute__((noinline)) bool window(float gain) {
        const float p = sum_ / ((float)n_ * gain * gain);
        sum_ = 0.0f;
        n_ = 0;
        if (p < kLeast || p < avg_ * kUnder) return false;
        if (windows_ < kMost) ++windows_;
        avg_ += (p - avg_) / (float)windows_;
        return true;
    }
    float keep_ = 0.0f, low_[2] = {}, sum_ = 0.0f, avg_ = 0.0f;   // count-ok: left and right
    int windowN_ = 1, n_ = 0, windows_ = 0;
};

}  // namespace audio
