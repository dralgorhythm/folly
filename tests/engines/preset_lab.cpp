// The factory presets' bench (issue C08 #336, design 16.8 E1-E6): what tools/engine_presets.py needs from the C++, so the tool never parses it.
//   preset_lab dump            every engine with presets as JSON: its params (name, lo, hi, def, list), its faces, its own presets' values; and COLOUR's
//   preset_lab render [DIR]    one sound per stdin line, measured, one line out each; with DIR, also DIR/<tag>.wav (16-bit, the dry lane)
// A render line: <tag> <unit id> <n> <n values> <m> <m COLOUR values> <note> <velocity> <ms>. The sound is one hit through the engine and the
// lane's COLOUR stage (no DRIFT draw, no sends: the dry lane), as the host plays it (enginehost::Lane, segments of 16). Out:
// Before them, a line `banks <BANKS.NPK>` gives PRISM its card banks, and a line `sample <n> <path>` puts a 16-bit mono WAV in the lane's library as sample n, from 12 on, in order (0..11 are the built-in ones): what a GRAIN preset
// on a card sample plays.
//   <tag> <peak dBFS> <loudness dB> <centroid Hz> <decay ms> <clean 0|1>
// loudness: the RMS over the window where the sound is within 20 dB of its peak envelope (a short hit and a long one compare by what you hear);
// centroid: power-weighted over the first 200 ms; decay: to -60 dB from the peak; clean: no NaN or Inf and the peak at most 0 dBFS.
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "audio/WaveBanks.h"
#include "engines/Colour.h"
#include "engines/ColourParams.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

using namespace engines;

