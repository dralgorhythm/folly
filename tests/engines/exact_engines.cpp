// The exact tier for engines and COLOUR (audit A1-F2, #226): every registered engine and the COLOUR stage, built with -ffp-contract=off
// (tests/CMakeLists.txt, engine_exact; not a test_*.cpp, so the folder glob leaves it to that target), rendered and hashed bit for bit against tests/engines/golden/exact.txt.
//
// The WAV goldens in test_drum.cpp are toleranced at 1e-3 (C3 rule 7), so a refactor can move the output inside that window unseen. This
// tier can't be fooled that way: an engine or COLOUR change that means to be output-neutral leaves every line identical; one that means
// to change the sound rewrites the file with a line in docs/CHANGE_MANIFEST.md. Like tests/audio's exact tier it holds for one g++ and
// one libm (compile() calls powf): CI's pinned host runner. A mismatch prints the runner's hash, so the file can be taken from the log.
//
//   DBOY_UPDATE_GOLDEN=1 tests/build/engine_exact_test     rewrite golden/exact.txt
//
// Cases, generic so a new engine or parameter is covered with no edit here: each engine at its defaults and with each parameter at its
// lo and at its hi (the rest at defaults), one hit at velocity 127 then a re-strike at 100; COLOUR over the same engine-free noise with
// the same sweep, plus a busy setting.
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "EngineHost.h"
#include "engines/Registry.h"

namespace {

constexpr int kLen = 11025;        // 0.25 s at the host rate
constexpr int kRestrikeAt = 6000;  // inside the tail: the re-strike path (declick) is hashed too

uint64_t fnv(const float* x, size_t n, uint64_t h = 1469598103934665603ull) {
    for (size_t i = 0; i < n; ++i) {
        uint32_t b; std::memcpy(&b, &x[i], 4);
        for (int k = 0; k < 4; ++k) { h ^= (b >> (8 * k)) & 0xFF; h *= 1099511628211ull; }
    }
    return h;
}

std::string here() {
    std::string f = __FILE__;
    return f.substr(0, f.find_last_of('/'));
}

// name -> values: defaults, then each parameter at lo and at hi
std::vector<std::pair<std::string, std::vector<int16_t>>> sweep(const engines::ParamDef* p, int n) {
    std::vector<int16_t> def((size_t)n);
    for (int i = 0; i < n; ++i) def[(size_t)i] = p[i].def;
    std::vector<std::pair<std::string, std::vector<int16_t>>> out{{"default", def}};
    for (int i = 0; i < n; ++i) {
        for (int end = 0; end < 2; ++end) {
            std::vector<int16_t> v = def;
            v[(size_t)i] = end ? p[i].hi : p[i].lo;
            if (v[(size_t)i] == p[i].def) continue;
            out.push_back({std::string(p[i].name) + (end ? ".hi" : ".lo"), v});
        }
    }
    return out;
}

void engineCases(std::map<std::string, uint64_t>& got) {
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc& d = *engines::at(e);
        if (d.flags & engines::kNeedsSamples) continue;   // a sample engine's case needs a sample library: add it with the first one
        for (const auto& c : sweep(d.params, d.nParams)) {
            enginehost::Lane L(d, c.second.data());
            const std::vector<float> y = enginehost::play(L, {{0, 127, 60}, {kRestrikeAt, 100, 60}}, kLen, {16, 7, 1, 16, 13});
            got["engine." + std::string(d.name) + " " + c.first] = fnv(y.data(), y.size());
        }
    }
}

