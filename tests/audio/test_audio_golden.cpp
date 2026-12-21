// The audio render goldens: every scene below is rendered with the firmware's audio configuration (the lean voice, DBOY_COST_LEAN) and
// compared against tests/audio/golden. Scenes: the factory projects through the whole instrument, the sampler alone, each effect, a spread of
// library presets through lean::Part, and bench/render_ref's CATHODE patches.
//
// Two builds of this file (tests/CMakeLists.txt). audio_golden_test builds the DSP with -ffp-contract=off, so the arithmetic cannot depend on
// an inlining context, and its gate is exact: a scene passes when its render is bit-identical to the golden (the FNV-1a hash of every float).
// audio_golden_fw_test keeps the production flags (contraction on, as on the board) and passes a scene that moved when the SNR of its stored
// windows against the render is at least 60 dB. The tolerance is the index's last column ("exact" or dB; DBOY_AUDIO_GOLDEN_TOL for a new
// scene). Every scene that is not bit-identical is printed with its SNR, so a reviewer can tell arithmetic drift (about 100 dB: a 1e-5
// change of one filter coefficient) from a change in the sound (well under 60). A scene with no golden, a golden with no scene (a rename),
// a NaN or Inf, or a silent render fails.
//
// The exact hashes hold for one host (x86-64) and one glibc: makeParams calls libm, whose last bits change between versions. CI's runner
// image is pinned for that reason (.github/workflows/ci.yml); an image bump that moves them is a regenerate with a manifest line. The index
// records the toolchain the goldens were made on. Never compare these hashes with WASM or ARM.
//
//   DBOY_UPDATE_GOLDEN=1 tests/build/audio_golden_test     rewrites the goldens (keeping each scene's tolerance); the same for
//                                                          audio_golden_fw_test. A changed golden needs a line in docs/CHANGE_MANIFEST.md
//                                                          (tools/check_manifest.py, in CI). When the gate fails in CI, the quick job
//                                                          uploads the runner's regenerated goldens as the artifact "audio-golden".
//   tests/build/audio_golden_test SCENE                     renders only the scenes whose name starts with SCENE
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gnu/libc-version.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <nemesis/dsp/CathodeOscCore.h>
#include <nemesis/dsp/CathodeVoiceEngine.h>
#include <nemesis/dsp/ForkConfig.h>

#include "../../bench/render_ref_patches.h"
#include "PresetHost.h"
#include "app/Model.h"
#include "app/CostBridge.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "audio/PatchMap.h"
#include "lean/LeanPart.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
constexpr int kWindows = 3, kWindowFrames = 256;   // what is stored per scene: three windows of stereo frames, at 10%, 50% and 90%
constexpr double kExact = INFINITY;
double parseTol(const char* w) { return strcmp(w, "exact") == 0 ? kExact : atof(w); }
const double kNewTol = parseTol(DBOY_AUDIO_GOLDEN_TOL);   // a new scene's tolerance

std::string toolchain() {
#if defined(__clang__)
    std::string c = std::string("clang-") + __clang_version__;
#else
    std::string c = std::string("gcc-") + __VERSION__;
#endif
    for (char& ch : c) if (ch == ' ') ch = '_';
    return c + "/glibc-" + gnu_get_libc_version();
}

struct Render { std::vector<float> lr; };   // interleaved L/R
struct Scene { std::string name; std::function<void(Render&)> render; };

void firmwareDsp() {   // the firmware's DSP settings (main.cpp), as tests/app/render_song.cpp sets them
    nemesis::dsp::CathodeOscCore::setLazyMacro(true);
    namespace fc = nemesis::dsp::fork;
    fc::Config::idleMatrixSkip = true;
    fc::Config::skipSilentSlots = true;
    fc::Config::filterOversample = 2;
    fc::Config::pdOversample = 4;
    fc::Config::driveOversample = 2;
    fc::Config::classicOversample = 0;
    fc::Config::stereoTwin = true;
    fc::Config::lanes = false;
}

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

