#ifndef __GFX_TRACE_H
#define __GFX_TRACE_H

#include <stdint.h>

// A lane's waveform as the eye can read it: a few of its cycles, held still. It begins each picture where the sound looks most like the last one drawn, so a
// note stands and only changes as its tone does. What never repeats (a chord, a noise) is taken once a hit and then about once a beat, and crossed over.
// Its height is kept apart (`tall`), by loudness as the ear has it. For the main loop; it works in gColumns (gfx/WaveScratch.h).
namespace gfx {

class Trace {
   public:
    static constexpr int kPoints = 161;   // across the page, one every 6 px
    void begin();                         // from silence
    void other();                         // another lane: the last shape stands until the new sound has one
    // `ring`: spectrum::kSamples of a lane's sound at spectrum::kRate, the oldest at `head`; `dtMs` since the last picture
    void hear(const int16_t* ring, int head, float dtMs);
    float at(int x) const;                // the shape at a pixel column, -1..1
    float tall() const { return has_ ? tall_ : 0.0f; }   // 0..1
    float bright() const { return bright_; }             // 0..1: it sounds

   private:
    static constexpr int kLook = 96;      // of the shape last drawn, to find it again
    float period_, window_, top_, tall_, bright_, way_, waitMs_, heldMs_;   // period_, window_: samples; way_: how far it goes to its goal in a thirtieth of a second
    int16_t shape_[kPoints], goal_[kPoints], look_[kLook];
    bool has_, struck_;
};

// How much of the way to where it is going a value has gone after `dtMs`, when it goes most of it in `tauMs`
float eased(float dtMs, float tauMs);

}  // namespace gfx

#endif
