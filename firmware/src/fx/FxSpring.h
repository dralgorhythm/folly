#ifndef __FX_SPRING_H
#define __FX_SPRING_H

#include <stddef.h>

// SPRING: two springs, each a loop of a delay and a chain of stretched allpasses, (a + z^-K) / (1 + a z^-K). Below sr /
// 2K the lows take longer round than the highs, a spring's falling chirp; two low-passes take away the images above.
// After Valimaki, Parker and Abel (JAES 2010). Mono in, one spring a side out, wet.
namespace fx {

class FxSpring {
   public:
    size_t prepare(float sampleRate);   // these three as FxPlate's
    void useLines(float* room);
    // As FxPlate::set. mod01 is unused; character01 is TENSION.
    void set(float size01, float decaySec, float dampHz, float preMs, float mod01, float lowCutHz, float character01);
    void applySize();   // the lengths jump: only while nothing sounds
    void glideSize();   // as FxPlate::glideSize, both springs at once
    void process(const float* in, float* outL, float* outR, int n, float scale = 1.0f);
    // as FxPlate::clearSome
    int clearSome(int samples, int at);
    void reset();   // all at once: main loop or boot
    int writePeak() const { return writePeak_; }   // for tests
    void resetWritePeak() { writePeak_ = 0; }

   private:
    static constexpr int kSprings = 2;
    static constexpr int kStages = 16;   // per spring: the chirp's length, and the cost
    static constexpr int kStretch = 6;   // K: the chirp lives below sr / 2K (3.7 kHz)
    // powers of two: 200 ms of pre-delay, a spring at its longest
    static constexpr int kPreLine = 16384, kSpringLine = 4096;
    float* pre_ = nullptr;   // the first of the lines
    float* spring_[kSprings] = {};
    float* ap_ = nullptr;   // [kStretch][kStages][kSprings]
    bool freeze_ = false;
    int wPre_ = 0, wSpring_ = 0, wAp_ = 0, preLen_ = 1, len_[kSprings] = {}, writePeak_ = 0;
    float sr_ = 44100.0f, size01_ = 0.5f, decay_ = 2.5f, a_ = 0.6f, kLp_ = 0.5f, kHp_ = 0.01f, g_[kSprings] = {};
    float lp_[kSprings] = {}, lp2_[kSprings] = {}, hp_ = 0.0f;
    // glideSize: a moving spring's far end is read from a short line that glide() writes ahead with the two reads faded
    static constexpr int kFade = 256;   // 6 ms
    static constexpr int kFarLine = 32;   // a power of two, under a spring at its shortest
    static constexpr int kTotal = kPreLine + kSprings * (kSpringLine + kStretch * kStages + kFarLine);
    float* far_[kSprings] = {};
    int from_[kSprings] = {}, tgt_[kSprings] = {}, fadePos_ = 0;
    bool gliding_ = false, fading_ = false;
    int lenAt(int k, float size01) const;
    void glide(int n);
    void run(const float* in, float* outL, float* outR, int n, float inGain, const float* e0, const float* e1, int l0,
             int l1, int eMask);
    void voice();   // for the lengths a glide heads to
};

}   // namespace fx

#endif
