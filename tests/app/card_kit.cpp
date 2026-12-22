// The card kits' bench (M27): what tools/card_kits.py needs from the C++, so the tool never writes the file format or guesses a level.
//   card_kit < spec      one job per line; a kit is described first, then used:
//     kit <NAME>                                     a new kit, its effects the defaults
//     file <n> <folder>/<file.wav> <path>            the pack file a sound plays, sorted by name; `tags <folder> <TAGS.TXT>` once per folder
//     fx <view> <index> <value>                      one stored effect value
//     sound <lane> <unit> <role> <voices> <trim>     lane 0 first; then its values:
//     p <index> <value> | c <index> <value>          the engine's (a sampler's: see s) and COLOUR's, as stored
//     s <PAGE> <knob> <value>                        a sampler page's knob by its names, a list's value by its word
//     sample <folder>/<file.wav>                     what a sampler or GRAIN sound plays
//     write <file.KIT>
//     level                                          a line per lane: `level <lane> <loudness dB> <peak dBFS>` (one hit, dry: preset_lab's measure)
//     play <Starter card> <seconds> <break lane> <out.wav>   the Starter's Ground on this kit; the break lane, hit once a pass, joins half-way
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "PresetHost.h"
#include "app/FxParams.h"
#include "app/Kit.h"
#include "app/Params.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "app/Slicer.h"
#include "app/Starters.h"
#include "audio/Instrument.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

using namespace app;

namespace {

constexpr int kRate = 44100, kBlock = 32;   // count-ok: the board's rate and block
constexpr int kPages[] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};

struct Lib {   // the built-in samples, then the kit's own, sorted by name as the card's are
    SampleLib lib;
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    std::vector<std::unique_ptr<std::string>> names;
    std::vector<std::unique_ptr<std::vector<int16_t>>> audio;
    Lib() { buildFactorySamples(lib, store.data(), store.size()); }
    bool add(const std::string& name, const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
        const auto rd = [&](size_t at, int n) { uint32_t v = 0; for (int i = 0; i < n && at + (size_t)i < b.size(); ++i) v |= (uint32_t)b[at + (size_t)i] << (8 * i); return v; };
        uint32_t rate = 0;
        auto x = std::make_unique<std::vector<int16_t>>();
        for (size_t at = 12; at + 8 <= b.size(); at += 8 + rd(at + 4, 4) + (rd(at + 4, 4) & 1)) {   // 16-bit mono, chunks in any order
            if (!memcmp(&b[at], "fmt ", 4) && rd(at + 8, 2) == 1 && rd(at + 10, 2) == 1 && rd(at + 22, 2) == 16) rate = rd(at + 12, 4);
            if (!memcmp(&b[at], "data", 4)) for (size_t i = 0; i + 1 < rd(at + 4, 4); i += 2) x->push_back((int16_t)rd(at + 8 + i, 2));
        }
        if (!rate || x->size() < 2 || lib.count >= kMaxSamples) return false;
        names.push_back(std::make_unique<std::string>(name));
        SampleItem& it = lib.items[lib.count++];
        it = SampleItem{};
        it.path = names.back()->c_str();
        it.length = (uint32_t)x->size();
        it.rate = rate;
        it.data = x->data();
        audio.push_back(std::move(x));
        lib.sortedEnd = lib.count;
        return true;
    }
};

struct File : ByteSink, ByteSource {
    std::vector<uint8_t> b;
    size_t at = 0;
    bool write(const void* d, size_t n) override { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
    bool read(void* d, size_t n) override { if (at + n > b.size()) return false; memcpy(d, b.data() + at, n); at += n; return true; }
};

bool setSampler(Sound& s, const std::string& page, const std::string& knob, const std::string& value) {
    for (int id : kPages) {
        const PageDef& pg = pageDef(id);
        if (page != pg.title) continue;
        for (int i = 0; i < kParamsPerPage; ++i) {
            const app::ParamDef& d = pg.p[i];
            if (!d.name || knob != d.name) continue;
            int v = -1;
            if (d.list) { for (int k = 0; k <= d.max; ++k) if (value == d.list[k]) v = k; if (v < 0) return false; }
            else { char* end; v = (int)strtol(value.c_str(), &end, 10); if (*end || v < d.min || v > d.max) return false; }
            audio::sounds::pagesOf(s)[lanePageIndex(id)][i] = (int16_t)v;
            return true;
        }
    }
    return false;
}

// As the panel cuts a sliced lane's sample when it lands (Ui::cutSlices).
void cut(Project& pj, const SampleLib& lib) {
    static SliceMap m;
    for (int l = 0; l < cap::kLanes; ++l) {
        const Sound& s = pj.sounds[l];
        if (s.engine != core::unit::Sampler || s.params[0] < 0 || s.params[0] >= lib.count) continue;
        const int16_t* slc = audio::sounds::pagesOf(s)[lanePageIndex(PG_SLC)];
        const SampleItem& it = lib.items[s.params[0]];
        if (slc[SLC_MODE] == SLICE_OFF || !it.data) continue;
        m = SliceMap{};
        m.sample = s.params[0];
        SliceMap* to = sliceMapFor(pj, s.params[0]);
        detectSlices(it.data, it.length, it.rate, slc[SLC_SENS], kSliceGrid[slc[SLC_GRID]], m);
        if (to) *to = m;
    }
}

template <typename Each>
bool render(Project& pj, const SampleLib& lib, int frames, std::vector<float>& L, std::vector<float>& R, Each each) {
    auto tp = std::make_unique<Transport>();
    auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, pj, *tp, lib);
    tp->playing = 1;
    tp->playGen = 1;
    float l[kBlock], r[kBlock];
    for (int n = 0; n < frames; n += kBlock) {
        each(n);
        inst->beginBlock();
        inst->render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return false;
            L.push_back(l[i]);
            R.push_back(r[i]);
        }
    }
    return true;
}

