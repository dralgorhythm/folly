#ifndef __FX_SPRING_H
#define __FX_SPRING_H

#include <vector>

// The SPRING reverb model (research/effects-models.md): two springs of a tank, each a loop of a delay (the spring's transit time) and a
// chain of stretched allpasses, (a + z^-K) / (1 + a z^-K), that disperse every pass: below sr / 2K the low frequencies take longer round
// than the high ones, the falling chirp and "drip" of a spring, and two low-passes take away the chain's mirror images above it. After
// Valimaki, Parker and Abel's spring models (JAES 2010), cut down to a short chain. Mono in, one spring per side out, wet only.
// CHARACTER is TENSION: the allpasses' coefficient, from a loose wobble (a short chirp) to a tight metallic one (a long chirp).
namespace fx {

class FxSpring {
   public:
    void prepare(float sampleRate);   // allocates the lines: boot only
    // control rate, the same knobs as FxPlate. size01 0..1 (the springs' length: land it with applySize, under a dip), decay in seconds,
    // damp in Hz, pre-delay in ms, mod01 (unused: a spring's wobble is TENSION's), low cut in Hz, character01 0..1 (TENSION). decaySec <= 0 freezes
    void set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01);
    void applySize();
    void process(const float* in, float* outL, float* outR, int n, float scale = 1.0f);   // scale: on the input (FxReverb's share of its bus)
    // silences up to `samples` more of the lines per call; true once all of it is silent and the state is clear (the audio interrupt
    // cannot write it all at once)
    bool clearSome(int samples);
    void reset();   // all of it at once (main loop, boot)
    int writePeak() const { return writePeak_; }   // test probe: the most samples one clear call wrote (fx_switch)
    void resetWritePeak() { writePeak_ = 0; }

   private:
    static constexpr int kSprings = 2;   // count-ok: one per side
    static constexpr int kStages = 16;   // count-ok: allpasses per spring (the chirp's length; the cost)
    static constexpr int kStretch = 6;   // count-ok: K, the allpasses' stretch: the chirp lives below sr / 2K (3.7 kHz at 44.1 kHz)
    static constexpr int kApLine = 8;    // count-ok: each allpass's own line, a power of two above K
    static constexpr int kPreLine = 16384, kSpringLine = 4096;   // count-ok: powers of two: 200 ms of pre-delay, a spring at its longest
    std::vector<float> lines_;   // the pre-delay line, one line per spring, then the allpasses' lines: all of the model's memory
    float* pre_ = nullptr;
    float* spring_[kSprings] = {};
    float* ap_[kSprings] = {};
    bool freeze_ = false;
    int wPre_ = 0, wSpring_ = 0, wAp_ = 0, preLen_ = 1, len_[kSprings] = {}, clearPos_ = 0, writePeak_ = 0;
    float sr_ = 44100.0f, size01_ = 0.5f, decay_ = 2.5f, a_ = 0.6f, kLp_ = 0.5f, kHp_ = 0.01f, g_[kSprings] = {};
    float lp_[kSprings] = {}, lp2_[kSprings] = {}, hp_ = 0.0f;
    void voice();   // the loop gains from DECAY and the lengths
};

}  // namespace fx

#endif
