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
    // TIME turned under sound in every delay model (a tempo sweep, 120 to 60 BPM and back, moves the note-length delay): the read glides,
    // so no model may step further than a hit does (REVERSE's heads must not jump when the slice length changes)
    fxs.setReverbModel(0);
    const float kSweepStep = 0.02f;   // the sine's own steepest step through the returns is about 0.006
    for (int m = 0; m < nd; ++m) {
        fxs.setDelayModel(m);
        fxs.setDelayCharacter(0.0f);   // the read under test, not the character (LORES at CRUSH 0 holds nothing, REVERSE cuts)
        float jump = 0.0f, prev = 0.0f;
        for (int b = 0; b < 4 * perModel; ++b) {
            const int bpm = 120 - (b < 2 * perModel ? b : 4 * perModel - b) * 60 / (2 * perModel);
            if (b % 8 == 0) fxs.apply(s, bpm);
            for (int i = 0; i < kBlock; ++i, ++clock) {   // a steady 110 Hz sine: any step bigger than its own slope is the read jumping
                const float x = 0.3f * sinf(6.2831853f * 110.0f / sr * (float)clock);
                for (int p = 0; p < kFeeds; ++p) bl[p][i] = br[p][i] = p == 0 ? x : 0.0f;
            }
            float oL[kBlock] = {}, oR[kBlock] = {};
            fxs.process(pl, pr, gain, 1u, oL, oR, kBlock);
            for (int i = 0; i < kBlock; ++i) {
                const float wet = oL[i] - bl[0][i];
                if (b > perModel) jump = fmaxf(jump, fabsf(wet - prev));   // after the dip and the first echo (the new model starts on silence)
                prev = wet;
            }
        }
        std::printf("delay %s under a tempo sweep: largest sample step %.4f\n", fx::kDelayModels[m].name, jump);
        if (jump > kSweepStep) { std::printf("FAIL fx_switch: %s jumps while TIME moves (a zipper)\n", fx::kDelayModels[m].name); ++fails; }
    }
    // SIZE moved under a steady tone, on every reverb model: no sample steps much more than the tone itself does (the lean engines re-land:
    // a line jump under a dip would go round their loop and come out a pass later, after the dip)
    for (int m = 0; m < nr; ++m) {
        static fx::FxReverb rv;
        rv.prepare(sr);
        rv.setModel(m);
        rv.set(0.6f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
        constexpr int kSettle = 800, kAfter = 30;   // count-ok: blocks of a 220 Hz tone before the move, and after it (the dip and a loop pass)
        float in[kBlock], oL[kBlock], oR[kBlock], prev = 0.0f, before = 0.0f, after = 0.0f;
        long n = 0;
        for (int b = 0; b < kSettle + kAfter; ++b) {
            if (b == kSettle) rv.set(0.95f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
            for (int i = 0; i < kBlock; ++i, ++n) in[i] = 0.3f * sinf(6.2831853f * 220.0f * (float)n / sr);
            for (int i = 0; i < kBlock; ++i) in[i] *= 2.0f;   // (the bus is L + R)
            rv.process(in, oL, oR, kBlock);
            for (int i = 0; i < kBlock; ++i) {
                const float st = fabsf(oL[i] - prev);
                prev = oL[i];
                if (b >= kSettle - 100) (b < kSettle ? before : after) = fmaxf(b < kSettle ? before : after, st);   // count-ok: the last 100 blocks before
            }
        }
        std::printf("reverb %s, SIZE moved under a tone: largest step %.4f (steady %.4f)\n", fx::kReverbModels[m].name, after, before);
        if (after > 3.0f * before + 0.002f) { std::printf("FAIL fx_switch: %s clicks when SIZE moves\n", fx::kReverbModels[m].name); ++fails; }
    }
    // a SIZE set before anything has played lands at once, on every model: bit for bit an engine whose lines were there from the start
    for (int m = 0; m < nr; ++m) {
        static fx::FxReverb a, b;
        a.prepare(sr); a.setModel(m); a.set(0.95f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
        b.prepare(sr); b.setModel(m); b.set(0.6f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f); b.set(0.95f, 2.5f, 6000.0f, 20.0f, 1.0f, 0.3f, 120.0f, 1.0f);
        float in[kBlock], aL[kBlock], aR[kBlock], bL[kBlock], bR[kBlock];
        bool same = true;
        for (int k = 0; k < 200; ++k) {   // count-ok: blocks rendered
            for (int i = 0; i < kBlock; ++i) in[i] = (k * kBlock + i) % 4410 == 0 ? 1.0f : 0.0f;   // count-ok: a click every 0.1 s
            a.process(in, aL, aR, kBlock);
            b.process(in, bL, bR, kBlock);
            for (int i = 0; i < kBlock; ++i) same = same && aL[i] == bL[i] && aR[i] == bR[i];
        }
        if (!same) { std::printf("FAIL fx_switch: %s: a SIZE set before any sound does not land at once\n", fx::kReverbModels[m].name); ++fails; }
    }
    // FREEZE is DECAY's top stop, through the settings as the instrument sets them (FxParams' curve and FxReverb::kFreezeSec must agree)
    s.reverb[1] = 127;
    fxs.apply(s, 120);
    const bool topFrozen = fxs.reverb().frozen();
    s.reverb[1] = 126;
    fxs.apply(s, 120);
    if (!topFrozen || fxs.reverb().frozen()) { std::printf("FAIL fx_switch: DECAY 127 must freeze and 126 must not\n"); ++fails; }
    std::printf("returns peak %.3f, largest sample step %.3f\n", peak, worstJump);
    if (peak > 4.0f) { std::printf("FAIL fx_switch: a return ran away\n"); ++fails; }
    const int clearPeak = fxs.reverb().clearWritePeak();
    std::printf("most ring samples cleared in one process() call: %d (slice %d)\n", clearPeak, fx::FxReverb::kClearSlice);
    if (clearPeak > fx::FxReverb::kClearSlice) { std::printf("FAIL fx_switch: a model change cleared more than a slice in one audio block\n"); ++fails; }
    if (worstJump > 0.5f) { std::printf("FAIL fx_switch: a click (a step larger than any hit makes)\n"); ++fails; }
    std::printf("%s fx_switch\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