void colourCases(std::map<std::string, uint64_t>& got) {
    namespace col = engines::colour;
    std::vector<float> in((size_t)kLen);
    uint32_t s = 22222;
    for (float& v : in) { s = s * 1664525u + 1013904223u; v = (int32_t)s * (0.5f / 2147483648.0f); }
    auto run = [&](const std::string& name, const int16_t* v) {
        col::Patch p; col::State st;
        col::compile(v, enginehost::kSr, p);
        col::reset(st);
        col::hit(st, p, 1.0f, col::drift(p, 0x9e3779b9u, 0x7feb352du, 0x846ca68bu));   // fixed dice: DRIFT 0 makes none of them count
        std::vector<float> l((size_t)kLen), r((size_t)kLen);
        for (int i = 0; i < kLen; i += enginehost::kSeg) {
            if (i == kRestrikeAt / enginehost::kSeg * enginehost::kSeg) col::hit(st, p, 0.6f, col::drift(p, 0x2545f491u, 0x01234567u, 0xfedcba98u));
            const int m = kLen - i < enginehost::kSeg ? kLen - i : enginehost::kSeg;
            float seg[enginehost::kSeg];
            std::memcpy(seg, in.data() + i, sizeof(float) * (size_t)m);
            col::level(st, seg, nullptr, m);
            col::process(st, p, enginehost::kSr, seg, nullptr, l.data() + i, r.data() + i, m);
        }
        got["colour " + name] = fnv(r.data(), r.size(), fnv(l.data(), l.size()));
    };
    for (const auto& c : sweep(col::kParamDefs, col::kParams)) run(c.first, c.second.data());
    int16_t busy[col::kParams];
    for (int i = 0; i < col::kParams; ++i) busy[i] = col::kParamDefs[i].def;
    busy[col::FILTER] = -300; busy[col::RESO] = 500; busy[col::ENV] = 600; busy[col::DRIVE] = 400; busy[col::BITS] = col::kParamDefs[col::BITS].lo;
    run("busy", busy);
    busy[col::DRIFT] = col::kParamDefs[col::DRIFT].hi;
    run("busy DRIFT.hi", busy);   // DRIFT's tone on a running filter, with its level
}

}  // namespace

int main() {
    std::map<std::string, uint64_t> got;
    engineCases(got);
    colourCases(got);
    const std::string path = here() + "/golden/exact.txt";
    if (std::getenv("DBOY_UPDATE_GOLDEN")) {
        FILE* f = std::fopen(path.c_str(), "w");
        if (!f) { std::printf("FAIL cannot write %s\n", path.c_str()); return 1; }
        std::fprintf(f, "# tests/engines/exact_engines.cpp: case, FNV-1a 64 of the float output bits (-ffp-contract=off, CI's host runner)\n");
        for (const auto& kv : got) std::fprintf(f, "%s %016" PRIx64 "\n", kv.first.c_str(), kv.second);
        std::fclose(f);
        std::printf("wrote %zu cases to %s\n", got.size(), path.c_str());
        return 0;
    }
    std::map<std::string, uint64_t> want;
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            if (line[0] == '#') continue;
            char* sp = std::strrchr(line, ' ');
            if (!sp) continue;
            *sp = 0;
            want[line] = std::strtoull(sp + 1, nullptr, 16);
        }
        std::fclose(f);
    }
    int bad = 0;
    for (const auto& kv : got) {
        auto w = want.find(kv.first);
        if (w == want.end()) { std::printf("FAIL %s: no line in golden/exact.txt (this runner: %016" PRIx64 ")\n", kv.first.c_str(), kv.second); ++bad; }
        else if (w->second != kv.second) { std::printf("FAIL %s: %016" PRIx64 ", golden %016" PRIx64 "\n", kv.first.c_str(), kv.second, w->second); ++bad; }
    }
    for (const auto& kv : want)
        if (!got.count(kv.first)) { std::printf("FAIL %s: in golden/exact.txt but no longer rendered\n", kv.first.c_str()); ++bad; }
    std::printf("%s: %zu cases, %d moved (an intended change: DBOY_UPDATE_GOLDEN=1 and a line in docs/CHANGE_MANIFEST.md)\n",
                bad ? "FAIL" : "ok", got.size(), bad);
    return bad ? 1 : 0;
}
