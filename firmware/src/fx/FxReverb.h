#ifndef __FX_REVERB_H
#define __FX_REVERB_H

#include <nemesis/dsp/ReverbCore.h>

#include "fx/FxPlate.h"
#include "fx/FxSpring.h"
#include "fx/FxModels.h"
#include "fx/FxUtil.h"

// The reverb: upstream's 8-line Hall network (ReverbCore, Hadamard mixing, four diffusers, per-line damping and a slow modulation), run
// directly so the knobs can reach what its Hall type does not (DECAY up to 30 s, PRE-DLY 0..200 ms). Mono in (the two channels summed),
// stereo out. WIDTH is mid/side on the output, LOW CUT the network's input high-pass. A shared send effect: 100% wet out.
// A SIZE change keeps the tail, in every model: the engines move their lines while they sound, each read faded from its old length to its new.
// FREEZE is DECAY at its top stop, in every model (design 12.1a: not a model, not a toggle): the input fades out and the running model's
// loop goes lossless (gain 1, damping off; CLOUD stops climbing), so what is in it holds until DECAY comes back down.
namespace fx {


class FxReverb {
   public:
    void prepare(float sampleRate);
    void set(float size01, float decaySec, float dampHz, float preMs, float width01, float mod01, float lowCutHz, float returnLin);
    // in: the send bus summed to mono, L + R (the reverb is mono in: it takes half of it). Returns the tail's peak
    float process(const float* in, float* outL, float* outR, int n);
    void reset();
    void wake();   // idle for a while: any pending size change lands now, not as a glide
    enum Model { HALL = 0, PLATE = 1, ROOM = 2, SPRING = 3, CLOUD = 4 };   // = the rows of kReverbModels
    static constexpr float kFreezeSec = 31.0f;   // DECAY at or above this holds (the longest tail that ends is 30 s: app/FxParams.cpp)
    bool frozen() const { return decay_ >= kFreezeSec; }
    enum class Engine { Core, Plate, Spring };   // what runs each model: kEngines in FxReverb.cpp, one row per kReverbModels row
    // control rate. A model change is setup, not performance (design T28): the return fades out, the new model's memory is silenced a slice
    // per block (no old tail is ever heard through it), and the return fades back in. The character goes to the new model's default.
    void setModel(int model);
    void setCharacter(float c01);
    int model() const { return model_; }
    // Board probe (P09 #212, K2): 1 cuts every line to 1/16 of its length, so the network's memory fits the D-cache. It sounds wrong; the
    // cycle difference against 0 is what the cache misses cost. Set between runs (the lines jump, no dip). 0 = normal, bit for bit.
    void setProbe(int probe);
    static constexpr int kClearSlice = 4096;   // samples of a model's memory silenced per block while models change (16 KB: about 23 ms for the Hall)
    // test probe (fx_switch): the most PLATE/ROOM/SPRING line samples one clear call wrote since the last reset (never more than kClearSlice)
    int clearWritePeak() const { return plate_.writePeak() > spring_.writePeak() ? plate_.writePeak() : spring_.writePeak(); }
    void resetClearWritePeak() {
        plate_.resetWritePeak();
        spring_.resetWritePeak();
    }

   private:
    static constexpr float kHallDiffusion = 0.7f;   // the Hall's diffusers as it has always booted
    // CHARACTER at its default gives the boot value exactly (0.4f + 0.5f * 0.6f is not 0.7f in float), so HALL after a round trip is HALL
    float hallDiffusion() const { return character_ == kReverbModels[HALL].characterDef ? kHallDiffusion : 0.4f + 0.5f * character_; }
    void hallLines();    // the Hall's line lengths, from SIZE
    void applyLines();   // the lines jump to SIZE: nothing is sounding
    void glideLines();   // they move there under the sound (#297)
    static Engine engineOf(int m);
    void level() { ret_.set(return_ * kReverbModels[model_].level); }   // RETURN, at the running model's level
    bool live(Engine e) const;   // running, or the one a change is heading to: the only engines set at control rate
    void voice(int m);           // the shared knobs into model m's engine
    float inputGain(int n);      // FREEZE's input fade for a block of n
    float lean(const float* in, float* outL, float* outR, int n, bool steady);   // the Plate and Spring engines
    nemesis::dsp::ReverbCore core_;
    FxPlate plate_;
    FxSpring spring_;
    static constexpr int kBootModel = kReverbDefaultModel;   // (fx/FxModels.h): a new project's MODEL, so the first apply changes nothing
    int model_ = kBootModel, pending_ = kBootModel;
    bool clearing_ = false;
    bool changing() const { return pending_ != model_; }   // the new model's memory is being silenced, a slice per block
    bool pristine_ = true;    // no engine has run since every memory was cleared: a model change lands at once
    void land();
    float character_ = kReverbModels[kBootModel].characterDef;
    float lowCut_ = 120.0f, damp_ = 6000.0f, pre_ = 20.0f, mod_ = 0.3f;
    float return_ = 0.0f;   // RETURN, as set
    float sr_ = 44100.0f, size_ = 0.6f, appliedSize_ = -1.0f, decay_ = 2.5f;
    int probe_ = 0;
    Smooth ret_, duckG_, width_, inG_;   // duckG_: the fade out and in around a model change; inG_: the input, faded out while frozen
#if FX_HALF_RATE
    Decim2 dec_;
    Interp2 upL_, upR_;
    float wl_ = 0.0f, wr_ = 0.0f;   // the core's latest half-rate output
#endif
};

static_assert(kReverbModelCount == FxReverb::CLOUD + 1, "FxReverb::Model and kReverbModels must list the same models");
static_assert(detail::sameName(kReverbModels[FxReverb::HALL].name, "HALL") && detail::sameName(kReverbModels[FxReverb::PLATE].name, "PLATE") &&
                  detail::sameName(kReverbModels[FxReverb::ROOM].name, "ROOM") && detail::sameName(kReverbModels[FxReverb::SPRING].name, "SPRING") &&
                  detail::sameName(kReverbModels[FxReverb::CLOUD].name, "CLOUD"),
              "each FxReverb::Model names its own kReverbModels row");

}  // namespace fx

#endif
