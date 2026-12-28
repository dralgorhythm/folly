#ifndef __FX_DELAY_H
#define __FX_DELAY_H

#include <vector>

#include "fx/FxModels.h"
#include "fx/FxUtil.h"

// The delay slot: one MODEL at a time on one stereo ring, 100% wet. SPREAD reads the right line earlier by up to a
// quarter.
namespace fx {

class FxDelay {
   public:
    static constexpr float kMaxMs = 2000.0f;   // 1/4 at 40 BPM is 1.5 s
    enum Model { DIGITAL = 0, PINGPONG = 1, TAPE = 2, LORES = 3, REVERSE = 4, PITCH = 5 };

    void prepare(float sampleRate);   // allocates: boot only
    // control rate. feedback 0..0.95, spread and mod 0..1
    void set(float timeMs, float feedback, float toneHz, float spread, float mod, float hpfHz, float returnLin);
    // Control rate: the return dips, the new model starts on an empty line, CHARACTER goes to its default.
    void setModel(int model);
    void setCharacter(float c01);
    int model() const { return model_; }
    // wet output, overwritten; returns the block's peak, for the tail detector
    float process(const float* inL, const float* inR, float* outL, float* outR, int n);
    void reset();   // main loop only: it writes the whole ring
    void wake();   // after idling: the read pointers go straight to the set time

    // REVERSE: one side's two heads, in samples (reverseStep in FxDelay.cpp)
    struct RevSide {
        int posA = 0, lenA = 0, posB = 0, lenB = 0;   // 0: not started
        float invA = 0.0f, invB = 0.0f;   // 1 / (len x fade)
    };

   private:
    static constexpr int kPiece = 32;
    template <class Write>
    float round(const float (*ys)[kPiece], float* outL, float* outR, int n, float& gain, float gStep, Write write);
    float run(const float* inL, const float* inR, float* outL, float* outR, int n, float g0, float gStep);
    void targets(float& tl, float& tr) const;
    void voiceCharacter();
    std::vector<int16_t> ringL_, ringR_;   // int16 (fx::store16): 2 s stereo in 512 KB of SDRAM
    std::vector<float> apL_, apR_, psL_, psR_;   // psL_, psR_: PITCH's shifter lines
    int mask_ = 0, w_ = 0, apMask_ = 0, apW_ = 0, apLen_ = 0;
    float sr_ = 44100.0f, timeMs_ = 300.0f, spread_ = 0.0f, mod_ = 0.0f, fb_ = 0.4f, fbCur_ = 0.4f, phase_ = 0.0f,
          glideK_ = 0.0f;
    int glideN_ = 0;   // the block size glideK_ is for
    float toneHz_ = 5000.0f, kLp_ = 0.5f, kHp_ = 0.02f, glide_ = 0.05f;
    float dL_ = 0.0f, dR_ = 0.0f;
    float lpL_ = 0.0f, lpR_ = 0.0f, hpL_ = 0.0f, hpR_ = 0.0f;
    float character_ = 0.0f, apG_ = 0.0f, cross_ = 1.0f, drive_ = 1.0f, invDrive_ = 1.0f, wow_ = 0.0f, flutter_ = 0.0f,
          wowPh_ = 0.0f, flPh_ = 0.0f;
    float holdInc_ = 1.0f, quant_ = 0.0f;
    // LORES: the sample-and-hold, and the level its bits follow
    float holdPh_ = 0.0f, holdL_ = 0.0f, holdR_ = 0.0f, crushLvl_ = 0.0f;
    float fade_ = 0.5f;
    float psStep_ = 0.0f, psPh_ = 0.0f;   // PITCH: the heads' move a sample, and where they are
    float psLast_ = 0.0f;
    int psW_ = 0;
    RevSide revL_, revR_;
    int model_ = DIGITAL, pending_ = DIGITAL;
    int duck_ = 0;   // samples left of a model change's dip
    // samples since the model changed, 0 once the ring is all its own: older ones read as silence
    int fresh_ = 0;
    void level() { ret_.set(return_ * kDelayModels[model_].level); }
    float return_ = 0.0f;
    Ramp ret_, duckG_;
};

static_assert(kDelayModelCount == FxDelay::PITCH + 1, "FxDelay::Model and kDelayModels must list the same models");
static_assert(detail::sameName(kDelayModels[FxDelay::DIGITAL].name, "DIGITAL") &&
                  detail::sameName(kDelayModels[FxDelay::PINGPONG].name, "PINGPONG") &&
                  detail::sameName(kDelayModels[FxDelay::TAPE].name, "TAPE") &&
                  detail::sameName(kDelayModels[FxDelay::LORES].name, "LORES") &&
                  detail::sameName(kDelayModels[FxDelay::REVERSE].name, "REVERSE") &&
                  detail::sameName(kDelayModels[FxDelay::PITCH].name, "PITCH"),
              "each FxDelay::Model names its own kDelayModels row");

}   // namespace fx

#endif
