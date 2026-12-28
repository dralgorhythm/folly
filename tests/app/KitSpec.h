// A kit described in lines of text (tools/card_kits.py), as tests/app/kit_card.cpp writes it and tests/app/card_kit.cpp
// plays it, so the tools never write the file format.
//     kit <NAME>                                     a new kit, its effects the defaults
//     file <n> <folder>/<file.wav> <path>            a pack file, sorted by name; `tags <folder> <TAGS.TXT>` once per
//                                                    folder
//     fx <view> <index> <value>                      one stored effect value
//     sound <lane> <unit> <role> <voices> <trim> [<preset id>]   lane 0 first; then its values:
//     p <index> <value> | c <index> <value>          the engine's (a sampler's: see s) and COLOUR's, as stored
//     s <PAGE> <knob> <value>                        a sampler page's knob by its names, a list's value by its word
//     m <source> <target> <start> <follow> <depth> <rate> <skew> <phase> <fade>   its next mover, as stored
//     (app/Mover.h)
//     e <EFFECT>\t<PRESET>[\t<KNOB> <value>[, ...]]    its lane's next effect (fx/lane): a preset, and the values that
//                                                      are not its
//     sample <folder>/<file.wav>                     what a sampler or GRAIN sound plays
//     write <file.KIT>
// `level` and `loud` leave out `m` (a wave swings round the knob, which is what they measure) and `e` (which is handed
// the lane's own loudness).
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "SaveTo.h"
#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Mover.h"
#include "app/FactoryKits.h"
#include "app/Params.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "audio/Sounds.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"

namespace kitspec {
using namespace app;

struct Lib {   // sorted by name after the built-in ones, as the card's are
    SampleLib lib;
    std::vector<std::unique_ptr<std::string>> names;
    std::vector<std::unique_ptr<std::vector<int16_t>>> audio;
    Lib() {   // made once: a bench describes hundreds of kits
        static std::vector<int16_t> store(kFactoryFrames);
        static const auto builtIn = [] {
            auto l = std::make_unique<SampleLib>();
            buildFactorySamples(*l, store.data(), store.size());
            return l;
        }();
        lib = *builtIn;
    }
    bool add(const std::string& name, const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
        const auto rd = [&](size_t at, int n) {
            uint32_t v = 0;
            for (int i = 0; i < n && at + (size_t)i < b.size(); ++i) v |= (uint32_t)b[at + (size_t)i] << (8 * i);
            return v;
        };
        uint32_t rate = 0;
        auto x = std::make_unique<std::vector<int16_t>>();
        for (size_t at = 12; at + 8 <= b.size(); at += 8 + rd(at + 4, 4) + (rd(at + 4, 4) & 1)) {
            if (!memcmp(&b[at], "fmt ", 4) && rd(at + 8, 2) == 1 && rd(at + 10, 2) == 1 && rd(at + 22, 2) == 16)
                rate = rd(at + 12, 4);
            if (!memcmp(&b[at], "data", 4))
                for (size_t i = 0; i + 1 < rd(at + 4, 4); i += 2) x->push_back((int16_t)rd(at + 8 + i, 2));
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
    bool write(const void* d, size_t n) override {
        b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        return true;
    }
    bool read(void* d, size_t n) override {
        if (at + n > b.size()) return false;
        memcpy(d, b.data() + at, n);
        at += n;
        return true;
    }
};

inline bool setSampler(Sound& s, const std::string& page, const std::string& knob, const std::string& value) {
    constexpr int kPages[] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};
    for (int id : kPages) {
        const PageDef& pg = pageDef(id);
        if (page != pg.title) continue;
        for (int i = 0; i < kParamsPerPage; ++i) {
            const app::ParamDef& d = pg.p[i];
            if (!d.name || knob != d.name) continue;
            int v = -1;
            if (d.list) {
                for (int k = 0; k <= d.max; ++k)
                    if (value == d.list[k]) v = k;
                if (v < 0) return false;
            } else {
                char* end;
                v = (int)strtol(value.c_str(), &end, 10);
                if (*end || v < d.min || v > d.max) return false;
            }
            audio::sounds::pagesOf(s)[lanePageIndex(id)][i] = (int16_t)v;
            return true;
        }
    }
    return false;
}

// A list's value is its place in it.
inline bool setSlot(Sound& s, const std::string& effect, const std::string& preset, const std::string& sets) {
    fx::lane::Record* const r = std::find_if(std::begin(s.slots.rec), std::end(s.slots.rec),
                                             [](const fx::lane::Record& x) { return x.effect == core::kNoUnit; });
    if (r == std::end(s.slots.rec)) return false;
    for (int i = 0; i < fx::lane::count(); ++i) {
        const fx::lane::EffectDesc& d = *fx::lane::at(i);
        if (effect != d.name) continue;
        const fx::lane::Preset* const p = std::find_if(d.presets, d.presets + d.nPresets,
                                                       [&](const fx::lane::Preset& x) { return preset == x.name; });
        if (p == d.presets + d.nPresets) return false;
        r->effect = d.id;
        memcpy(r->v, p->v, sizeof r->v);
        std::istringstream in(sets);
        for (std::string one; std::getline(in >> std::ws, one, ',');) {
            const size_t cut = one.rfind(' ');
            const core::ParamDef* const q = std::find_if(
                d.params, d.params + d.nParams, [&](const core::ParamDef& x) { return one.substr(0, cut) == x.name; });
            if (cut == std::string::npos || q == d.params + d.nParams) return false;
            const int v = atoi(one.c_str() + cut);
            if (v < q->lo || v > q->hi) return false;
            r->v[q - d.params] = (int16_t)v;
        }
        return true;
    }
    return false;
}

struct Spec {
    std::unique_ptr<Lib> lib = std::make_unique<Lib>();
    Kit kit{};