// preset_lab's loudness: the RMS over the 10 ms windows within 20 dB of the loudest.
double loudness(const std::vector<float>& x) {
    const size_t w = kRate / 100;
    std::vector<double> e;
    double top = 0, sum = 0;
    int n = 0;
    for (size_t i = 0; i + w <= x.size(); i += w) {
        double s = 0;
        for (size_t k = 0; k < w; ++k) s += (double)x[i + k] * x[i + k];
        e.push_back(s / (double)w);
        top = fmax(top, e.back());
    }
    for (double v : e) if (v >= top * 0.01) { sum += v; ++n; }
    return n ? 10 * log10(fmax(sum / n, 1e-24)) : -240;
}

bool levels(const Kit& k, const SampleLib& lib) {
    static Project pj;
    for (int lane = 0; lane < cap::kLanes; ++lane) {
        if (k.sounds[lane].engine == core::kNoUnit) continue;
        makeNewProject(pj);
        applyKit(pj, k);
        defaultFx(pj.fx);
        cut(pj, lib);
        makeGround(pj.grounds[0]);
        pj.grounds[0].bars = cap::kGroundBars;
        LaneHead& h = pj.grounds[0].lanes[lane];
        h.source = SRC_STEPS;
        h.len = cap::kMaxSteps;
        h.root = 60;
        h.pitch = 0;   // Follow::Free: note 60, as preset_lab plays it
        StepCore& st = stepAt(pj.grounds[0], lane, 0);
        st.flags |= kStepOn;
        st.vel = 113;   // dsp::velGain is 1: the sound at its own level
        st.gate = 127;
        for (int i = 0; i < cap::kLanes; ++i) {
            pj.sounds[i].mute = i != lane;
            pj.sounds[i].colour[engines::colour::DELAY] = pj.sounds[i].colour[engines::colour::REVERB] = 0;
        }
        std::vector<float> L, R;
        if (!render(pj, lib, kRate * 3 / 2, L, R, [](int) {})) return false;
        double peak = 0;
        for (size_t i = 0; i < L.size(); ++i) peak = fmax(peak, fabs(L[i] = 0.5f * (L[i] + R[i])));
        printf("level %d %.2f %.2f\n", lane, loudness(L), 20 * log10(peak + 1e-12));
    }
    return true;
}

bool play(const Kit& k, const SampleLib& lib, int card, double seconds, int breakLane, const std::string& out) {
    static Project pj;
    makeNewProject(pj);
    if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
    applyKit(pj, k);
    for (Sound& s : pj.sounds) s.mute = 0;
    cut(pj, lib);
    LaneHead& h = pj.grounds[0].lanes[breakLane];
    h.source = SRC_STEPS;
    h.len = 32;   // count-ok: two bars, a break's length
    h.root = 60;
    StepCore& st = stepAt(pj.grounds[0], breakLane, 0);
    st.flags |= kStepOn;
    st.vel = 112;
    st.gate = 127;
    std::vector<float> L, R;
    const int frames = (int)(seconds * kRate);
    const double bar = 240.0 / pj.grounds[0].bpm * kRate;
    const int join = (int)(floor(frames / bar / 4 + 0.01) * 2 * bar);   // on the two-bar line nearest the middle
    if (!render(pj, lib, frames, L, R, [&](int n) { pj.sounds[breakLane].mute = n < join - kBlock; })) return false;
    printf("play %s: the break joins at %.1f s\n", out.c_str(), join / (double)kRate);
    std::vector<int16_t> x;
    for (size_t i = 0; i < L.size(); ++i) for (float v : {L[i], R[i]}) x.push_back((int16_t)lrintf(fmaxf(-1.f, fminf(1.f, v)) * 32767.f));
    const uint32_t bytes = (uint32_t)x.size() * 2, head[11] = {0x46464952u, 36 + bytes, 0x45564157u, 0x20746D66u, 16, 1u | 2u << 16, kRate, kRate * 4, 4u | 16u << 16, 0x61746164u, bytes};
    std::ofstream f(out, std::ios::binary);
    f.write((const char*)head, sizeof head);
    f.write((const char*)x.data(), bytes);
    return (bool)f;
}

}  // namespace