// The whole instrument playing `pj` for `seconds` from the top.
void playProject(Project& pj, double seconds, Render& out) {
    firmwareDsp();
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, factoryLib());
    tp.playing = 1;
    tp.playGen = 1;
    const int blocks = (int)(seconds * kRate / kBlock);
    float l[kBlock], r[kBlock];
    out.lr.reserve((size_t)blocks * kBlock * 2);
    for (int b = 0; b < blocks; ++b) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) { out.lr.push_back(l[i]); out.lr.push_back(r[i]); }
    }
    delete inst;
}

Scene factory(int i, const char* name) {
    return {std::string("factory-") + name, [i](Render& o) {
                static Project pj;
                makeFactoryProject(i, pj);
                playProject(pj, 4.0, o);
            }};
}

// The type flip's proof (X04 #138): app::makeExactScene, its sliced lane's sample cut in four. Rendered on today's model before the flip and
// through the converter after it: its golden must not move.
Scene exactScene() {
    return {"exact-v10", [](Render& o) {
                static Project pj;
                makeExactScene(pj);
                const SampleLib& lib = factoryLib();
                const int smp = 5;   // the sliced lane's sample (DEMO's lane 10)
                SliceMap* m = sliceMapFor(pj, smp);
                m->sample = smp;
                m->count = 4;
                m->frames = lib.items[smp].length;
                for (int k = 0; k < 4; ++k) m->s[k] = Slice{lib.items[smp].length / 4 * (uint32_t)k, (int8_t)(k - 1), (uint8_t)(127 - 10 * k), 0, 0};
                playProject(pj, 4.0, o);
            }};
}

// The default project with only its sampler lanes playing (lane = sound: today's part C's lanes).
void soloSampler(Project& pj) {
    for (Sound& s : pj.sounds) s.mute = s.engine != core::unit::Sampler;
}

Scene sampler() {
    return {"sampler-drums", [](Render& o) {
                static Project pj;
                makeDefaultProject(pj);
                soloSampler(pj);   // the drums a new project plays
                playProject(pj, 3.0, o);
            }};
}

// The default project (drums and part A) with one effect engaged. Its effects rows go by sound (lane = sound): today's part A is lanes 1-3,
// its drums lanes 8-10.
constexpr int kPartA[] = {0, 1, 2}, kDrums[] = {7, 8, 9};
Scene effect(const char* name, std::function<void(Project&)> set) {
    return {std::string("fx-") + name, [set](Render& o) {
                static Project pj;
                makeDefaultProject(pj);
                set(pj);
                playProject(pj, 3.0, o);
            }};
}

// A library preset through lean::Part: a four-note chord held for 3/4 of a second, then released.
Scene leanPreset(int id) {
    return {"lean-" + std::to_string(id), [id](Render& o) {
                firmwareDsp();
                static audio::SharedTables tables;
                static bool built = false;
                if (!built) { tables.build(); built = true; }
                static Sound part;
                memset(&part, 0, sizeof part);
                defaultSynthPages(audio::sounds::pagesOf(part));
                if (!presetLoad(id) || !applyPresetIndex(audio::sounds::pagesOf(part), id)) { printf("FAIL lean-%d: no preset %d in the library\n", id, id); return; }
                audio::Patch patch;
                audio::makePatch(part, nullptr, 0, 0, patch);
                lean::Params prm;
                lean::makeParams(patch, tables, prm);
                auto* lp = new lean::Part;
                lp->init((float)kRate, tables);
                const int notes[] = {48, 55, 60, 64};
                for (int n : notes) lp->noteOn(n, 0.8f, prm);
                const int blocks = (int)(1.0 * kRate / kBlock);
                float l[kBlock], r[kBlock];
                for (int b = 0; b < blocks; ++b) {
                    if (b == blocks * 3 / 4) for (int n : notes) lp->noteOff(n);
                    memset(l, 0, sizeof l);
                    memset(r, 0, sizeof r);
                    lp->render(l, r, kBlock);
                    for (int i = 0; i < kBlock; ++i) { o.lr.push_back(l[i]); o.lr.push_back(r[i]); }
                }
                delete lp;
            }};
}

