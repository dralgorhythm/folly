#pragma once
#include <stdint.h>

// The line input's sound, clean, for whoever reads it. The converter runs while anybody wants it: it adds a little
// hiss, so it is off otherwise.
namespace audio {

class LineIn {
   public:
    enum User : uint8_t { Page = 1 };   // REC's page; a bit each

    // Main loop. The host switches its converter to on() afterwards.
    void want(User u, bool yes) { users_ = (uint8_t)(yes ? users_ | u : users_ & ~u); }
    bool on() const { return users_ != 0; }

    // Audio interrupt, once a block and before its readers, while on(). `rx`: the codec's words, left then right.
    void block(const uint32_t* rx, int frames) {
        for (int i = 0; i < frames; ++i) {
            left_[i] = l_.next(rx[2 * i]);
            right_[i] = r_.next(rx[2 * i + 1]);
        }
    }
    // This block's. Not to be read while off.
    const float* left() const { return left_; }
    const float* right() const { return right_; }

    static constexpr int kMost = 64;   // frames a block

   private:
    struct Side {   // a high-pass at about 5 Hz, for the converter's DC
        float in = 0.0f, out = 0.0f;
        float next(uint32_t word) {
            const float x = (float)(int32_t)word * (1.0f / 2147483648.0f);
            out = x - in + 0.9993f * out;
            in = x;
            return out;
        }
    };
    float left_[kMost] = {}, right_[kMost] = {};
    Side l_, r_;
    volatile uint8_t users_ = 0;
};

}   // namespace audio
