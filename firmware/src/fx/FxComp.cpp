#include "fx/FxComp.h"

#include <string.h>

namespace fx {

static constexpr int kControlStep = 8;   // count-ok: samples per gain-computer step (B15)
static constexpr float kPeakMs = 5.0f;    // the detector's fall: long enough to ride over a bass note's cycles, short beside a hit

void FxComp::prepare(float sr) {
    comp_.prepare(sr, 32);
    comp_.setType(3);                    // Bus
    comp_.setPeakDetector(kPeakMs);      // hits are what it holds down, so the music between them comes up (audio review 6)
    comp_.setAsAsked(true);              // every click of RATIO, ATTACK and RELEASE is heard (W73)
    comp_.setSaturationEnabled(false);
    comp_.setMixPercent(100.0f);         // the dry blend is ours (smoothed)
    comp_.setMakeupDb(0.0f);
    comp_.setKneeDb(6.0f);
    comp_.setControlStep(kControlStep);   // the gain computer every 8 samples (FIREFORK B15): the detector stays per sample
    on_.setTime(10.0f, sr);
    makeup_.setTime(10.0f, sr);
    mix_.setTime(10.0f, sr);
    on_.snap(0.0f);
    makeup_.snap(1.0f);
    mix_.snap(1.0f);
}

void FxComp::set(bool active, float threshDb, float ratio, float attackMs, float releaseMs, float makeupDb, float mix01, float scHpfHz) {
    if (threshDb != th_) { th_ = threshDb; comp_.setThresholdDb(threshDb); }
    if (ratio != ra_) { ra_ = ratio; comp_.setRatio(ratio); }
    if (attackMs != at_) { at_ = attackMs; comp_.setAttackMs(attackMs); }
    if (releaseMs != re_) { re_ = releaseMs; comp_.setReleaseMs(releaseMs); }
    if (scHpfHz != hp_) { hp_ = scHpfHz; comp_.setSidechainHpHz(scHpfHz); }
    on_.set(active ? 1.0f : 0.0f);
    makeup_.set(dbToLin(makeupDb));
    mix_.set(mix01);
}

void FxComp::process(float* l, float* r, int n) {
    if (!running()) return;
    if (n > 64) n = 64;
    if (on_.held() && mix_.held() && makeup_.held() && on_.tgt == 1.0f && mix_.tgt == 1.0f) {
        // on, fully wet, nothing gliding: the blend is l * makeup (the smoothers park a rounding step short of 1: the dry share they would
        // leave is under -130 dB), so no dry copy and no blend
        comp_.process(l, r, n);
        const float g = makeup_.cur;
        for (int i = 0; i < n; ++i) { l[i] *= g; r[i] *= g; }
        return;
    }
    memcpy(dry_[0], l, sizeof(float) * (size_t)n);
    memcpy(dry_[1], r, sizeof(float) * (size_t)n);
    comp_.process(l, r, n);
    for (int i = 0; i < n; ++i) {
        const float a = on_.next(), g = makeup_.next(), m = mix_.next() * a;
        l[i] = dry_[0][i] * (1.0f - m) + l[i] * g * m;
        r[i] = dry_[1][i] * (1.0f - m) + r[i] * g * m;
    }
}

void FxComp::reset() {
    comp_.reset();
    on_.snap(0.0f);
}

}  // namespace fx
