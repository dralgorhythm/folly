// A World's hits held exactly: golden/<world>_hits.golden has a line a preset, MISCHIEF off and at 48, and seed.
// DBOY_UPDATE_GOLDEN=1 writes it. The host and WASM read the same file.
#pragma once
#include <ctype.h>
#include <stdlib.h>

#include <fstream>
#include <iterator>
#include <string>

#include "../core/Check.h"
#include "GrooveProxy.h"
#include "worlds/World.h"

namespace groove {

inline uint64_t hashOf(const Hits& hs) {   // FNV-1a
    uint64_t x = 1469598103934665603ull;
    const auto mix = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            x ^= (v >> (8 * i)) & 255;
            x *= 1099511628211ull;
        }
    };
    for (const Hit& h : hs) {
        mix(h.tick);
        mix((uint32_t)h.channel << 24 | (uint32_t)h.vel << 16 | (uint32_t)h.value << 8 | h.rank);
    }
    return x;
}

// hits(preset, seed, mischief)
template <class Run, size_t N>
void testGolden(const worlds::WorldDesc& d, const uint32_t (&seeds)[N], Run hits) {
    std::string now, path = __FILE__;
    path = path.substr(0, path.find_last_of('/') + 1) + "golden/";
    for (const char* c = d.name; *c; ++c) path += (char)tolower(*c);
    path += "_hits.golden";
    for (int p = 0; p < d.presets; ++p)
        for (const int mischief : {0, 48})
            for (const uint32_t seed : seeds) {
                const Hits h = hits(p, seed, (uint8_t)mischief);
                char line[128];
                snprintf(line, sizeof line, "%s|%d|%u|%zu|%016llx\n", d.preset[p].name, mischief, seed, h.size(),
                         (unsigned long long)hashOf(h));
                now += line;
            }
    if (getenv("DBOY_UPDATE_GOLDEN")) {
        CHECK(std::ofstream(path, std::ios::binary) << now, "cannot write %s", path.c_str());
        return;
    }
    std::ifstream f(path, std::ios::binary);
    const std::string want{std::istreambuf_iterator<char>(f), {}};
    CHECK(now == want, "hit goldens differ from %s; got:\n%s", path.c_str(), now.c_str());
}

}   // namespace groove
