#pragma once
#include <stdint.h>

namespace audio {
class Strip;
}

namespace gfx {

// The whole bars played last, or a take, as REC's page lays them out: a place a bar, eight at most, or an eighth of the
// time each when it isn't in bars. In each place the sounds that began there. Main loop only.
class Shelf {
   public:
    static constexpr int kPlaces = 8, kMost = 12, kSteps = 16;
    struct Thing {
        uint8_t at;   // eighths of a step
        uint8_t lasts;   // steps, for a held one; 0: short
        uint8_t band : 2, size : 2;   // as on the bench (gfx/Bench.h)
    };
    struct Bar {
        Thing thing[kMost];
        uint8_t n;
    };

    // What the dot would keep. With the audio held; read() after it
    void hear(const audio::Strip* strip, bool playing);
    void read(const audio::Strip* strip);
    // A take. `places` 0: not in bars
    void read(const int16_t* data, uint32_t frames, uint32_t rate, uint32_t span, int places);
    void keepLast(int n);   // the newest `n` places

    int count() const { return n_; }
    const Bar& operator[](int i) const { return bar_[i]; }
    bool inBars() const { return inBars_; }
    uint32_t wide() const { return wide_; }   // frames a place

   private:
    struct Heard {
        uint32_t at;
        float loud;
        uint8_t band;
    } heard_[64];
    void put(int place, float at, float loud, int band);
    Bar bar_[kPlaces] = {};
    uint32_t line_[kPlaces + 1] = {};
    uint32_t wide_ = 0;
    int n_ = 0, nHeard_ = 0;
    bool inBars_ = false;
};

}   // namespace gfx