// Every preset on the list (the factory's three, then the library the card is given) loaded on lane 1 as BROWSE loads it (its pages, its voices
// trimmed to the budget, its sends and amp, the shared effects' settings it brings) and played through the whole instrument at 0 dB: a phrase
// with a chord, one second each, one after the other. X06 #140: recorded on the model before the cutover and on v10, bit-identical. C06 #334:
// the version 1 files read through the any-engine record (converted as they are read) and applyPresetSound, bit-identical again.
Scene presetLibrary() {
    return {"presets-library", [](Render& o) {
                for (int k = 0; k < presetCount(); ++k) {
                    const int id = presetIdAt(k);
                    if (presetEngine(id) != core::unit::Cathode) continue;   // (the engines' own presets are not CATHODE pages)
                    static Project pj;
                    makeNewProject(pj);
                    pj.bpm = 150;
                    Sound& s = pj.sounds[0];
                    s.colour[engines::colour::LEVEL] = 0;
                    s.voices = 2;   // what a preset with no voices of its own keeps (the factory's three): the old model's part A had two
                    if (!presetLoad(id)) { printf("FAIL presets-library: preset %d does not load\n", id); return; }
                    if (!applyPresetSound(s.engine, s.params, s.colour, id)) { printf("FAIL presets-library: preset %d does not apply\n", id); return; }
                    applyPresetFx(pj, 0, id);   // after the sound: the sends live in COLOUR
                    if (presetVoices(id) > 0) {
                        s.voices = (uint8_t)presetVoices(id);
                        fitVoicesToBudget(pj, 0);
                    }
                    s.preset = (int16_t)id;
                    Ground& g = pj.grounds[0];
                    static const int8_t kNotes[] = {0, 7, 12, 7, 3, 10, 15, 10};
                    LaneHead& h = g.lanes[0];
                    h.root = 48;
                    h.len = 16;
                    for (int j = 0; j < 16; j += 2) {
                        StepCore& st = stepAt(g, 0, j);
                        st.flags = kStepOn;
                        st.note = kNotes[j / 2];
                        st.vel = j % 8 ? 90 : 120;
                        st.gate = 8;
                    }
                    for (const int j : {0, 8}) setLock(g, stepPos(0, j), lockKeyOfStep(LS_CHORD), 2);
                    refreshIdle(pj);
                    playProject(pj, 1.0, o);
                }
            }};
}

// bench/render_ref's CATHODE patches, as render_ref plays them (five held notes), for half a second.
Scene cathode(const render_ref::Patch& p) {
    return {"cathode-" + p.name, [&p](Render& o) {
                using namespace nemesis::dsp;
                CathodeOscCore::setLazyMacro(false);
                auto* eng = new CathodeVoiceEngine;
                eng->prepare(kRate);
                eng->setVoiceCount(5);
                for (int v = 0; v < CathodeVoiceEngine::kMaxVoices; ++v) {
                    auto& stage = eng->voiceAt(v).outputStage();
                    p.setup(stage.voice());
                    stage.amp().setAttackMs(5.0f);
                    stage.amp().setDecayMs(30.0f);
                    stage.amp().setSustain(0.8f);
                    stage.amp().setReleaseMs(200.0f);
                }
                eng->reset();
                for (int n : {36, 48, 55, 64, 76}) eng->noteOn(n, 0.8f);
                const int frames = (int)(kRate / 2);
                o.lr.reserve(2 * (size_t)frames);
                for (int i = 0; i < frames; ++i) { auto s = eng->processSample(); o.lr.push_back((float)s.left); o.lr.push_back((float)s.right); }
                delete eng;
            }};
}

std::vector<Scene> scenes() {
    std::vector<Scene> s;
    for (int i = 0; i < kFactoryProjects; ++i) {
        std::string n = factoryProjectName(i);
        for (char& c : n) c = (char)tolower((unsigned char)c);
        s.push_back(factory(i, n.c_str()));
    }
    s.push_back(exactScene());
    s.push_back(sampler());
    s.push_back(effect("delay", [](Project& p) { for (int i : kPartA) setSend(p, i, 0, 90); for (int i : kDrums) setSend(p, i, 0, 70); }));
    s.push_back(effect("reverb", [](Project& p) { for (int i : kPartA) setSend(p, i, 1, 100); for (int i : kDrums) setSend(p, i, 1, 80); }));
    s.push_back(effect("chorus", [](Project& p) { p.fx.slots[0] = SLOT_CHORUS; for (int i : kPartA) setSend(p, i, 0, 110); }));   // (X10b: the chorus in slot A)
    s.push_back(effect("comp", [](Project& p) { p.fx.comp[0] = 1; p.fx.comp[1] = 50; p.fx.comp[2] = 6; }));
    s.push_back(effect("amp", [](Project& p) { p.fx.amp[0][0] = 2; p.fx.amp[0][1] = 100; p.fx.amp[7][0] = 4; p.fx.amp[7][1] = 70; }));   // (two amp slots: the first lane of each)
    for (int id : {10, 22, 34, 52, 62, 77, 91, 119}) s.push_back(leanPreset(id));
    s.push_back(presetLibrary());
    for (const auto& p : render_ref::patches()) s.push_back(cathode(p));
    return s;
}

