// The twelve Starters start about equally loud (release review D11): the first eight bars of each, rendered through the whole instrument on the
// board's PRISM lanes, sit within 3 dB of each other in K-weighted loudness (ITU-R BS.1770, without its gate: a Starter has no silence to gate).
// A quiet one reads as broken when PROJECTS steps through them. `level` in the Starter's brief (content/deck/cards.json) is what to turn. Each
// one with a world is also in stereo; Bare Bones is a plain centre kit on purpose. With the governor at its last step before voices, each keeps its level.
//   ctest --test-dir tests/build -R starter_level
#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "PresetHost.h"
#include "app/CostBridge.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Starters.h"
#include "audio/Instrument.h"

using namespace app;

int audibleFailures();   // test_audible.cpp

namespace {
constexpr double kRate = 48000.0;   // BS.1770 gives its filters at this rate
constexpr int kBlock = 32, kBars = 8;
constexpr double kSpread = 3.0, kWidth = -35.0, kShed = 3.0;   // dB: the loudest Starter over the quietest at most, and the side under the middle at least; the most the governor may move one before voices go

struct Biquad {
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double operator()(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};
struct KWeight {   // BS.1770's two stages: the head's shelf, then the high-pass
    Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
    Biquad low{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
    double operator()(double x) { return low(shelf(x)); }
};

struct Level { double loud, width, body; };   // body: the middle of the 10 ms peaks under the loud hits, dB

// A block's load as the board would report it: over the governor's line until it has taken gRungs steps, then in the band where it holds still.
int gRungs = 0;
const audio::Instrument* gInst = nullptr;
float fakeLoad() { return gInst->degradeLevel() < gRungs ? 0.90f : 0.80f; }

// The first gRungs steps before any voice goes: what a busy song gives up first.
int rungsBeforeVoices(const Project& pj) {
    static Ladder lad;
    buildLadder(pj, lad);
    int n = 0;
    while (n < lad.count && lad.steps[n].action != cost::Action::StealVoice) ++n;
    return n;
}

Level measure(const StarterDef& s, const SampleLib& lib, bool comp = false, bool busy = false) {
    static Project pj;
    makeNewProject(pj);
    dealStarter(pj, s.card, 0, true);
    if (comp) pj.fx.comp[0] = 1;   // MIX's COMP, all the way up: its other values as a new project has them
    Transport tp;
    auto fresh = std::make_unique<audio::Instrument>();   // (init is for a new one; a board that loads song after song goes through stopAllSound and clearFx)
    audio::Instrument& inst = *fresh;
    inst.init(kRate, pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    if (busy) {
        gRungs = rungsBeforeVoices(pj);
        gInst = &inst;
        inst.setLoadSource(fakeLoad);
    }
    const int blocks = (int)(kBars * 4 * 60.0 / s.bpm * kRate / kBlock);
    KWeight kl, kr;
    double sum = 0, mid = 1e-12, side = 1e-12;
    float l[kBlock], r[kBlock], top = 0;
    std::vector<float> peaks;   // of each 10 ms (15 blocks)
    for (int b = 0; b < blocks; ++b) {
        inst.beginBlock();
        inst.render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) {
            const double a = kl(l[i]), c = kr(r[i]);
            sum += a * a + c * c;
            mid += (l[i] + r[i]) * (l[i] + r[i]);
            side += (l[i] - r[i]) * (l[i] - r[i]);
            top = std::max({top, fabsf(l[i]), fabsf(r[i])});
        }
        if (b % 15 == 14) { peaks.push_back(top); top = 0; }
    }
    std::sort(peaks.begin(), peaks.end());
    if (busy && inst.degradeLevel() != gRungs) printf("starter_level: %s settled at step %d of %d\n", s.name, inst.degradeLevel(), gRungs);
    return {-0.691 + 10 * log10(sum / ((double)blocks * kBlock) + 1e-12), 10 * log10(side / mid), 20 * log10(peaks[peaks.size() / 2] / peaks[peaks.size() * 98 / 100] + 1e-9)};
}
}  // namespace

int main() {
    shippedPresets();
    static SampleLib lib;
    static std::vector<int16_t> store(kFactoryFrames);
    buildFactorySamples(lib, store.data(), store.size());
    double lo = 1e9, hi = -1e9;
    bool pass = true;
    for (const StarterDef& s : kStarters) {
        const Level v = measure(s, lib);
        lo = std::min(lo, v.loud);
        hi = std::max(hi, v.loud);
        const bool wide = v.width > kWidth || s.worlds[0].type == core::kNoUnit;
        pass &= wide;
        // a busy board gives up detail before it gives up notes, and none of that detail may be the song's level (audio review 1)
        const double shed = measure(s, lib, false, true).loud - v.loud;
        const bool steady = fabs(shed) <= kShed;
        pass &= steady;
        printf("%-16s %6.1f LUFS, side %6.1f dB under the middle, %+.1f dB with %d governor steps taken%s%s\n", s.name, v.loud, -v.width, shed, gRungs,
               wide ? "" : "  FAIL: close to mono", steady ? "" : "  FAIL: the governor moves its level");
    }
    printf("starter_level: %.1f dB between the quietest and the loudest (at most %.1f)\n", hi - lo, kSpread);
    pass &= hi - lo <= kSpread;
    // COMP's one knob is how a song gets loud (audio review 9): full up it adds this much at least
    constexpr double kCompAdds = 3.0, kCompBody = 3.0;   // ... and it brings the music up between the hits, not only the volume (fresh audio review 6)
    const Level dry = measure(kStarters[0], lib), wet = measure(kStarters[0], lib, true);
    const double adds = wet.loud - dry.loud, body = wet.body - dry.body;
    printf("starter_level: COMP full up brings the music %.1f dB closer to its hits (at least %.1f)\n", body, kCompBody);
    if (body < kCompBody) { printf("starter_level: FAIL: COMP only turns the volume up\n"); return 1; }
    printf("starter_level: COMP full up adds %.1f dB (at least %.1f)\n", adds, kCompAdds);
    if (adds < kCompAdds) { printf("starter_level: FAIL: COMP's MAKEUP does not make up what it takes\n"); return 1; }
    if (!pass) printf("starter_level: FAIL: turn `level` in the brief (content/deck/cards.json), then tools/starters.py gen\n");
    return audibleFailures() == 0 && pass ? 0 : 1;
}
