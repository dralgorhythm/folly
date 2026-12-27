#ifndef __FX_REPEAT_H
#define __FX_REPEAT_H

#include <stdint.h>

#include <vector>

#include "fx/FxUtil.h"

// REPEAT: PUNCH's beat repeat. The mix is written into one stereo int16 ring. Right of the centre it loops the slice that just played, a quarter to a
// thirty-second; left, the same as triplets. A slice begins on the newest hit with a whole slice behind it and is brought to within kOver and kUnder of the
// mix's level. A further turn rolls to a shorter slice from the same grab point, or from a newer hit if that one is near silent.
// Every seam is one crossfade (kFade). The ring stops recording while a slice loops, so a hold never writes over it.
namespace fx {

class FxRepeat {
   public:
    static constexpr float kMaxSec = 1.5f;   // a quarter at 40 BPM
    static constexpr int kFade = 64;         // count-ok: samples per crossfade (1.5 ms at 44.1 kHz)
    enum Stop { OFF = 0, QUARTER, EIGHTH, SIXTEENTH, THIRTYSECOND, STOPS };

    void prepare(float sampleRate);   // allocates the ring: boot only
    void hit(int offset);             // a note starts `offset` samples into the coming process()
    static constexpr float kOver = 1.2f, kUnder = 0.5f, kMostLift = 4.0f;   // against the mix's level: 1.5 dB over at most, 6 under, lifted by 12 at most
    void set(int amount, int bpm);    // amount -1000..1000, bpm lim::kBpm
    void process(float* l, float* r, int n);   // in place
    void reset();                     // main loop only: it writes the whole ring
    void stop() { want_ = stop_ = OFF; wantT_ = false; xf_ = 0; nPosted_ = 0; forget(); }   // at once, no fade, and forgets what it held: TAPE writes in the same ring
    bool looping() const { return stop_ != OFF || xf_ > 0; }
    static constexpr int kDead = 10;    // the knob's rest at the centre, as COLOUR's FILTER
    static constexpr int kFull = 1000;
    static int stopOf(int amount) {
        if (amount < 0) amount = -amount;
        if (amount <= kDead) return OFF;
        const int s = QUARTER + (amount - kDead - 1) * (STOPS - QUARTER) / (kFull - kDead);
        return s >= STOPS ? STOPS - 1 : s;
    }
    static bool tripletOf(int amount);
    int sliceLen() const { return len_; }
    int16_t* ring() { return ring_.data(); }   // TAPE's too: one model holds PUNCH at a time
    int frames() const { return size_; }

   private:
    int sliceFor(int stop, bool triplet) const;   // samples
    void record(const float* l, const float* r, int n);
    float level(uint32_t from, int len) const;   // the mean square recorded there, in cum_'s units
    int longest() const { return size_ - 2 * kFade - 1; }
    bool ready() const;
    void forget() { rec_ = nMarks_ = began_ = 0; sound_ = kLongAgo; }
    static constexpr uint32_t kLongAgo = 1u << 31;
    uint32_t began_ = 0, sound_ = kLongAgo;   // the first and last sound recorded, counted as rec_
    void pick(int len, bool keep);   // sets from_, g_, len_, gain_ and p_
    int at(int i) const { return i < 0 ? i + size_ : i >= size_ ? i - size_ : i; }
    std::vector<int16_t> ring_;       // L, R interleaved
    // A running sum of squares at each bucket's start; it may wrap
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
    bool wantT_ = false;
    int g_ = 0, len_ = 0, p_ = 0;     // the slice's first frame, its length, the head's place in it (from -kFade)
    // From the old head at oldPos_, or from the dry mix when oldDry_
    int xf_ = 0, oldPos_ = 0;
    bool oldDry_ = false;
};

}  // namespace fx

#endif
