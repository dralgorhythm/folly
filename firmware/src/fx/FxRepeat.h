#ifndef __FX_REPEAT_H
#define __FX_REPEAT_H

#include <stdint.h>

#include <vector>

#include "fx/FxUtil.h"

// REPEAT (design 12.2, T23): the punch slot's beat repeat. While the slot holds REPEAT the mix is written into one stereo int16 ring (the
// last 1.5 s: a quarter at 40 BPM). Turning the knob right of the centre grabs the slice that just played and loops it: a quarter, an
// eighth, a sixteenth, a thirty-second, by where the knob sits. Left of the centre is the same four as triplets (two thirds as long; Jordan
// 2026-12-20). Turning further while it loops rolls to the shorter slice from the same grab point; the centre lets go and the mix comes
// straight back.
//
// One crossfade (kFade) covers every seam: the grab (dry to the loop), each wrap (the head restarts kFade before the grab point, so it runs
// into the slice through the audio that led into it), a roll to a shorter slice, and the release (the loop to dry). The ring stops
// recording while a slice loops, so a long hold never writes over it.
namespace fx {

class FxRepeat {
   public:
    static constexpr float kMaxSec = 1.5f;   // a quarter at 40 BPM (lim::kBpm.lo)
    static constexpr int kFade = 64;         // count-ok: samples per crossfade (1.5 ms at 44.1 kHz)
    enum Stop { OFF = 0, QUARTER, EIGHTH, SIXTEENTH, THIRTYSECOND, STOPS };

    void prepare(float sampleRate);   // allocates the ring: boot only
    void set(int amount, int bpm);    // amount -1000..1000 (right of the dead zone repeats); bpm lim::kBpm
    void process(float* l, float* r, int n);   // in place on the mix
    void reset();                     // forgets what was recorded (main loop only: it writes the whole ring)
    void stop() { want_ = stop_ = OFF; wantT_ = false; xf_ = 0; }   // at once, with no fade (a model change)
    bool looping() const { return stop_ != OFF || xf_ > 0; }
    static constexpr int kDead = 10;    // the knob's rest at the centre, as COLOUR's FILTER (engines/Colour.cpp)
    static constexpr int kFull = 1000;  // the knob's end
    // the knob's stop (either side); here, so the FX page draws the slices without the stage
    static int stopOf(int amount) {
        if (amount < 0) amount = -amount;
        if (amount <= kDead) return OFF;
        const int s = QUARTER + (amount - kDead - 1) * (STOPS - QUARTER) / (kFull - kDead);
        return s >= STOPS ? STOPS - 1 : s;
    }
    static bool tripletOf(int amount);   // left of the centre: the stop's triplet
    int sliceLen() const { return len_; }
    int16_t* ring() { return ring_.data(); }   // TAPE's too (fx/FxTape.h): one model holds the slot at a time
    int frames() const { return size_; }

   private:
    int sliceFor(int stop, bool triplet) const;   // samples
    int at(int i) const { return i < 0 ? i + size_ : i >= size_ ? i - size_ : i; }
    std::vector<int16_t> ring_;       // L, R interleaved
    int size_ = 0, w_ = 0;            // frames; the write position
    float sr_ = 44100.0f;
    int bpm_ = 120, want_ = OFF, stop_ = OFF;
    bool wantT_ = false;              // the knob asks for a triplet
    int g_ = 0, len_ = 0, p_ = 0;     // the grab point (the slice's first frame), its length, the head's place in it (from -kFade)
    // the crossfade: kFade samples from the old source (the old head at oldPos_, or the dry mix when oldDry_) to the new
    int xf_ = 0, oldPos_ = 0;
    bool oldDry_ = false;
};

}  // namespace fx

#endif
