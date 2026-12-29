// VARY (app/Vary.h) on every sound we ship: it changes, it sounds, about as loud as it was, and what tunes it stays.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Loudness.h"
#include "PresetHost.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/PresetSound.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Vary.h"
#include "audio/Instrument.h"
#include "engines/Registry.h"

using namespace app;

namespace {
constexpr int kRate = 44100, kBlock = 32, kWays = 3;
constexpr int kAmounts[] = {5, 12, kVaryFull};
// louder or softer than the sound it came from, dB: at most; and what one in thirty may pass
constexpr double kMostOff[] = {10.0, 15.0, 20.0}, kUsual = 9.0;
int failures = 0, checks = 0;
void ok(bool c, const std::string& m) {
    ++checks;
    if (c) return;
    ++failures;
    printf("  FAIL %s\n", m.c_str());
}

double level(const Sound& s) {
    static Project pj;
    static SampleLib lib;
    static std::vector<int16_t> store;
    if (store.empty()) {
        store.resize(kFactoryFrames);
        buildFactorySamples(lib, store.data(), store.size());
    }
    makeProject(pj, engines::paramsOf);
    pj.sounds[0] = s;
    pj.bpm = 120;
    Ground& g = pj.grounds[0];
    g.lanes[0].root = roleDesc((uint8_t)s.role).home;
    setStepOn(stepAt(g, 0, 0), true);
    stepAt(g, 0, 0).gate = 120;
    const auto inst = std::make_unique<audio::Instrument>();
    Transport tp;
    inst->init(kRate, pj, tp, lib);
    tp.playing = 1;
    tp.playGen = 1;
    std::vector<float> L, R;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < kRate / kBlock; ++b) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        L.insert(L.end(), l, l + kBlock);
        R.insert(R.end(), r, r + kBlock);
    }
    return loudness(L, R, kRate);
}

struct Tally {
    int n = 0, off = 0;
    double worst = 0;
    std::string at;
};
}   // namespace

int main(int argc, char** argv) {
    const std::string tmp = "/tmp/dboy_vary_" + std::to_string(getpid());
    mkdir(tmp.c_str(), 0755);
    DirPresets files(DBOY_ENGINE_PRESETS, tmp + "/INDEX.PIX");
    presetsInit(new PresetInfo[kPresetCap], kPresetCap);
    ok(presetsOpen(files).count > 100, "the engines' presets open");
    std::map<std::string, Tally> by[3];
    const int every = argc > 1 ? atoi(argv[1]) : 1;
    for (int k = 0; k < presetCount(); k += every) {
        const int id = presetIdAt(k);
        const UnitId engine = presetEngine(id);
        const engines::EngineDesc* d = engines::find(engine);
        if (!d || engine == core::unit::Grain || !presetLoad(id)) continue;   // GRAIN needs the card's samples
        static Project pj;
        makeProject(pj, engines::paramsOf);
        makeSound(pj.sounds[0], engine, engines::paramsOf);
        Sound s;
        FxSettings fx;
        if (!presetSound(pj, 0, id, s, fx)) continue;
        s.colour[engines::colour::REVERB] = s.colour[engines::colour::DELAY] = 0;
        const double was = level(s);
        if (was < -80) continue;   // (a wavetable the test has no bank for)
        for (int t = 0; t < kWays; ++t) {
            const int far = (k / every + t) % 3,
                      amount = kAmounts[far];   // every way at one amount: a third of the time
            const uint32_t seed = core::mix32((uint32_t)(id * 16 + t));
            Sound v = s;
            ok(!vary(engine, v.params, 0, seed) && !memcmp(&v, &s, sizeof v), "nothing moves at 0");
            const int n = vary(engine, v.params, amount, seed);
            const std::string name =
                std::string(d->name) + " " + presetName(id) + " " + std::to_string(amount * 5) + " %";
            Sound full = s;
            vary(engine, full.params, kVaryFull, seed);
            for (int i = 0; i < d->nParams; ++i)
                ok((v.params[i] - s.params[i]) * (full.params[i] - s.params[i]) >= 0 &&
                       abs(v.params[i] - s.params[i]) <= abs(full.params[i] - s.params[i]) + 1,
                   name + ": " + d->params[i].name + " goes one way as the amount grows");
            int moved = 0;
            for (int i = 0; i < d->nParams; ++i) {
                ok((v.params[i] > 0) == (s.params[i] > 0) && !v.params[i] == !s.params[i],
                   name + ": " + d->params[i].name + " is as on, off or down as it was");
                const core::ParamDef& p = d->params[i];
                moved += v.params[i] != s.params[i];
                ok(v.params[i] >= p.lo && v.params[i] <= p.hi, name + ": " + p.name + " in its range");
                if (p.show == core::Display::List || (p.show == core::Display::Semis && strncmp(p.name, "BEND", 4)) ||
                    !strcmp(p.name, "TUNE") || !strncmp(p.name, "TUNE ", 5))
                    ok(v.params[i] == s.params[i], name + ": " + p.name + " stays");
            }
            ok(moved && moved == n, name + ": some knobs move");
            const double dB = level(v) - was;
            Tally& y = by[far][d->name];
            ++y.n;
            y.off += fabs(dB) > kUsual;
            if (fabs(dB) > fabs(y.worst)) y.worst = dB, y.at = presetName(id);
            std::string what;
            for (int i = 0; i < d->nParams; ++i)
                if (v.params[i] != s.params[i])
                    what += std::string(" ") + d->params[i].name + " " + std::to_string(s.params[i]) + ">" +
                        std::to_string(v.params[i]);
            char at[24];
            snprintf(at, sizeof at, ": %+.1f dB:", dB);
            ok(fabs(dB) <= kMostOff[far], name + at + what);
        }
    }
    int all = 0, off = 0;
    for (int k = 0; k < 3; ++k)
        for (const auto& [name, y] : by[k]) {
            printf("%d %% %s: %d, %d off, worst %+.1f dB (%s)\n", kAmounts[k] * 5, name.c_str(), y.n, y.off, y.worst,
                   y.at.c_str());
            all += y.n, off += y.off;
        }
    ok(off * 30 <= all, "a varied sound is about as loud: " + std::to_string(off) + " of " + std::to_string(all));
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
