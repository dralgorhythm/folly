#ifndef __FX_TAPE_H
#define __FX_TAPE_H

#include <stdint.h>

#include "fx/FxUtil.h"

// TAPE (design 12.1, M17): the punch slot's tape machine. One read head behind the write head of the punch slot's ring, and one number that
// moves it: how much slower than the mix the tape runs. Left of the centre the tape stops: the pitch falls to nothing in a half, a quarter,
// an eighth or a sixteenth (REPEAT's stops, each twice as long), and it stays silent until the knob is let go. Turning further while it
// falls brakes harder. Right of the centre it wobbles: a slow uneven wow and a little flutter, deeper as the knob turns, to about a semitone.
//
// The centre records nothing and costs nothing: a head that starts at the write head and only falls behind never reads what came before it.
// Dry to tape and back is one crossfade (kFade); a wobble first glides home, so its pitch bends back rather than jumping.
namespace fx {

class FxTape {
   public:
    static constexpr int kFade = 64;             // count-ok: samples per crossfade, as REPEAT's
    static constexpr float kWowHz = 0.8f, kFlutterHz = 6.3f;
    static constexpr float kWow = 0.05f, kFlutter = 0.006f;   // the most each bends the speed by, the knob at its end
    static constexpr float kGlideMs = 150.0f;    // the depth's glide: the head moves by it, so a faster one would yelp

    void prepare(float sampleRate, int16_t* ring, int frames);   // the ring is REPEAT's (one model holds the slot at a time)
    void set(int amount, int bpm);               // amount -1000..1000; bpm lim::kBpm
    void process(float* l, float* r, int n);     // in place on the mix
    void stop();                                 // at once, with no fade (a model change)
    bool running() const { return mode_ != OFF || want_ != OFF; }
    float speed() const { return speed_; }       // (tests) 1: as it came in
    int lag() const { return lag_; }             // (tests) samples behind the mix

   private:
    enum Mode : uint8_t { OFF, STOP, WOBBLE, LEAVE };
    void steer(int n);
    float wobbleLag(int n);
    int at(int i) const { return i < 0 ? i + size_ : i; }
    int16_t* ring_ = nullptr;                    // L, R interleaved
    int size_ = 0, w_ = 0;                       // frames; the write position
    float sr_ = 44100.0f;
    Mode mode_ = OFF, want_ = OFF;
    int lag_ = 0;                                // the head: whole samples behind the write head, and the rest
    float part_ = 0.0f, slope_ = 0.0f;           // slope_: how much further behind it falls each sample (1 - speed)
    float speed_ = 1.0f, brake_ = 0.0f;          // STOP: the tape's speed, and what it loses a sample
    Ramp depth_;                                 // WOBBLE: 0..1, glided
    float wow_ = 0.0f, drift_ = 0.0f, flutter_ = 0.0f;   // phases, -1..1
    int xf_ = 0;                                 // samples of the crossfade left
};

}  // namespace fx

#endif
