#pragma once
#include <stdint.h>

#include "gfx/Icing.h"

namespace audio {
class Strip;
}

namespace gfx {

// The whole bars played last, or a take, as REC's page lays them out: a place a bar, eight at most, or an eighth of the
// time each when it isn't in bars. Read a little each picture, a third of a bar at most. Main loop only.
class Shelf {
   public:
    static constexpr int kPlaces = 8;

    // What the dot would keep. With the audio held; read() after it
    void hear(const audio::Strip* strip, bool playing);
    void read(const audio::Strip* strip);
    // A take. `places` 0: not in bars. `whole`: how loud 32767 is in it
    void read(const int16_t* data, uint32_t frames, uint32_t rate, uint32_t span, int places, float whole = 1.0f);
    void keepLast(int n);   // the newest `n` places

    int count() const { return n_; }
    const Icing& operator[](int i) const { return bar_[i]; }
    int filled(int i) const { return cols_[i]; }   // its columns that are read
    bool inBars() const { return inBars_; }
    uint32_t wide() const { return wide_; }   // frames a place

   private:
    void drop(int to, int from);
    template <class At, class Whole>
    void fill(uint32_t rate, uint32_t frames, At&& at, Whole&& whole);
    Icing bar_[kPlaces] = {};
    uint32_t line_[kPlaces + 1] = {}, begins_[kPlaces] = {}, wide_ = 0, was_ = 0;
    uint32_t end_ = 0;   // of what was heard, from line_[0]
    const int16_t* data_ = nullptr;   // the take on it; null: the strip's
    uint16_t cols_[kPlaces] = {};
    Held held_[kPlaces];
    int n_ = 0;
    bool inBars_ = false;
};

}   // namespace gfx