    Spec() { setSampleLib(&lib->lib); }

    // Did the line's work succeed? Nothing if it is none of the above.
    std::optional<bool> take(const std::string& op, std::istringstream& in) {
        const auto rest = [&] {
            std::string t;
            std::getline(in >> std::ws, t);
            return t;
        };
        const auto tabs = [&] {
            std::vector<std::string> f;
            std::istringstream r(rest());
            for (std::string t; std::getline(r, t, '\t');) f.push_back(t);
            f.resize(3);
            return f;
        };
        bool ok = true;
        int a = -1, b = 0;
        if (op == "kit") {
            lib = std::make_unique<Lib>();
            setSampleLib(&lib->lib);
            memset(&kit, 0, sizeof kit);
            s = nullptr;
            strncpy(kit.name, rest().c_str(), sizeof kit.name - 1);
            for (Sound& x : kit.sounds) makeSound(x, core::kNoUnit, engines::paramsOf);
            defaultFx(kit.fx);
        } else if (op == "group") {
            ok = (bool)(in >> a) && a > 0 && a < kKitGroupCount;
            kit.group = (uint8_t)a;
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
            int unit = 0, role = 0, voices = 1, trim = 0, preset = -1;
            ok = (bool)(in >> a >> unit >> role >> voices >> trim) && a >= 0 && a < cap::kLanes;
            if (!(in >> preset)) preset = -1;
            if (ok) {
                s = &kit.sounds[a];
                makeSound(*s, (core::UnitId)unit, engines::paramsOf);
                if (unit == core::unit::Sampler) {
                    int16_t synth[kSynthPages][kParamsPerPage];
                    defaultSynthPages(synth);
                    defaultLanePages(audio::sounds::pagesOf(*s));
                    memcpy(audio::sounds::pagesOf(*s)[PG_GLOB], synth[PG_GLOB], sizeof synth[PG_GLOB]);
                }
                s->preset = (int16_t)preset;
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
        } else if (op == "m") {   // the sound's, or before any sound the mix's
            int v[9];
            for (int& x : v) ok = ok && (in >> x);
            Mover* const four = s ? s->movers : kit.mixMovers;
            Mover* const to =
                std::find_if(four, four + cap::kMovers, [](const Mover& m) { return m.source == MSRC_OFF; });
            ok = ok && to != four + cap::kMovers;
            if (ok)
                *to = {(uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2],  (uint8_t)v[3], (int16_t)v[4],
                       (int16_t)v[5], (int16_t)v[6], (uint16_t)v[7], (uint16_t)v[8]};
        } else if (op == "e") {
            const auto f = tabs();
            ok = s && setSlot(*s, f[0], f[1], f[2]);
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
            for (Sound& so : kit.sounds) vibratoMoves(so);
            // what the device will read
            ok = writeKit(kit, f, &lib->lib) && readKit(f, scratch, back, &lib->lib, &missing) && missing == 0;
            for (int l = 0; ok && l < cap::kLanes; ++l)
                ok = back.sounds[l].engine == kit.sounds[l].engine &&
                    !memcmp(back.sounds[l].params, kit.sounds[l].params, sizeof kit.sounds[l].params) &&
                    !memcmp(back.sounds[l].colour, kit.sounds[l].colour, sizeof kit.sounds[l].colour) &&
                    !memcmp(back.sounds[l].movers, kit.sounds[l].movers, sizeof kit.sounds[l].movers) &&
                    !memcmp(&back.sounds[l].slots, &kit.sounds[l].slots, sizeof kit.sounds[l].slots) &&
                    back.sounds[l].trim == kit.sounds[l].trim;
            ok = ok && !memcmp(&back.fx, &kit.fx, sizeof kit.fx) &&
                !memcmp(back.mixMovers, kit.mixMovers, sizeof kit.mixMovers) && back.group == kit.group;
            std::ofstream o(path, std::ios::binary);
            if (ok) o.write((const char*)f.b.data(), (std::streamsize)f.b.size());
            ok = ok && (bool)o;
        } else {
            return {};
        }
        return ok;
    }

   private:
    Sound* s = nullptr;   // the last `sound` line's
};

}   // namespace kitspec
