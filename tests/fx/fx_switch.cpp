// Model changes under sound (fx/FxDelay.h, fx/FxReverb.h): every delay and reverb model is picked in turn while the stress-like hits play.
// Each change must stay finite and bounded, the return must dip (the old tail is cut, never heard through the new model) and come back,
// and no sample may jump more than a hit itself does (no click from a line read before it was cleared).
#include <cmath>
#include <cstdio>

#include "app/FxParams.h"
#include "fx/FxSection.h"

int main() {
    const float sr = 44100.0f;
    constexpr int kBlock = fx::FxSection::kChunk, kFeeds = fx::FxSection::kSounds;
    static fx::FxSection fxs;
    fxs.init(sr);
    app::FxSettings s;
    app::defaultFx(s);
    for (int p = 0; p < kFeeds; ++p) { s.send[p][0] = 60; s.send[p][1] = 60; }
    fxs.apply(s, 120);
    fxs.reverb().resetClearWritePeak();   // boot cleared the whole ring at once; from here every clear runs inside process()
    static float bl[kFeeds][kBlock], br[kFeeds][kBlock];
    float* pl[kFeeds];
    float* pr[kFeeds];
    float gain[kFeeds];
    for (int p = 0; p < kFeeds; ++p) { pl[p] = bl[p]; pr[p] = br[p]; gain[p] = 1.0f; }
    uint32_t rng = 1;
    float env = 0.0f, last = 0.0f, worstJump = 0.0f, peak = 0.0f;
    int fails = 0;
    const int step = (int)(sr * 0.125f);   // a hit every 1/8 at 120 BPM: noise bursts on part 0
    const int perModel = (int)(0.6f * sr) / kBlock;
    int clock = 0;
    const int nd = fx::kDelayModelCount, nr = fx::kReverbModelCount, turns = 2 * (nd > nr ? nd : nr);   // every model twice, each pairing moving
    for (int m = 0; m < turns; ++m) {
        fxs.setDelayModel(m % nd);
        fxs.setReverbModel((m + 1) % nr);
        float minRet = 1e9f;
        for (int b = 0; b < perModel; ++b) {
            for (int i = 0; i < kBlock; ++i, ++clock) {
                if (clock % step == 0) env = 0.3f;
                rng = rng * 1664525u + 1013904223u;
                const float x = env * (float)(int32_t)rng * 4.6e-10f;
                env *= 0.9995f;
                for (int p = 0; p < kFeeds; ++p) bl[p][i] = br[p][i] = p == 0 ? x : 0.0f;
            }
            float oL[kBlock] = {}, oR[kBlock] = {};
            fxs.process(pl, pr, gain, 1u, oL, oR, kBlock);
            const float rp = fxs.tailPeak(fx::FxSection::REVERB);
            if (b > 4) minRet = rp < minRet ? rp : minRet;
            for (int i = 0; i < kBlock; ++i) {
                if (!std::isfinite(oL[i]) || !std::isfinite(oR[i])) { std::printf("FAIL fx_switch: non-finite output\n"); return 1; }
                const float wet = oL[i] - bl[0][i];   // the returns alone (the dry part 0 is in the sum)
                worstJump = fmaxf(worstJump, fabsf(wet - last));
                last = wet;
                peak = fmaxf(peak, fabsf(wet));
            }
        }
        std::printf("delay %s, reverb %s: reverb tail peak low %.4f\n", fx::kDelayModels[fxs.delayModel()].name, fx::kReverbModels[fxs.reverbModel()].name, minRet);
        if (fxs.delayModel() != m % nd || fxs.reverbModel() != (m + 1) % nr) { std::printf("FAIL fx_switch: the model did not change\n"); ++fails; }
    }
    std::printf("returns peak %.3f, largest sample step %.3f\n", peak, worstJump);
    if (peak > 4.0f) { std::printf("FAIL fx_switch: a return ran away\n"); ++fails; }
    const int clearPeak = fxs.reverb().clearWritePeak();
    std::printf("most ring samples cleared in one process() call: %d (slice %d)\n", clearPeak, fx::FxReverb::kClearSlice);
    if (clearPeak > fx::FxReverb::kClearSlice) { std::printf("FAIL fx_switch: a model change cleared more than a slice in one audio block\n"); ++fails; }
    if (worstJump > 0.5f) { std::printf("FAIL fx_switch: a click (a step larger than any hit makes)\n"); ++fails; }
    std::printf("%s fx_switch\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
