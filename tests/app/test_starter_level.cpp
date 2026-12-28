// The Starters start about equally loud (K-weighted, ITU-R BS.1770 without its gate): a quiet one reads as broken. To
// fix one, turn `level` in its brief (content/deck/cards.json). Bare Bones is mono on purpose. DBOY_UPDATE_GOLDEN=1
// tests/build/starter_level_test records golden/starter_levels.txt: the reason goes in the pull request.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
#include "audio/Loudness.h"

using namespace app;

int audibleFailures();   // test_audible.cpp

namespace {
constexpr double kRate = 44100.0;
constexpr int kBlock = 32, kBars = 8;
// dB: loudest over quietest; side under middle, at least; the most the governor may move one before voices go; how far
// off its `loud` may be, and on its factory kit when it names a card kit
constexpr double kSpread = 3.5, kWidth = -35.0, kShed = 3.0, kTold = 1.0, kToldBare = 2.0;

struct Biquad {
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double operator()(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};
struct KWeight {   // the head's shelf, then the high-pass
    Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
    Biquad low{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
    double operator()(double x) { return low(shelf(x)); }
};

struct Level {
    double loud, width, body;   // body: the middle of the 10 ms peaks under the loud hits, dB
    double lanes[kLanes];
    double tops[kLanes];
    int heard = 0;   // as the instrument itself hears it (Project::loud)
};
constexpr double kSilent = -99.0;

// A block's load as the board would report it: over the governor's line until it has taken gRungs steps, then in the
// band where it holds.
int gRungs = 0;
const audio::Instrument* gInst = nullptr;
float fakeLoad() { return gInst->degradeLevel() < gRungs ? 0.90f : 0.80f; }

int rungsBeforeVoices(const Project& pj) {
    static Ladder lad;
    buildLadder(pj, lad);
    int n = 0;
    while (n < lad.count && lad.steps[n].action != cost::Action::StealVoice) ++n;
    return n;
}

Level play(Project& pj, int bpm, const char* name, const SampleLib& lib, bool busy = false) {
    Transport tp;
    // init is for a new one; a board goes through stopAllSound and clearFx
    auto fresh = std::make_unique<audio::Instrument>();
    audio::Instrument& inst = *fresh;
    inst.init(kRate, pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    if (busy) {
        gRungs = rungsBeforeVoices(pj);
        gInst = &inst;
        inst.setLoadSource(fakeLoad);
    }
    const int blocks = (int)(kBars * 4 * 60.0 / bpm * kRate / kBlock);
    KWeight kl, kr;
    audio::Loudness meter;
    meter.prepare((float)kRate);
    double sum = 0, mid = 1e-12, side = 1e-12;
    float l[kBlock], r[kBlock], top = 0;
    double lanes[kLanes] = {}, tops[kLanes] = {};
    std::vector<float> peaks;
    for (int b = 0; b < blocks; ++b) {
        inst.beginBlock();
        inst.render(l, r, kBlock);
        meter.take(l, r, kBlock, 1.0f);
        for (int p = 0; p < kLanes; ++p) {
            const double at = inst.laneLevel(p);
            lanes[p] += at * at;
            tops[p] = std::max(tops[p], at);
        }
        for (int i = 0; i < kBlock; ++i) {
            const double a = kl(l[i]), c = kr(r[i]);
            sum += a * a + c * c;
            mid += (l[i] + r[i]) * (l[i] + r[i]);
            side += (l[i] - r[i]) * (l[i] - r[i]);
            top = std::max({top, fabsf(l[i]), fabsf(r[i])});
        }
        if (b % 15 == 14) {
            peaks.push_back(top);
            top = 0;
        }
    }
    std::sort(peaks.begin(), peaks.end());
    if (busy && inst.degradeLevel() != gRungs)
        printf("starter_level: %s settled at step %d of %d\n", name, inst.degradeLevel(), gRungs);
    Level v{-0.691 + 10 * log10(sum / ((double)blocks * kBlock) + 1e-12),
            10 * log10(side / mid),
            20 * log10(peaks[peaks.size() / 2] / peaks[peaks.size() * 98 / 100] + 1e-9),
            {},
            {}};
    v.heard = meter.value();
    for (int p = 0; p < kLanes; ++p) v.lanes[p] = std::max(kSilent, 10 * log10(lanes[p] / blocks + 1e-12));
    for (int p = 0; p < kLanes; ++p) v.tops[p] = std::max(kSilent, 20 * log10(tops[p] + 1e-9));
    return v;
}

Level measure(const StarterDef& s, const SampleLib& lib, bool comp = false, bool busy = false) {
    static Project pj;
    makeNewProject(pj);
    dealStarter(pj, s.card, 0, true);
    if (comp) pj.fx.comp[0] = 1;
    return play(pj, s.bpm, s.name, lib, busy);
}

// A lane taken out of the World that plays it alone is about as loud as the World was. `pj`: ready to play
constexpr double kOutOfWorld = 6.0;   // dB, the lane's highest against its highest in the World
bool outOfWorlds(Project& pj, int bpm, const char* name, const SampleLib& lib) {
    uint32_t world = 0;
    for (int l = 0; l < kLanes; ++l)
        if (const LaneHead& h = pj.grounds[0].lanes[l]; !ownSounds(h)) {
            world |= 1u << l;
            pj.sounds[l].mute = 0;
        }
    if (!world) return true;
    const Level in = play(pj, bpm, name, lib);
    for (int l = 0; l < kLanes; ++l)
        if (world >> l & 1) pj.grounds[0].lanes[l].over = 0;
    const Level out = play(pj, bpm, name, lib);
    bool ok = true;
    for (int l = 0; l < kLanes; ++l) {
        if (!(world >> l & 1) || in.tops[l] <= -60.0) continue;
        const double by = out.tops[l] - in.tops[l];
        const bool fits = fabs(by) <= kOutOfWorld;
        printf("%-16s lane %2d out of its World: %+.1f dB%s\n", name, l + 1, by, fits ? "" : "  FAIL");
        ok &= fits;
    }
    return ok;
}

// A line per song: name, loudness, then its lanes, in tenths of a dB
constexpr double kSongMoves = 1.0, kLaneMoves = 1.5;   // dB: a bigger move has to be recorded
class Record {
   public:
    Record()
        : write_(getenv("DBOY_UPDATE_GOLDEN") != nullptr),
          f_(fopen(DBOY_GOLDEN_DIR "/starter_levels.txt", write_ ? "w" : "r")) {}
    ~Record() {
        if (f_) fclose(f_);
    }
    // false: `v` is not what was recorded
    bool holds(const char* name, const Level& v) {
        if (!f_) {
            printf("starter_level: FAIL: no golden/starter_levels.txt\n");
            return false;
        }
        if (write_) {
            fprintf(f_, "%s\t%.1f", name, v.loud);
            for (double x : v.lanes) fprintf(f_, "\t%.1f", x);
            fprintf(f_, "\n");
            return true;
        }
        char was[32] = "";
        double loud = 0;
        bool ok = fscanf(f_, " %31[^\t]\t%lf", was, &loud) == 2 && !strcmp(was, name);
        if (!ok) {
            printf("starter_level: FAIL: golden/starter_levels.txt has \"%s\" where %s belongs: record it again\n", was,
                   name);
            return false;
        }
        if (fabs(v.loud - loud) > kSongMoves) {
            printf("%-16s FAIL: %+.1f dB since it was recorded (at most %.1f)\n", name, v.loud - loud, kSongMoves);
            ok = false;
        }
        for (int p = 0; p < kLanes; ++p) {
            double lane = 0;
            if (fscanf(f_, "%lf", &lane) != 1) lane = 0;
            if (fabs(v.lanes[p] - lane) > kLaneMoves) {
                printf("%-16s FAIL: lane %d moved %+.1f dB in the mix since it was recorded (at most %.1f)\n", name,
                       p + 1, v.lanes[p] - lane, kLaneMoves);
                ok = false;
            }
        }
        return ok;
    }

   private:
    bool write_;
    FILE* f_;
};
}   // namespace

int main() {
    shippedPresets();
    static SampleLib lib;
    static std::vector<int16_t> store(kFactoryFrames);
    buildFactorySamples(lib, store.data(), store.size());
    double lo = 1e9, hi = -1e9;
    bool pass = true, held = true;
    Record record;
    for (const StarterDef& s : kStarters) {
        const Level v = measure(s, lib);
        lo = std::min(lo, v.loud);
        hi = std::max(hi, v.loud);
        held &= record.holds(s.name, v);
        const bool wide = v.width > kWidth || s.worlds[0].type == core::kNoUnit;
        pass &= wide;
        // what a busy board gives up before notes may not be the song's level
        const double shed = measure(s, lib, false, true).loud - v.loud;
        const bool steady = fabs(shed) <= kShed;
        pass &= steady;
        // with a card kit, `loud` holds on that kit (tools/card_kits.py); here it plays without
        const double told = (s.loud - v.heard) / 4.0;
        const bool tells = fabs(told) <= (s.cardKit ? kToldBare : kTold);
        pass &= tells;
        if (!tells)
            printf("%-16s FAIL: it plays at %.2f dB, its brief's `loud` is %+.2f off\n", s.name, -v.heard / 4.0, -told);
        printf("%-16s %6.1f LUFS, side %6.1f dB under the middle, %+.1f dB with %d governor steps taken%s%s\n", s.name,
               v.loud, -v.width, shed, gRungs, wide ? "" : "  FAIL: close to mono",
               steady ? "" : "  FAIL: the governor moves its level");
    }
    for (const StarterDef& s : kStarters) {
        static Project pj;
        makeNewProject(pj);
        dealStarter(pj, s.card, 0, true);
        pass &= outOfWorlds(pj, s.bpm, s.name, lib);
    }
    static Project demo;
    makeDemo(demo);
    pass &= outOfWorlds(demo, bpmOf(demo, demo.grounds[0].bpm), "DEMO", lib);
    constexpr int kDemoGrounds = 4;
    for (int g = 0; g < kDemoGrounds; ++g) {
        makeDemo(demo);
        if (g) demo.grounds[0] = demo.grounds[g];
        const char name[] = {'D', 'E', 'M', 'O', ' ', 'G', (char)('1' + g), 0};
        held &= record.holds(name, play(demo, bpmOf(demo, demo.grounds[0].bpm), name, lib));
    }
    printf("starter_level: %.1f dB between the quietest and the loudest (at most %.1f)\n", hi - lo, kSpread);
    pass &= hi - lo <= kSpread;
    // dB, at least; body: the music between the hits comes up, not only the volume
    constexpr double kCompAdds = 3.0, kCompBody = 3.0;
    const Level dry = measure(kStarters[0], lib), wet = measure(kStarters[0], lib, true);
    const double adds = wet.loud - dry.loud, body = wet.body - dry.body;
    printf("starter_level: COMP full up brings the music %.1f dB closer to its hits (at least %.1f)\n", body,
           kCompBody);
    if (body < kCompBody) {
        printf("starter_level: FAIL: COMP only turns the volume up\n");
        return 1;
    }
    printf("starter_level: COMP full up adds %.1f dB (at least %.1f)\n", adds, kCompAdds);
    if (adds < kCompAdds) {
        printf("starter_level: FAIL: COMP's MAKEUP does not make up what it takes\n");
        return 1;
    }
    if (!pass)
        printf(
            "starter_level: FAIL: turn `level` (or put `loud` right) in the brief (content/deck/cards.json), then tools/starters.py gen\n");
    if (!held)
        printf(
            "starter_level: FAIL: a sound changed how a song sits. Put it right (a lane's LEVEL), or record it with DBOY_UPDATE_GOLDEN=1 and say why in the pull request\n");
    return audibleFailures() == 0 && pass && held ? 0 : 1;
}
