#pragma once
#include <atomic>
#include <stdint.h>

#include "core/capacity/Voices.h"
#include "app/FxSettings.h"

// The sound of each lane and of the mix as a picture reads it (gfx/Spectrum.h): the last kSamples at half the rate, mono, 16 bits, and how loud it is.
// A lane is taken after its amp and its slots and before its fader and PUMP; the mix after the whole section, before MAIN.
// The audio interrupt writes, the main loop reads while it does: in the time a page takes to read a ring, a few of its oldest samples may be new
// ones, where the window a spectrum is taken through is near nothing. Nobody asking: a compare a block.
namespace fx {
namespace lane {

class LaneScope {
   public:
    static constexpr int kSamples = 2048, kLanes = app::kFxParts, kMix = kLanes, kRings = kLanes + 1;   // kMix: the mix's place after the lanes'
    void init(float sampleRate) { sr_ = sampleRate; if (!ring_) ring_ = new int16_t[kRings][kSamples]; }   // boot only: 45 KB, SDRAM on the board
    ~LaneScope() { delete[] ring_; }

    // ---- main loop
    void ask();   // a page looks: keeps it running for kRest more. After a rest it starts from silence
    void level(int i, float gain) { gain_[i] = gain; }   // what a lane is taken at: its sound's own trim, for many a sound runs over full scale before it
    const int16_t* ring(int i, int& head) const { head = head_; return ring_[i]; }   // the oldest sample is at `head`
    float loud(int i) const { return loud_[i]; }   // its peak, 0..1 of full scale and over, falling as MIX's meters do

    // ---- audio interrupt
    bool running(int n);   // once a block, before the rest
    void take(int i, const float* l, const float* r, int n);   // n: even
    void close(int n);     // the others were silent; on to the next stretch

   private:
    static constexpr float kRest = 0.5f, kFall = 0.13f;   // seconds: from the last look; to 1/e (20 dB in 0.3 s)
    int16_t (*ring_)[kSamples] = nullptr;
    float sr_ = 44100.0f;
    std::atomic<bool> on_{false}, asked_{false};   // on_: the interrupt's from the moment it is set, until it clears it
    volatile int head_ = 0;
    int left_ = 0;                   // samples it still runs
    float keep_ = 0.0f;              // how much of loud_ is left after a block
    uint32_t taken_ = 0;             // a bit per ring written in this stretch
    uint16_t quiet_[kRings] = {};    // samples of silence at its end, up to kSamples: then there is nothing left to write
    volatile float gain_[kRings];    // ask() starts them at 1
    volatile float loud_[kRings] = {};
};

}  // namespace lane
}  // namespace fx
