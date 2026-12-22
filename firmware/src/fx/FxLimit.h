#ifndef __FX_LIMIT_H
#define __FX_LIMIT_H

// The master limiter (design 12.1, M17): the last thing the mix goes through, after MAIN. Up to the knee nothing happens, bit for bit. Over it
// the gain comes down along the same soft curve as ever, but read from the peak's envelope instead of from each sample: the mix is turned
// down and let back up, where the bare curve bent every wave that crossed the knee for as long as it was loud.
//
// The attack is the sample itself, so nothing gets past and the mix is not delayed (a look-ahead would delay every key you play). The first
// swing over the knee is therefore still rounded, as before; the ones after it are clean. The envelope then holds for half a turn of 33 Hz,
// so a bass note's own wave does not work the gain, and lets go. Left and right share one gain: a loud side never moves the picture.
namespace fx {

class FxLimit {
   public:
    static constexpr float kKnee = 0.8f;         // -1.9 dBFS
    static constexpr float kHoldMs = 15.0f, kReleaseMs = 60.0f;
    static constexpr float kMost = 64.0f;        // the envelope's end (+36 dB): a bad sample cannot hold the mix down for good

    void prepare(float sr);
    void reset() { env_ = 0.0f; hold_ = 0; }
    // the mix times `gain` (MAIN), limited, in place; the output's peaks are raised into pl and pr (the meters)
    void process(float* l, float* r, int n, float gain, float& pl, float& pr);
    float envelope() const { return env_; }      // (tests) 0: at rest

    // The curve: what a peak `a` over the knee comes out as (never past 1), over `a`
    static float gainAt(float a) {
        const float e = 5.0f * (a - kKnee);      // knee + x / (1 + 5 x), x the part over it
        return (kKnee + e) / ((1.0f + e) * a);
    }

   private:
    void turnDown(float* l, float* r, int n);
    float env_ = 0.0f, keep_ = 1.0f;             // the peak being held or let go; its fall per sample
    int hold_ = 0, holdN_ = 0;                   // samples left before it falls
};

}  // namespace fx

#endif
