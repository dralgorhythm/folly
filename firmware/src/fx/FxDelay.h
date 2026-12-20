#ifndef __FX_DELAY_H
#define __FX_DELAY_H

#include <vector>

#include "fx/FxUtil.h"

// The delay slot: one MODEL runs at a time (Hydrasynth and microKORG 2 style; research/effects-models.md, design section 12.1a). Every model shares
// one stereo ring with one write pointer, runs at full rate and reads the shared knobs the same way: TIME (MODE syncs it), FEEDBACK, TONE (the
// loop's low-pass), SPREAD (the right line earlier by up to a quarter), MOD (a slow wobble of up to 4 ms), HPF (the loop's high-pass) and RETURN. A
// model adds only the maths its character needs, set by its one CHARACTER knob (label and range from the model). A shared send effect: 100% wet out.
namespace fx {

// The delay models, a registry with stable ids: append a row, never renumber or remove one (a project will store the id). The committed list
// tests/core/ids/delay_models.ids holds it (tests/fx/fx_models.cpp, check_ids.py); the Model enum in FxDelay is tied to the rows below.
inline constexpr ModelDef kDelayModels[] = {
    {"DIGITAL", "SMEAR", 0.0f},    // 0: clean repeats; SMEAR diffuses each pass through a short allpass
    {"PINGPONG", "CROSS", 1.0f},   // 1: CROSS 0 is two straight lines, 1 bounces every repeat to the other side
    {"TAPE", "AGE", 0.4f},         // 2: wow and flutter, saturation and darkening, all growing with AGE
    {"LORES", "CRUSH", 0.5f},      // 3: sample rate and bit depth fall with CRUSH, and every repeat goes through them again
    {"REVERSE", "SWELL", 0.5f},    // 4: each TIME-long slice played backwards by two crossfaded heads; SWELL 0 cuts, 1 swells (long fades)
    {"PITCH", "INTERVAL", 1.0f},   // 5: a pitch shifter in the loop, so every repeat climbs (or falls) by INTERVAL: -12 -7 -5 0 +5 +7 +12 semitones
};
inline constexpr int kDelayModelCount = (int)(sizeof(kDelayModels) / sizeof(kDelayModels[0]));

class FxDelay {
   public:
    static constexpr float kMaxMs = 2000.0f;   // 1/4 at 40 BPM is 1.5 s
    enum Model { DIGITAL = 0, PINGPONG = 1, TAPE = 2, LORES = 3, REVERSE = 4, PITCH = 5 };   // = the rows of kDelayModels (static_asserts below the class)

    void prepare(float sampleRate);   // allocates the ring: boot only
    // control rate. feedback 0..0.95, spread/mod 0..1
    void set(float timeMs, float feedback, float toneHz, float spread, float mod, float hpfHz, float returnLin);
    // control rate. A model change is setup, not performance (design T28): the return dips for a few ms and the new model starts on an empty
    // line (the old tail is cut, never heard through the new model). The character goes to the new model's default.
    void setModel(int model);
    void setCharacter(float c01);
    int model() const { return model_; }
    // wet output, overwritten; returns the block's peak (for the tail detector)
    float process(const float* inL, const float* inR, float* outL, float* outR, int n);
    void reset();   // clears the lines (main loop only: it writes the whole ring)
    void wake();    // the lines have been idle: the read pointers go straight to the (latest) set time, no tape swoosh

    // REVERSE: one side's two heads. Each counts whole samples through its own slice and takes a new length only when it wraps (its fade at
    // zero), so TIME moving never makes a head jump; head B's next slice is sized to wrap again at head A's middle, which keeps them apart.
    struct RevSide {
        int posA = 0, lenA = 0, posB = 0, lenB = 0;   // lenA 0: not started (the next block starts both from the set time)
        float invA = 0.0f, invB = 0.0f;              // 1 / (len x fade)
    };
   private:
    template <int M>
    float run(const float* inL, const float* inR, float* outL, float* outR, int n, float g0, float gStep);
    void targets(float& tl, float& tr) const;   // the read distances the knobs ask for now, in samples
    void voiceCharacter();                      // the model's coefficients from CHARACTER and TONE
    std::vector<float> ringL_, ringR_, apL_, apR_, psL_, psR_;   // psL_/psR_: PITCH's shifter lines
    int mask_ = 0, w_ = 0, apMask_ = 0, apW_ = 0, apLen_ = 0;
    float sr_ = 44100.0f, timeMs_ = 300.0f, spread_ = 0.0f, mod_ = 0.0f, fb_ = 0.4f, fbCur_ = 0.4f, phase_ = 0.0f;
    float toneHz_ = 5000.0f, kLp_ = 0.5f, kHp_ = 0.02f, glide_ = 0.05f;
    float dL_ = 0.0f, dR_ = 0.0f;                                    // the read distances at the end of the last block
    float lpL_ = 0.0f, lpR_ = 0.0f, hpL_ = 0.0f, hpR_ = 0.0f;        // the loop filters
    float character_ = 0.0f, apG_ = 0.0f, cross_ = 1.0f, drive_ = 1.0f, invDrive_ = 1.0f, wow_ = 0.0f, flutter_ = 0.0f, wowPh_ = 0.0f, flPh_ = 0.0f;
    float holdInc_ = 1.0f, quant_ = 0.0f, invQuant_ = 0.0f;          // LORES: the held rate (new samples per sample) and the bit step
    float holdPh_ = 0.0f, holdL_ = 0.0f, holdR_ = 0.0f;               // LORES: the sample-and-hold
    float fade_ = 0.5f;   // REVERSE: the heads' fade, a share of a slice
    float psStep_ = 0.0f, psPh_ = 0.0f;   // PITCH: how far the shifter's heads move through their window per sample, and where they are
    float psLast_ = 0.0f;                 // PITCH: the last moving step (INTERVAL 0 lets the heads run on with it to their wrap, then parks them)
    int psW_ = 0;                         // PITCH: the shifter lines' write position
    RevSide revL_, revR_;
    int model_ = DIGITAL, pending_ = DIGITAL;
    int duck_ = 0;          // samples left of the dip around a model change
    int fresh_ = 0;         // samples written since the model changed, while younger than the ring: older samples read as silence
    Smooth ret_, duckG_;
};

static_assert(kDelayModelCount == FxDelay::PITCH + 1, "FxDelay::Model and kDelayModels must list the same models");
static_assert(detail::sameName(kDelayModels[FxDelay::DIGITAL].name, "DIGITAL") && detail::sameName(kDelayModels[FxDelay::PINGPONG].name, "PINGPONG") &&
                  detail::sameName(kDelayModels[FxDelay::TAPE].name, "TAPE") && detail::sameName(kDelayModels[FxDelay::LORES].name, "LORES") &&
                  detail::sameName(kDelayModels[FxDelay::REVERSE].name, "REVERSE") && detail::sameName(kDelayModels[FxDelay::PITCH].name, "PITCH"),
              "each FxDelay::Model names its own kDelayModels row");

}  // namespace fx

#endif
