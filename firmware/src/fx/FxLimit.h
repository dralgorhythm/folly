#ifndef __FX_LIMIT_H
#define __FX_LIMIT_H

// The master limiter, last in the mix. Up to the knee nothing happens, bit for bit; over it the gain follows the peak's
// envelope. No look-ahead, which would delay the keys. The hold is half a turn of 33 Hz, so a bass note's own wave does
// not work the gain.
namespace fx {

class FxLimit {
   public:
    static constexpr float kKnee = 0.8f;   // -1.9 dBFS
    static constexpr float kHoldMs = 15.0f, kReleaseMs = 60.0f;
    static constexpr float kMost = 64.0f;   // +36 dB: a bad sample can't hold the mix down for good

    void prepare(float sr);
    void reset() {
        env_ = 0.0f;
        hold_ = 0;
    }
    // The mix times `gain` (MAIN), limited, in place; raises pl and pr to the output's peaks
    void process(float* l, float* r, int n, float gain, float& pl, float& pr);
    float envelope() const { return env_; }   // for tests; 0: at rest

    // a peak `a` over the knee comes out as this times `a`, never past 1
    static float gainAt(float a) {
        const float e = 5.0f * (a - kKnee);   // knee + x / (1 + 5 x), x the part over it
        return (kKnee + e) / ((1.0f + e) * a);
    }

   private:
    void turnDown(float* l, float* r, int n);
    float env_ = 0.0f, keep_ = 1.0f;   // the peak held; its fall a sample
    int hold_ = 0, holdN_ = 0;
};

}   // namespace fx

#endif