uint64_t fnv(const std::vector<float>& x) {
    uint64_t h = 1469598103934665603ull;
    const auto* b = reinterpret_cast<const uint8_t*>(x.data());
    for (size_t i = 0; i < x.size() * sizeof(float); ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

std::vector<float> windows(const std::vector<float>& lr) {
    const size_t frames = lr.size() / 2;
    std::vector<float> w;
    for (double at : {0.1, 0.5, 0.9}) {
        size_t f0 = (size_t)(at * (double)frames);
        if (f0 + kWindowFrames > frames) f0 = frames > (size_t)kWindowFrames ? frames - kWindowFrames : 0;
        for (size_t f = f0; f < f0 + kWindowFrames && f < frames; ++f) { w.push_back(lr[2 * f]); w.push_back(lr[2 * f + 1]); }
    }
    return w;
}

struct Golden { size_t frames = 0; uint64_t hash = 0; double tolDb = kNewTol; };

std::string dir() { return DBOY_AUDIO_GOLDEN_DIR; }

std::map<std::string, Golden> readIndex(std::string& madeOn) {
    std::map<std::string, Golden> g;
    FILE* f = fopen((dir() + "/index.txt").c_str(), "r");
    if (!f) return g;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char word[256];
        if (sscanf(line, "# toolchain %255s", word) == 1) madeOn = word;
        if (line[0] == '#' || line[0] == '\n') continue;
        char name[256];
        unsigned long long frames, hash;
        if (sscanf(line, "%255s %llu %llx %255s", name, &frames, &hash, word) == 4)
            g[name] = {(size_t)frames, (uint64_t)hash, parseTol(word)};
    }
    fclose(f);
    return g;
}

bool readWindows(const std::string& name, std::vector<float>& w) {
    FILE* f = fopen((dir() + "/" + name + ".f32").c_str(), "rb");
    if (!f) return false;
    float v;
    while (fread(&v, sizeof v, 1, f) == 1) w.push_back(v);
    fclose(f);
    return true;
}

double snrDb(const std::vector<float>& ref, const std::vector<float>& got) {
    if (ref.size() != got.size()) return -INFINITY;
    double sig = 0, err = 0;
    for (size_t i = 0; i < ref.size(); ++i) { sig += (double)ref[i] * ref[i]; err += ((double)ref[i] - got[i]) * ((double)ref[i] - got[i]); }
    if (err == 0) return INFINITY;
    if (sig == 0) return -INFINITY;
    return 10 * log10(sig / err);
}

}  // namespace