int main() {
    shippedPresets();
    auto lib = std::make_unique<Lib>();
    setSampleLib(&lib->lib);
    static Kit kit;
    Sound* s = nullptr;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        const auto rest = [&] { std::string t; std::getline(in >> std::ws, t); return t; };
        const auto tabs = [&] { std::vector<std::string> f; std::istringstream r(rest()); for (std::string t; std::getline(r, t, '\t');) f.push_back(t); f.resize(3); return f; };
        bool ok = true;
        int a = -1, b = 0;
        if (op == "kit") {
            lib = std::make_unique<Lib>();
            setSampleLib(&lib->lib);
            memset(&kit, 0, sizeof kit);
            strncpy(kit.name, rest().c_str(), sizeof kit.name - 1);
            for (Sound& x : kit.sounds) makeSound(x, core::kNoUnit, engines::paramsOf);
            defaultFx(kit.fx);
        } else if (op == "file") {
            const auto f = tabs();
            ok = lib->add(f[0], f[1]);
        } else if (op == "tags") {
            std::ifstream f(rest());
            const std::string t((std::istreambuf_iterator<char>(f)), {});
            ok = !t.empty();
            lib->lib.applyTags(0, lib->lib.count, t.data(), t.size());
        } else if (op == "fx") {
            int v = 0;
            ok = (bool)(in >> a >> b >> v);
            if (ok) fxValues(kit.fx, a, 0)[b] = (int16_t)v;
        } else if (op == "sound") {
            int unit = 0, role = 0, voices = 1, trim = 0;
            ok = (bool)(in >> a >> unit >> role >> voices >> trim) && a >= 0 && a < cap::kLanes;
            if (ok) {
                s = &kit.sounds[a];
                makeSound(*s, (core::UnitId)unit, engines::paramsOf);
                if (unit == core::unit::Sampler) {
                    int16_t synth[kSynthPages][kParamsPerPage];
                    defaultSynthPages(synth);
                    defaultLanePages(audio::sounds::pagesOf(*s));
                    memcpy(audio::sounds::pagesOf(*s)[PG_GLOB], synth[PG_GLOB], sizeof synth[PG_GLOB]);
                }
                s->preset = -1;
                s->role = (uint8_t)role;
                s->voices = (uint8_t)voices;
                s->trim = (int16_t)trim;
            }
        } else if (op == "p" || op == "c") {
            ok = s && (in >> a >> b) && a >= 0 && a < (op == "p" ? cap::kSoundParams : cap::kColourParams);
            if (ok) (op == "p" ? s->params : s->colour)[a] = (int16_t)b;
        } else if (op == "s") {
            const auto f = tabs();
            ok = s && setSampler(*s, f[0], f[1], f[2]);
        } else if (op == "sample") {
            const int at = lib->lib.find(rest().c_str());
            ok = s && at >= 0;
            if (ok) s->params[0] = (int16_t)at;
        } else if (op == "write") {
            const std::string path = rest();
            File f;
            static Project scratch;
            static Kit back;
            int missing = 0;
            ok = writeKit(kit, f, &lib->lib) && readKit(f, scratch, back, &lib->lib, &missing) && missing == 0;   // (what the device will read)
            for (int l = 0; ok && l < cap::kLanes; ++l)
                ok = back.sounds[l].engine == kit.sounds[l].engine && !memcmp(back.sounds[l].params, kit.sounds[l].params, sizeof kit.sounds[l].params) &&
                     !memcmp(back.sounds[l].colour, kit.sounds[l].colour, sizeof kit.sounds[l].colour) && back.sounds[l].trim == kit.sounds[l].trim;
            ok = ok && !memcmp(&back.fx, &kit.fx, sizeof kit.fx);
            std::ofstream o(path, std::ios::binary);
            if (ok) o.write((const char*)f.b.data(), (std::streamsize)f.b.size());
            ok = ok && (bool)o;
        } else if (op == "level") {
            ok = levels(kit, lib->lib);
        } else if (op == "play") {
            double seconds = 0;
            ok = (bool)(in >> a >> seconds >> b) && b >= 0 && b < cap::kLanes && play(kit, lib->lib, a, seconds, b, rest());
        } else {
            ok = op.empty();
        }
        if (!ok) { fprintf(stderr, "card_kit: cannot do: %s\n", line.c_str()); return 1; }
    }
    return 0;
}
