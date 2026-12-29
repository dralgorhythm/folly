#pragma once
// LIVE's room on the host's shelf, and somebody who makes sounds with their mouth
#include <math.h>

#include <vector>

#include "../app/ScreenStates.h"
#include "engines/Live.h"

namespace {
// A mouth's kick, clap and hat, and a tone while `bows`
struct Mouth {
    int rate;
    double t = 1e9, phase = 0;
    char what = '.';
    bool bows = false;
    double hz = 220;   // it bows
    uint32_t seed = 1;
    float white() {
        seed = seed * 1664525u + 1013904223u;
        return (float)(int32_t)seed / 2147483648.0f;
    }
    float next() {
        const float x = (float)t, loud = what < 'a' ? 0.8f : 0.4f;
        t += 1.0 / rate;
        float y = bows ? 0.35f * sinf((float)(phase += 6.2831853 * hz / rate)) : 0.0f;
        const char c = (char)(what | 32);
        if (x < 0.4f && c == 'b') y += loud * expf(-16 * x) * sinf(6.2832f * (58 * x + 4 * (1 - expf(-35 * x))));
        if (x < 0.4f && c == 'k') y += loud * expf(-26 * x) * sinf(6.2832f * 900 * x) * (0.6f + 0.4f * white());
        if (x < 0.4f && c == 't') y += loud * expf(-40 * x) * white();
        return y;
    }
};

// The host's shelf is full of what a release has: LIVE's room takes the place of another's
const gfx::BackdropShelf& shelf() {
    static gfx::BackdropShelf s = testBackdrops();
    static std::vector<uint8_t> bytes[2];
    const std::string here = __FILE__, art = here.substr(0, here.rfind('/')) + "/../../content/art/live";
    for (int i = 0; i < 2; ++i) {
        std::ifstream file(art + (i ? "_cast.nbd" : ".nbd"), std::ios::binary);
        bytes[i].assign(std::istreambuf_iterator<char>(file), {});
        const core::UnitId was = core::unit::Wireless + (i ? gfx::kCast : 0);
        for (int k = 0; k < s.count; ++k)
            if (s.world[k] == was && gfx::Backdrop::parse(bytes[i].data(), bytes[i].size(), s.bd[k]))
                s.world[k] = engines::live::kDesc.id + (i ? gfx::kCast : 0);
    }
    return s;
}
}   // namespace
