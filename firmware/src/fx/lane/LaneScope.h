#pragma once
#include <atomic>
#include <stdint.h>

#include "core/capacity/Voices.h"
#include "app/FxSettings.h"

// The last kSamples of each lane and of the mix at half the rate, mono, for the pages' pictures (gfx/Spectrum.h). A
// lane is taken before its fader and PUMP, the mix before MAIN. The audio interrupt writes while the main loop reads: a
// few of the oldest samples may be new ones, where a spectrum's window is near nothing.
namespace fx {
namespace lane {

class LaneScope {
   public:
    static constexpr int kSamples = 2048, kLanes = app::kFxParts, kMix = kLanes, kRings = kLanes + 1;
    // boot only: 45 KB, SDRAM on the board
    void init(float sampleRate) {
        sr_ = sampleRate;
        if (!ring_) ring_ = new int16_t[kRings][kSamples];
    }
    ~LaneScope() { delete[] ring_; }

    // ---- main loop
    void ask();   // runs for kRest more. After a rest it starts from silence
    // the lane's own trim, as many sounds run over full scale before it
    void level(int i, float gain) { gain_[i] = gain; }
    const int16_t* ring(int i, int& head) const {
        head = head_;
        return ring_[i];
    }   // the oldest sample is at `head`
    float loud(int i) const { return loud_[i]; }

    // ---- audio interrupt
    bool running(int n);   // once a block, before the rest
    void take(int i, const float* l, const float* r, int n);   // n: even
    void close(int n);   // the rings not taken get silence; on to the next stretch

   private:
    static constexpr float kRest = 0.5f, kFall = 0.13f;   // seconds: from the last look; to 1/e (20 dB in 0.3 s)
    int16_t (*ring_)[kSamples] = nullptr;
    float sr_ = 44100.0f;
    std::atomic<bool> on_{false}, asked_{false};   // on_: once set the rings are the interrupt's, until it clears it
    volatile int head_ = 0;
    int left_ = 0;
    float keep_ = 0.0f;
    uint32_t taken_ = 0;   // a bit per ring written in this stretch
    uint16_t quiet_[kRings] = {};   // samples of silence at its end, up to kSamples: then nothing is left to write
    volatile float gain_[kRings];   // ask() starts them at 1
    volatile float loud_[kRings] = {};
};

}   // namespace lane
}   // namespace fx
