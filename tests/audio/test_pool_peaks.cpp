// How many voices the instrument's real content asks of the shared pools (S03 #130): every factory project, DEMO V0 and the board's
// stress project, 32 bars each from the top, on the voices as the board plays them. Prints each project's peak and fails if a pool ever
// had to steal (a steal is an audible change from the per-part voices before the pools: it would need a manifest line).
#include <stdio.h>
#include <string.h>

#include <vector>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "core/Capacity.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
constexpr int kBars = 32;

SampleLib& factoryLib() {
    static SampleLib* lib = nullptr;
    static std::vector<int16_t> store;
    if (!lib) {
        lib = new SampleLib;
        store.assign(kFactoryFrames, 0);
        buildFactorySamples(*lib, store.data(), store.size());
    }
    return *lib;
}

int failed = 0;

void play(const char* name, Project& pj) {
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, factoryLib());
    tp.playing = 1;
    tp.playGen = 1;
    const double seconds = kBars * 4 * 60.0 / (pj.bpm ? pj.bpm : 120);
    const int blocks = (int)(seconds * kRate / kBlock);
    float l[kBlock], r[kBlock];
    for (int b = 0; b < blocks; ++b) { inst->beginBlock(); inst->render(l, r, kBlock); }
    const audio::SamplerPool& sp = inst->samplerPool();
    const audio::VoicePool& vp = inst->voicePool();
    printf("%-16s %3d bpm  synth pool peak %2d of %d, %u steals   sampler pool peak %2d of %d, %u steals\n", name, pj.bpm, vp.peak(), vp.size(),
           (unsigned)vp.steals(), sp.peak(), sp.size(), (unsigned)sp.steals());
    if (vp.steals() || sp.steals()) { printf("FAIL %s: a pool stole a voice\n", name); ++failed; }
    delete inst;
}

}  // namespace

int main() {
    static Project pj;
    makeDefaultProject(pj);
    play("boot", pj);
    for (int i = 0; i < kFactoryProjects; ++i) { makeFactoryProject(i, pj); play(factoryProjectName(i), pj); }
    makeDemoV0(pj);
    play("DEMO V0", pj);
    makeStressProject(pj);
    play("stress (K0)", pj);
    printf("%s\n", failed ? "pool peaks: FAILED" : "pool peaks: no steals");
    return failed ? 1 : 0;
}
