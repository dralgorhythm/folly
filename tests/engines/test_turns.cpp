// Knobs turned under a sounding note, every engine: the host compiles a new patch while the voice goes on, so render() meets voice memory that
// start() set up for another one (a stage that was off, another model). Each knob alone, from the engine's defaults and from end to end, then
// whole patches at random (a preset, TEMP). The sound stays finite and in bounds, and render() comes back.
#include <cmath>
#include <cstdio>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"

using namespace engines;
using namespace enginehost;

namespace {

// One knob: how much louder than the louder of the two patches played alone. All of them at once: a level no patch comes near (a slow attack cut
// short is at full level while neither patch alone is yet, and a loud resonance rings on through the other's level for a moment).
constexpr float kFloor = 1.5f, kLouder = 3.0f, kRunaway = 16.0f;
const EngineDesc* const kDescs[] = {&drum::kDesc, &metal::kDesc, &fm::kDesc, &modal::kDesc, &string::kDesc, &prism::kDesc, &grain::kDesc};
uint32_t gSeed = 1;
int draw(int lo, int hi) { gSeed = gSeed * 1664525u + 1013904223u; return lo + (int)((gSeed >> 8) % (uint32_t)(hi - lo + 1)); }

float peakAlone(const EngineDesc& d, const std::vector<int16_t>& v) {
    Lane L(d, v.data());
    float pk = 0.0f;
    for (float x : play(L, {{0, 127, 60}}, 4410)) pk = std::fmax(pk, std::fabs(x));   // count-ok: 100 ms at full velocity
    return pk;
}

// A note held on `a`, then the patch is `b`, `a` and `b` again, each from the middle of a control block on.
bool under(const EngineDesc& d, const std::vector<int16_t>& a, const std::vector<int16_t>& b, float most) {
    Lane L(d, a.data());
    NoteEvent ev{};
    ev.step = core::kNoStep; ev.note = 60; ev.vel = 127; ev.ratchet = 1; ev.gate = 96;
    d.start(L.voice, L.patch, ev, L.ctx);
    std::vector<float> x(1600, 0.0f);
    L.render(x.data(), 328);
    int at = 328;
    for (const auto* to : {&b, &a, &b}) {
        d.compile(to->data(), L.ctx, L.patch);
        L.render(x.data() + at, 424);
        at += 424;
    }
    for (float v : x) if (!(std::fabs(v) <= most)) { std::printf("  %s: %g, over %g\n", d.name, (double)v, (double)most); return false; }
    return true;
}

}  // namespace

int main() {
    for (const EngineDesc* d : kDescs) {
        std::vector<int16_t> base(d->nParams);
        for (int p = 0; p < d->nParams; ++p) base[(size_t)p] = d->params[p].def;
        for (int p = 0; p < d->nParams; ++p)
            for (int way = 0; way < 4; ++way) {   // count-ok: from the start value or the other end, to either end
                const int16_t ends[] = {d->params[p].lo, d->params[p].hi};
                std::vector<int16_t> from = base, to = base;
                if (way >= 2) from[(size_t)p] = ends[way & 1];
                to[(size_t)p] = ends[!(way & 1)];
                const bool fine = under(*d, from, to, kFloor + kLouder * std::fmax(peakAlone(*d, from), peakAlone(*d, to)));
                CHECK(fine);
                if (!fine) std::printf("  %s: %s from %d to %d under a note\n", d->name, d->params[p].name, from[(size_t)p], to[(size_t)p]);
            }
        int bad = 0;
        for (int n = 0; n < 400; ++n) {
            std::vector<int16_t> v[2] = {base, base};
            for (auto& w : v) for (int p = 0; p < d->nParams; ++p) if (draw(0, 2)) w[(size_t)p] = (int16_t)draw(d->params[p].lo, d->params[p].hi);
            bad += !under(*d, v[0], v[1], kRunaway);
        }
        CHECK(bad == 0);
        if (bad) std::printf("  %s: %d of 400 patches at random\n", d->name, bad);   // count-ok: the loop above
    }
    std::printf("turns: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
