#ifndef __FX_REVERB_H
#define __FX_REVERB_H

#include <nemesis/dsp/ReverbCore.h>
#include <vector>

#include "fx/FxPlate.h"
#include "fx/FxSpring.h"
#include "fx/FxModels.h"
#include "fx/FxUtil.h"

// The reverb: mono in, stereo out, 100% wet. HALL is nemesis' ReverbCore run directly, for DECAY to 30 s and PRE-DLY to
// 200 ms. DECAY's top stop is FREEZE: the input fades out and the loop goes lossless.
// One engine runs at a time, so the three share one room for their lines, as large as the largest needs. The room is
// model_'s: only process(), for that engine, and reset() write there, and a change silences it before it is heard.
namespace fx {

class FxReverb {
   public:
    void prepare(float sampleRate);   // takes the room: boot only
    void set(float size01, float decaySec, float dampHz, float preMs, float width01, float mod01, float lowCutHz,
             float returnLin);
    // in: L + R. Returns the tail's peak
    float process(const float* in, float* outL, float* outR, int n);
    void reset();
    void wake();   // a pending size change lands now
    enum Model { HALL = 0, PLATE = 1, ROOM = 2, SPRING = 3, CLOUD = 4 };
    // DECAY from here up holds
    static constexpr float kFreezeSec = 31.0f;
    bool frozen() const { return decay_ >= kFreezeSec; }
    enum class Engine { Core, Plate, Spring };
    // Control rate: the return fades out, the new model's memory is silenced a slice a block, the return fades in.
    // CHARACTER goes to the model's default.
    void setModel(int model);
    void setCharacter(float c01);
    int model() const { return model_; }
    static constexpr int kClearSlice = 4096;   // samples a block: about 23 ms for the Hall
    // for tests: the room, and what an engine has of it (from its start)
    std::vector<float>& room() { return room_; }
    size_t wants(int model) const { return wants_[(int)engineOf(model)]; }
    // for tests: the most line samples one clear call wrote
    int clearWritePeak() const {
        return plate_.writePeak() > spring_.writePeak() ? plate_.writePeak() : spring_.writePeak();
    }
    void resetClearWritePeak() {
        plate_.resetWritePeak();
        spring_.resetWritePeak();
    }

   private:
    static constexpr float kHallDiffusion = 0.7f;
    // The default exactly: 0.4f + 0.5f * 0.6f is not 0.7f in float
    float hallDiffusion() const {
        return character_ == kReverbModels[HALL].characterDef ? kHallDiffusion : 0.4f + 0.5f * character_;
    }
    void hallLines();
    void applyLines();   // jump: only while nothing sounds
    void glideLines();   // under the sound
    static Engine engineOf(int m);
    void level() { ret_.set(return_ * kReverbModels[model_].level); }
    bool live(Engine e) const;   // running, or the one a change is heading to
    void voice(int m);
    float inputGain(int n);
    float lean(const float* in, float* outL, float* outR, int n, bool steady);
    std::vector<float> room_;
    size_t wants_[3] = {};   // samples, by Engine
    // How far a change has silenced the room, -1: none is at it. From 0 at each, as one that wake() cuts short says
    // nothing of who had the room since.
    int clearedTo_ = -1;
    bool clearing() const { return clearedTo_ >= 0; }
    // A line of its own: a shorter reverb moves FxSection::block()'s offsets, and ITCM is full.
    alignas(32) nemesis::dsp::ReverbCore core_;
    FxPlate plate_;
    FxSpring spring_;
    static constexpr int kBootModel = kReverbDefaultModel;
    int model_ = kBootModel, pending_ = kBootModel;
    bool changing() const { return pending_ != model_; }
    bool pristine_ = true;   // nothing has run since every memory was cleared: a model change lands at once
    void land();
    float character_ = kReverbModels[kBootModel].characterDef;
    float lowCut_ = 120.0f, damp_ = 6000.0f, pre_ = 20.0f, mod_ = 0.3f;
    float return_ = 0.0f;
    float sr_ = 44100.0f, size_ = 0.6f, appliedSize_ = -1.0f, decay_ = 2.5f;
    Smooth ret_, duckG_, width_, inG_;   // duckG_: around a model change; inG_: the input, out while frozen
#if FX_HALF_RATE
    Decim2 dec_;
    Interp2 upL_, upR_;
    float wl_ = 0.0f, wr_ = 0.0f;   // the core's last half-rate output
#endif
};

static_assert(kReverbModelCount == FxReverb::CLOUD + 1, "FxReverb::Model and kReverbModels must list the same models");
static_assert(detail::sameName(kReverbModels[FxReverb::HALL].name, "HALL") &&
                  detail::sameName(kReverbModels[FxReverb::PLATE].name, "PLATE") &&
                  detail::sameName(kReverbModels[FxReverb::ROOM].name, "ROOM") &&
                  detail::sameName(kReverbModels[FxReverb::SPRING].name, "SPRING") &&
                  detail::sameName(kReverbModels[FxReverb::CLOUD].name, "CLOUD"),
              "each FxReverb::Model names its own kReverbModels row");

}   // namespace fx

#endif
