// P11 #235: locked patches built a step ahead in the main loop (Instrument::prebuild) play exactly what the audio interrupt would have
// built, and none is built late when the main loop keeps up. The board's stress scene (every lane on every step, half the steps locked),
// rendered with no prebuild and with one every 8 blocks (~6 ms, a slow main-loop pass), must be the same samples; then the same with a knob
// and a lock moved between a prebuild and the step that plays it (the stale patch must not be used).
#include <stdio.h>
#include <string.h>

#include <vector>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
int failed = 0, checks = 0;
void ok(bool c, const char* what) { ++checks; if (!c) { printf("FAIL %s\n", what); ++failed; } }

SampleLib& lib() {
    static SampleLib* l = nullptr;
    static std::vector<int16_t> store;
    if (!l) { l = new SampleLib; store.assign(kFactoryFrames, 0); buildFactorySamples(*l, store.data(), store.size()); }
    return *l;
}

struct Run { std::vector<float> out; audio::Instrument::AheadCounts n; };

// `every`: blocks between prebuild calls (0: never). `edit`: at block editAt, a knob and the next locked step's lock move (after a prebuild).
// `rebind`: at block editAt, after a prebuild, lane 1's sound changes engine (to DRUM): its lane is rebound, and no CATHODE patch may be copied in
Run play(int every, bool edit, bool rebind = false) {
    static Project pj;
    makeStressProject(pj);
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, lib());
    tp.playing = 1;
    tp.playGen = 1;
    const int blocks = (int)(4 * 4 * 60.0 / pj.bpm * kRate / kBlock);   // four bars
    const int editAt = blocks / 2;
    Run r;
    float l[kBlock], rr[kBlock];
    for (int b = 0; b < blocks; ++b) {
        if (every && b % every == 0) inst->prebuild();
        if (rebind && b == editAt) {
            inst->prebuild();
            pj.sounds[1].engine = core::unit::Drum;
        }
        if (edit && b == editAt) {
            if (every) inst->prebuild();   // built from the values before the edit
            pj.sounds[0].params[PG_FLT1 * kParamsPerPage + 2] = 90;   // a knob of lane 0's sound: a new generation
            Ground& g = pj.grounds[tp.pat];
            for (int li = 1; li < 6; ++li)   // every locked lane's lock on the step that plays next
                for (int k = 0; k < g.nLocks; ++k)
                    if (g.locks[k].pos == stepPos(li, tp.pstep % g.lanes[li].len)) g.locks[k].value = (int16_t)(g.locks[k].value + 7);
        }
        inst->beginBlock();
        inst->render(l, rr, kBlock);
        r.out.insert(r.out.end(), l, l + kBlock);
        r.out.insert(r.out.end(), rr, rr + kBlock);
    }
    r.n = inst->aheadCounts();
    delete inst;
    return r;
}

}  // namespace

int main() {
    const Run ref = play(0, false), ahead = play(8, false);
    ok(ref.out == ahead.out, "prebuilt patches render the same samples as patches built in the interrupt");
    ok(ref.n.used == 0 && ref.n.late > 0, "with no prebuild every locked start builds in the interrupt");
    ok(ahead.n.late == 0 && ahead.n.used == ref.n.late, "a main loop every 8 blocks leaves no locked start to build late");
    printf("locked starts: %u; prebuilt %u, late %u\n", (unsigned)ref.n.late, (unsigned)ahead.n.used, (unsigned)ahead.n.late);
    const Run refEdit = play(0, true), aheadEdit = play(8, true);
    ok(refEdit.out == aheadEdit.out, "an edit between a prebuild and its step: the stale patch is not used");
    ok(refEdit.out != ref.out, "(the edit is heard)");
    ok(aheadEdit.n.late > 0, "the edited steps built in the interrupt");
    const Run refBind = play(0, false, true), aheadBind = play(8, false, true);
    ok(refBind.out == aheadBind.out, "a lane rebound to another engine after a prebuild: the spare is not copied into it");
    ok(aheadBind.n.late > 0 || aheadBind.n.used < ahead.n.used, "the rebound lane's locked starts did not take the spare");
    printf("prebuild: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