namespace {

struct Table { const EngineDesc* d; const char* name; int n; const char* (*name_at)(int); const int16_t* (*v_at)(int); };
#define TABLE(ns) {&ns::kDesc, #ns, ns::kPresetCount, [](int i) { return ns::kPresets[i].name; }, [](int i) { return (const int16_t*)ns::kPresets[i].v; }}
const Table kTables[] = {TABLE(drum), TABLE(metal), TABLE(fm), TABLE(modal), TABLE(string), TABLE(prism), TABLE(grain)};
#undef TABLE

void jsonStr(const char* s) {
    std::putchar('"');
    for (; s && *s; ++s) { if (*s == '"' || *s == '\\') std::putchar('\\'); std::putchar(*s); }
    std::putchar('"');
}
void dumpParams(const ParamDef* p, int n) {
    std::printf("[");
    for (int i = 0; i < n; ++i) {
        std::printf("%s{\"name\":", i ? "," : "");
        jsonStr(p[i].name);
        std::printf(",\"lo\":%d,\"hi\":%d,\"def\":%d", p[i].lo, p[i].hi, p[i].def);
        if (p[i].list) {
            std::printf(",\"list\":[");
            for (int k = 0; k <= p[i].hi - p[i].lo; ++k) { if (k) std::putchar(','); jsonStr(p[i].list[k]); }
            std::printf("]");
        }
        if (p[i].show == core::Display::Sample) std::printf(",\"sample\":true");
        std::printf("}");
    }
    std::printf("]");
}
int dump() {
    static const char* const kGroups[] = {"EXCITE", "BODY", "COLOUR"};
    std::printf("{\"engines\":[");
    for (size_t t = 0; t < sizeof kTables / sizeof kTables[0]; ++t) {
        const Table& T = kTables[t];
        std::printf("%s{\"id\":%d,\"name\":", t ? "," : "", (int)T.d->id);
        jsonStr(T.d->name);
        std::printf(",\"ns\":\"%s\",\"params\":", T.name);
        dumpParams(T.d->params, T.d->nParams);
        std::printf(",\"faces\":[");
        for (int p = 0; p < T.d->nPages; ++p) {
            const PageDef& pg = T.d->pages[p];
            std::printf("%s{\"name\":", p ? "," : "");
            jsonStr(pg.name);
            std::printf(",\"group\":\"%s\",\"knobs\":[", kGroups[(int)pg.group]);
            bool first = true;
            for (int k = 0; k < cap::kPageKnobs; ++k)
                if (pg.knob[k] < T.d->nParams) { std::printf("%s%d", first ? "" : ",", pg.knob[k]); first = false; }
            std::printf("]}");
        }
        std::printf("],\"presets\":[");
        for (int i = 0; i < T.n; ++i) {
            std::printf("%s{\"name\":", i ? "," : "");
            jsonStr(T.name_at(i));
            std::printf(",\"v\":[");
            for (int k = 0; k < T.d->nParams; ++k) std::printf("%s%d", k ? "," : "", T.v_at(i)[k]);
            std::printf("]}");
        }
        std::printf("]}");
    }
    std::printf("],\"colour\":");
    dumpParams(colour::kParamDefs, colour::kParams);
    std::printf("}\n");
    return 0;
}

// The RMS over the samples whose 10 ms envelope is within 20 dB of its peak.
double loudness(const std::vector<float>& x) {
    const int w = ms(10);
    std::vector<double> env;
    double top = 0.0;
    for (size_t i = 0; i + (size_t)w <= x.size(); i += (size_t)w) {
        double s = 0.0;
        for (int k = 0; k < w; ++k) s += (double)x[i + (size_t)k] * x[i + (size_t)k];
        env.push_back(s / w);
        top = std::max(top, s / w);
    }
    double sum = 0.0; int n = 0;
    for (double e : env) if (e >= top * 0.01) { sum += e; ++n; }
    return n ? 10.0 * std::log10(std::max(sum / n, 1e-24)) : -240.0;
}

// The built-in samples, then the ones `sample` lines bring.
app::SampleLib& library() {
    static app::SampleLib lib = *enginehost::samples();
    return lib;
}
bool addSample(std::istringstream& in) {
    int n = -1;
    std::string path;
    if (!(in >> n) || !std::getline(in >> std::ws, path) || n != library().count || n >= app::kMaxSamples) return false;
    static std::vector<std::vector<int16_t>> audio;
    uint32_t rate = 0;
    std::vector<int16_t> x;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {   // (the packs' own files: a 16-bit mono WAV, chunks in any order)
        const auto rd = [&](int bytes) { uint32_t v = 0; for (int i = 0; i < bytes; ++i) v |= (uint32_t)(std::fgetc(f) & 0xFF) << (8 * i); return v; };
        std::fseek(f, 12, SEEK_SET);
        for (int guard = 0; guard < 32 && x.empty(); ++guard) {
            const uint32_t id = rd(4), size = rd(4);
            const long at = std::ftell(f);
            if (std::feof(f)) break;
            if (id == 0x20746D66u) {   // "fmt "
                const uint32_t format = rd(2), channels = rd(2);
                rate = rd(4);
                rd(6);
                if (format != 1 || channels != 1 || rd(2) != 16) rate = 0;
            } else if (id == 0x61746164u) {   // "data"
                x.resize(size / 2);
                for (int16_t& s : x) s = (int16_t)rd(2);
            }
            std::fseek(f, at + (long)size + (long)(size & 1), SEEK_SET);
        }
        std::fclose(f);
    }
    if (!rate || x.size() < 2) return false;
    audio.push_back(std::move(x));
    app::SampleItem& it = library().items[library().count++];
    it = app::SampleItem{};
    it.length = (uint32_t)audio.back().size();
    it.rate = rate;
    it.data = audio.back().data();
    return true;
}

// PRISM's card banks (a `banks` line names the pack): a preset that plays one is measured on it, not on the built-in bank it falls back to.
struct Pack : storage::NpkSource {
    std::vector<uint8_t> b;
    uint32_t size() override { return (uint32_t)b.size(); }
    bool readAt(uint32_t at, void* d, uint32_t n) override {
        if (at > b.size() || n > b.size() - at) return false;
        std::memcpy(d, b.data() + at, n);
        return true;
    }
};
audio::WaveBanks* banks = nullptr;
bool openBanks(const std::string& path) {
    static Pack pack;
    std::ifstream f(path, std::ios::binary);
    pack.b.assign(std::istreambuf_iterator<char>(f), {});
    if (!banks) banks = new audio::WaveBanks;
    return banks->attach(&pack) > 0;
}

int render(const char* dir) {
    std::string line;
    int bad = 0;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string tag;
        int unit = 0, n = 0, m = 0, note = 60, vel = 127, len = 1000;
        if (line.rfind("sample ", 0) == 0) {
            in >> tag;
            if (!addSample(in)) { std::fprintf(stderr, "preset_lab: cannot take %s\n", line.c_str()); return 1; }
            continue;
        }
        if (line.rfind("banks ", 0) == 0) {
            if (!openBanks(line.substr(6))) { std::fprintf(stderr, "preset_lab: cannot take %s\n", line.c_str()); return 1; }
            continue;
        }
        if (!(in >> tag >> unit >> n) || n < 0 || n > cap::kSoundParams) { ++bad; continue; }
        std::vector<int16_t> v((size_t)cap::kSoundParams, 0), c((size_t)colour::kParams, 0);
        for (int i = 0; i < n; ++i) in >> v[(size_t)i];
        in >> m;
        for (int i = 0; i < colour::kParams; ++i) c[(size_t)i] = colour::kParamDefs[i].def;
        for (int i = 0; i < m; ++i) { int x; in >> x; if (i < colour::kParams) c[(size_t)i] = (int16_t)x; }
        in >> note >> vel >> len;
        const EngineDesc* d = find((UnitId)unit);
        if (!in || !d || n != d->nParams) { std::printf("%s ERROR\n", tag.c_str()); ++bad; continue; }
        if (banks && d->id == core::unit::Prism) {
            const int16_t ids[2] = {v[prism::BANK], v[prism::O2_BANK]};
            while (!banks->want(ids, 2)) {}
        }
        enginehost::Lane L(*d, v.data(), 0, &library(), banks);
        const int total = ms(len);
        std::vector<float> l((size_t)total, 0.0f), r((size_t)total, 0.0f), dryL((size_t)total, 0.0f), dryR((size_t)total, 0.0f);
        const bool mono = d->flags & kMono;
        L.strike((uint8_t)vel, (int8_t)note);
        void* vs[1] = {L.voice};
        for (int i = 0; i < total; i += enginehost::kSeg) {
            const int k = std::min(enginehost::kSeg, total - i);
            d->render(vs, 1, L.patch, L.mod, dryL.data() + i, mono ? nullptr : dryR.data() + i, k);
        }
        colour::Patch cp; colour::State cs;
        colour::compile(c.data(), kSr, cp);
        colour::reset(cs);
        colour::hit(cs, cp, vel / 127.0f);
        for (int i = 0; i < total; i += enginehost::kSeg) {
            const int k = std::min(enginehost::kSeg, total - i);
            colour::process(cs, cp, kSr, dryL.data() + i, mono ? nullptr : dryR.data() + i, l.data() + i, r.data() + i, k);
        }
        std::vector<float> x((size_t)total);
        for (int i = 0; i < total; ++i) x[(size_t)i] = std::fabs(l[(size_t)i]) >= std::fabs(r[(size_t)i]) ? l[(size_t)i] : r[(size_t)i];
        const double pk = peakOf(x);
        const bool clean = allClean(l) && allClean(r) && pk <= 1.0;
        std::printf("%s %.2f %.2f %.0f %.0f %d\n", tag.c_str(), dbfs(pk), loudness(x), centroid(x, std::min(total, ms(200))), decay60(x) * 1000.0, clean ? 1 : 0);
        if (dir) {
            std::vector<float> mix((size_t)total);
            for (int i = 0; i < total; ++i) mix[(size_t)i] = 0.5f * (l[(size_t)i] + r[(size_t)i]);
            writeWav(std::string(dir) + "/" + tag + ".wav", mix);
        }
    }
    return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "dump") return dump();
    if (argc >= 2 && std::string(argv[1]) == "render") return render(argc >= 3 ? argv[2] : nullptr);
    std::fprintf(stderr, "preset_lab dump | render [DIR]  (tests/engines/preset_lab.cpp)\n");
    return 2;
}