int main(int argc, char** argv) {
    shippedPresets();
    const bool update = getenv("DBOY_UPDATE_GOLDEN") != nullptr;
    const char* only = argc > 1 ? argv[1] : nullptr;
    std::string madeOn;
    std::map<std::string, Golden> golden = readIndex(madeOn), next;
    const std::string here = toolchain();
    const bool foreign = madeOn != here;
    int fails = 0, moved = 0, n = 0;
    std::map<std::string, bool> seen;
    for (const Scene& sc : scenes()) {
        if (only && sc.name.rfind(only, 0) != 0) continue;
        ++n;
        seen[sc.name] = true;
        Render r;
        sc.render(r);
        size_t bad = 0;
        double peak = 0;
        for (float v : r.lr) { if (!std::isfinite(v)) ++bad; else peak = fmax(peak, fabs(v)); }
        const size_t frames = r.lr.size() / 2;
        const uint64_t h = fnv(r.lr);
        const std::vector<float> w = windows(r.lr);
        if (bad || frames == 0) { printf("FAIL %s: %zu NaN/Inf samples, %zu frames\n", sc.name.c_str(), bad, frames); ++fails; }
        if (peak == 0) { printf("FAIL %s: silent\n", sc.name.c_str()); ++fails; }
        auto it = golden.find(sc.name);
        if (update) {
            double sum = 0;
            for (float v : r.lr) sum += (double)v * v;
            printf("%-26s %7zu frames  peak %.3f  rms %.4f\n", sc.name.c_str(), frames, peak, sqrt(sum / (double)r.lr.size()));
            next[sc.name] = {frames, h, it != golden.end() ? it->second.tolDb : kNewTol};
            FILE* f = fopen((dir() + "/" + sc.name + ".f32").c_str(), "wb");
            if (!f || fwrite(w.data(), sizeof(float), w.size(), f) != w.size()) { printf("FAIL %s: cannot write its golden\n", sc.name.c_str()); ++fails; }
            if (f) fclose(f);
            continue;
        }
        if (it == golden.end()) { printf("FAIL %s: no golden (a new or renamed scene: DBOY_UPDATE_GOLDEN=1, and a line in docs/CHANGE_MANIFEST.md)\n", sc.name.c_str()); ++fails; continue; }
        const Golden& g = it->second;
        if (g.frames != frames) { printf("FAIL %s: %zu frames, the golden has %zu\n", sc.name.c_str(), frames, g.frames); ++fails; continue; }
        if (g.hash == h) continue;   // bit-identical
        std::vector<float> ref;
        const double snr = readWindows(sc.name, ref) ? snrDb(ref, w) : -INFINITY;
        const double tol = g.tolDb;
        ++moved;
        if (snr >= tol) printf("moved %s: not bit-identical, SNR %.1f dB against the golden (passes at %.0f dB)\n", sc.name.c_str(), snr, tol);
        else if (std::isinf(tol)) { printf("FAIL %s: not bit-identical, SNR %.1f dB against the golden (the gate is exact)\n", sc.name.c_str(), snr); ++fails; }
        else { printf("FAIL %s: SNR %.1f dB against the golden, under its tolerance of %.0f dB\n", sc.name.c_str(), snr, tol); ++fails; }
    }
    if (!only) {
        for (const auto& [name, g] : golden)
            if (!seen.count(name)) {
                if (update) { remove((dir() + "/" + name + ".f32").c_str()); continue; }
                printf("FAIL %s: a golden with no scene (removed or renamed: DBOY_UPDATE_GOLDEN=1, and a line in docs/CHANGE_MANIFEST.md)\n", name.c_str());
                ++fails;
            }
    }
    if (update) {
        if (only) for (const auto& [name, g] : golden) if (!next.count(name)) next[name] = g;
        FILE* f = fopen((dir() + "/index.txt").c_str(), "w");
        if (!f) { printf("FAIL cannot write %s/index.txt\n", dir().c_str()); return 1; }
        fprintf(f, "# scene frames fnv1a64 tolerance (exact, or an SNR in dB): tests/audio/test_audio_golden.cpp. A change here needs a line in docs/CHANGE_MANIFEST.md\n");
        fprintf(f, "# toolchain %s\n", here.c_str());
        for (const auto& [name, g] : next) {
            if (std::isinf(g.tolDb)) fprintf(f, "%s %zu %016llx exact\n", name.c_str(), g.frames, (unsigned long long)g.hash);
            else fprintf(f, "%s %zu %016llx %.0f\n", name.c_str(), g.frames, (unsigned long long)g.hash, g.tolDb);
        }
        fclose(f);
        printf("wrote %zu audio goldens to %s\n", next.size(), dir().c_str());
        return fails ? 1 : 0;
    }
    printf("%d scenes, %d not bit-identical, %d failed\n", n, moved, fails);
    if (fails && foreign) printf("(the goldens were made on %s, this is %s: see the note at the top of tests/audio/test_audio_golden.cpp)\n", madeOn.c_str(), here.c_str());
    if (fails) { printf("audio goldens: %d FAILED\n", fails); return 1; }
    printf("audio goldens: all within tolerance\n");
    return 0;
}
