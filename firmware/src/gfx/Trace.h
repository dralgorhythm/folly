#ifndef __GFX_TRACE_H
#define __GFX_TRACE_H

#include <stdint.h>

// A lane's waveform, a few of its cycles, held still: it begins each picture where the sound looks most like the last
// one drawn. What never repeats is taken once a hit and then about once a beat, and crossed over. For the main loop; it
// works in gColumns (gfx/WaveScratch.h).
namespace gfx {

class Trace {
   public:
    static constexpr int kPoints = 161;   // across the page, one every 6 px
    void begin();
    void other();   // another lane: the last shape stands until the new sound has one
    // `ring`: spectrum::kSamples at spectrum::kRate, the oldest at `head`; `dtMs` since the last picture.
    void hear(const int16_t* ring, int head, float dtMs);
    void across(int16_t* y, float high) const;   // a value a pixel column, `high` standing for 1
    float tall() const { return has_ ? tall_ : 0.0f; }   // 0..1, by loudness as the ear has it
    float bright() const { return bright_; }   // 0..1: it sounds

   private:
    static constexpr int kLook = 96;   // of the shape last drawn, to find it again
    // period_, window_: samples; way_: how far it goes to its goal in a thirtieth of a second
    float period_, window_, top_, tall_, bright_, way_, waitMs_, heldMs_;
    int16_t shape_[kPoints], goal_[kPoints], look_[kLook];
    bool has_, struck_;
};

// How much of the way a value has gone after `dtMs`, when it goes most of it in `tauMs`.
float eased(float dtMs, float tauMs);

}   // namespace gfx

#endif
