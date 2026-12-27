#ifndef __FX_TAPE_H
#define __FX_TAPE_H

#include <stdint.h>

#include "fx/FxUtil.h"

// TAPE: PUNCH's tape machine, one read head behind the write head of REPEAT's ring. Left of the centre the tape stops, over REPEAT's note lengths
// each twice as long, and stays silent until the knob is let go. Right of it, wow and flutter, to about a semitone.
// At the centre it records nothing: a head that starts at the write head and only falls behind never reads what came before.
namespace fx {

class FxTape {
   public:
    static constexpr int kFade = 64;             // count-ok: samples per crossfade, as REPEAT's
    static constexpr float kWowHz = 0.8f, kFlutterHz = 6.3f;
    static constexpr float kWow = 0.05f, kFlutter = 0.006f;
    static constexpr float kGlideMs = 150.0f;    // a faster glide of the depth would yelp

    void prepare(float sampleRate, int16_t* ring, int frames);
    void set(int amount, int bpm);               // amount -1000..1000; bpm lim::kBpm
    void process(float* l, float* r, int n);     // in place
    void stop();                                 // at once, no fade
    bool running() const { return mode_ != OFF || want_ != OFF; }
    float speed() const { return speed_; }       // for tests; 1: as it came in
    int lag() const { return lag_; }             // for tests; samples behind the mix

   private:
    enum Mode : uint8_t { OFF, STOP, WOBBLE, LEAVE };
    void steer(int n);
    float wobbleLag(int n);
    int at(int i) const { return i < 0 ? i + size_ : i; }
    int16_t* ring_ = nullptr;                    // L, R interleaved
    int size_ = 0, w_ = 0;                       // frames; the write position
    float sr_ = 44100.0f;
    Mode mode_ = OFF, want_ = OFF;
    int lag_ = 0;                                // whole samples behind the write head, and the rest
    float part_ = 0.0f, slope_ = 0.0f;           // slope_: how much further behind it falls each sample (1 - speed)
    float speed_ = 1.0f, brake_ = 0.0f;          // STOP: the tape's speed, and its loss per sample
    Ramp depth_;
    float wow_ = 0.0f, drift_ = 0.0f, flutter_ = 0.0f;   // phases, -1..1
    int xf_ = 0;
};

}  // namespace fx

#endif
