// The twelve Starters start about equally loud (release review D11): the first eight bars of each, rendered through the whole instrument on the
// board's PRISM lanes, sit within 3 dB of each other in K-weighted loudness (ITU-R BS.1770, without its gate: a Starter has no silence to gate).
// A quiet one reads as broken when PROJECTS steps through them. `level` in the Starter's brief (content/deck/cards.json) is what to turn. Each
// one with a world is also in stereo; Bare Bones is a plain centre kit on purpose.
//   ctest --test-dir tests/build -R starter_level
#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "PresetHost.h"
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
constexpr double kSpread = 3.0, kWidth = -35.0;   // dB: the loudest Starter over the quietest at most, and the side under the middle at least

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

struct Level { double loud, width; };

Level measure(const StarterDef& s, const SampleLib& lib, bool comp = false) {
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
    const int blocks = (int)(kBars * 4 * 60.0 / s.bpm * kRate / kBlock);
    KWeight kl, kr;
    double sum = 0, mid = 1e-12, side = 1e-12;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < blocks; ++b) {
        inst.beginBlock();
        inst.render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) {
            const double a = kl(l[i]), c = kr(r[i]);
            sum += a * a + c * c;
            mid += (l[i] + r[i]) * (l[i] + r[i]);
            side += (l[i] - r[i]) * (l[i] - r[i]);
        }
    }
    return {-0.691 + 10 * log10(sum / ((double)blocks * kBlock) + 1e-12), 10 * log10(side / mid)};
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
        printf("%-16s %6.1f LUFS, side %6.1f dB under the middle%s\n", s.name, v.loud, -v.width, wide ? "" : "  FAIL: close to mono");
    }
    printf("starter_level: %.1f dB between the quietest and the loudest (at most %.1f)\n", hi - lo, kSpread);
    pass &= hi - lo <= kSpread;
    // COMP's one knob is how a song gets loud (audio review 9): full up it adds this much at least
    constexpr double kCompAdds = 3.0;
    const double adds = measure(kStarters[0], lib, true).loud - measure(kStarters[0], lib).loud;
    printf("starter_level: COMP full up adds %.1f dB (at least %.1f)\n", adds, kCompAdds);
    if (adds < kCompAdds) { printf("starter_level: FAIL: COMP's MAKEUP does not make up what it takes\n"); return 1; }
    if (!pass) printf("starter_level: FAIL: turn `level` in the brief (content/deck/cards.json), then tools/starters.py gen\n");
    return audibleFailures() == 0 && pass ? 0 : 1;
}
