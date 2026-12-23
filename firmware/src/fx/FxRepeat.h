#ifndef __FX_REPEAT_H
#define __FX_REPEAT_H

#include <stdint.h>

#include <vector>

#include "fx/FxUtil.h"

// REPEAT (design 12.2, T23): the punch slot's beat repeat. While the slot holds REPEAT the mix is written into one stereo int16 ring (the
// last 1.5 s: a quarter at 40 BPM). Turning the knob right of the centre grabs the slice that just played and loops it: a quarter, an
// eighth, a sixteenth, a thirty-second, by where the knob sits. The slice begins on a hit (the newest one that has a whole slice behind it and
// is not a tail: `hit`), and plays in time with it, so a short one is a sound and not the gap between two; with no hit it is what just played.
// A slice much louder or quieter than the mix has been (a kick's body round and round, a hat alone) is brought to within kOver and kUnder of it. Left of the centre is the same four as triplets (two thirds as long; Jordan
// 2026-12-20). Turning further while it loops rolls to the shorter slice from the same grab point, or a newer hit's when there is next to nothing at that one; the centre lets go and the mix comes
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
    void hit(int offset);             // a note starts `offset` samples into the coming process()
    static constexpr float kOver = 1.2f, kUnder = 0.5f, kMostLift = 4.0f;   // 1.5 dB over the mix at most, 6 under, lifted by 12 at most
    void set(int amount, int bpm);    // amount -1000..1000 (right of the dead zone repeats); bpm lim::kBpm
    void process(float* l, float* r, int n);   // in place on the mix
    void reset();                     // forgets what was recorded (main loop only: it writes the whole ring)
    void stop() { want_ = stop_ = OFF; wantT_ = false; xf_ = 0; nPosted_ = 0; forget(); }   // at once, with no fade, and what it held is no longer counted on (a model change: TAPE writes in the same ring)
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
    void record(const float* l, const float* r, int n);
    float level(uint32_t from, int len) const;   // the mean square recorded there, in cum_'s units
    int longest() const { return size_ - 2 * kFade - 1; }
    bool ready() const;   // a quarter, the longest slice, has gone by since the sound began
    void forget() { rec_ = nMarks_ = began_ = 0; sound_ = kLongAgo; }
    static constexpr uint32_t kLongAgo = 1u << 31;
    uint32_t began_ = 0, sound_ = kLongAgo;   // the first and the last sound recorded, counted as rec_; a rest as long as the ring starts over
    void pick(int len, bool keep);   // where the slice of this length starts, how loud it plays, and where in it the head is now
    int at(int i) const { return i < 0 ? i + size_ : i >= size_ ? i - size_ : i; }
    std::vector<int16_t> ring_;       // L, R interleaved
    // The level of what the ring holds, as a running sum of squares at each bucket's start (a slice's is the difference of two, wraps and all)
    static constexpr int kBucketBits = 7, kBuckets = 1024, kEvery = 4, kSumShift = 8;   // count-ok: 128 frames, more buckets than the ring holds, one frame in four
    std::vector<uint32_t> cum_;
    uint32_t acc_ = 0, rec_ = 0, run_ = 0, from_ = 0;   // the sum so far; frames recorded; frames since the grab; the slice's first frame, counted as rec_
    static constexpr int kMarks = 32, kApart = 256;   // count-ok: the hits remembered, a power of two; closer than 6 ms they are one
    uint32_t mark_[kMarks] = {}, nMarks_ = 0;
    static constexpr int kPosted = 8;   // count-ok: starts told apart in one call
    int16_t posted_[kPosted] = {};
    int nPosted_ = 0;
    float gain_ = 1.0f, oldGain_ = 1.0f;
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
