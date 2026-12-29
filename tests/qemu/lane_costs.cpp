// What each lane effect says it costs beside what it costs; tools/qemu_kernels.py holds the two together. Under
// boardmem.c: an instruction count can't see a delay line wait for SDRAM. The effect has the caches to itself, as an
// engine in costs.cpp.
//   cost <effect>|<preset or model>|<case>|<said, thousandths of a unit>|<counted, cycles a block>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "BoardClock.h"
#include "core/Capacity.h"
#include "fx/FxAmp.h"
#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneFx.h"

namespace {
using namespace fx::lane;
constexpr int kBlock = I2S_BLOCK_SIZE, kWarm = 24, kRuns = 32;   // blocks
constexpr float kRate = 44100.0f;

uint32_t line[cap::kFxLineBytes / sizeof(uint32_t)] __attribute__((section(".sdram")));
__attribute__((section(".dtcm_bss"))) LaneFxPool pool;   // as on the board (LaneRack)
__attribute__((section(".dtcm_bss"))) LaneChain chain;
fx::FxAmp amp;
int8_t holder;
float l[kBlock], r[kBlock];
uint32_t noise = 22222;
float next() {
    noise = noise * 1664525u + 1013904223u;
    return (float)(int32_t)noise * (0.25f / 2147483648.0f);
}
// VOICE TUNE does its work on a voice: a saw, a little flat of an A, with some breath
bool sings;
float saw;
void feed() {
    for (int i = 0; i < kBlock; ++i) {
        l[i] = next();
        r[i] = next();
        if (!sings) continue;
        saw += 216.0f / kRate;
        if (saw >= 0.5f) saw -= 1.0f;
        l[i] = r[i] = 0.5f * saw + 0.02f * l[i];
    }
}

// One that plays with the bar: the dearest kRuns blocks in a row of the last bar of four, where it does the most
constexpr float kFast = 240.0f, kBeat = kFast * (float)kBlock / (60.0f * kRate);   // BPM; beats a block
unsigned dearest() {
    uint32_t took[kRuns] = {}, sum = 0, most = 0;
    int b = 0;
    for (float beat = kPlaceBeats - 4.0f; beat < kPlaceBeats; beat += kBeat, ++b) {
        feed();
        pool.place = {beat, true};
        boardMark();
        const uint32_t from = boardClock();
        chain.process(l, r, kBlock, true, true);
        const uint32_t now = boardClock() - from;
        sum += now - took[b % kRuns];
        took[b % kRuns] = now;
        if (b >= kWarm + kRuns && sum > most) most = sum;
    }
    pool.place = {};
    return most / kRuns;
}

unsigned counted(const EffectDesc& d, const int16_t* v, bool lite) {
    holder = LaneFxPool::kFreeAmp;
    sings = d.id == core::unit::LaneVoiceTune;
    pool.init(kRate, line, 1);
    pool.setAmps(&amp, &holder, 1);
    chain.init(&pool);
    chain.shed(0, lite ? 1 : 0);
    Settings s = {};
    s.rec[0].effect = d.id;
    memcpy(s.rec[0].v, v, sizeof s.rec[0].v);
    chain.set(s, {kFast});
    if (d.place) return dearest();
    uint32_t cycles = 0;
    for (int b = 0; b < kWarm + kRuns; ++b) {
        feed();
        boardMark();
        const uint32_t from = boardClock();
        chain.process(l, r, kBlock, true, true);
        if (b >= kWarm) cycles += boardClock() - from;
    }
    return cycles / kRuns;
}

void row(const EffectDesc& d, const char* of, const char* what, int n, const int16_t* v) {
    for (int lite = 0; lite <= (d.lite ? 1 : 0); ++lite)
        printf("cost %s|%s|%s %d%s|%d|%u\n", d.name, of, what, n, lite ? ", lite" : "",
               (int)((lite ? d.liteCost : d.cost)(v) * 1000.0f + 0.5f), counted(d, v, lite != 0));
}
}   // namespace

extern "C" void onStack() {
    amp.prepare(kRate);
    for (int e = 0; e < count(); ++e) {
        const EffectDesc& d = *at(e);
        int16_t v[cap::kFxValues];
        for (int m = 0; m < d.nModels; ++m) {
            defaults(d, v);
            v[WET] = 1000;
            v[MODEL] = (int16_t)m;
            const char* const model = d.params[MODEL].list ? d.params[MODEL].list[m] : "-";
            row(d, model, "WET", v[WET], v);
            v[WET] = 500;
            row(d, model, "WET", v[WET], v);
            v[WET] = 1000;
            for (int i = kOwn; i < d.nParams; ++i) {
                const int16_t was = v[i];
                for (const int16_t x : {d.params[i].lo, d.params[i].hi})
                    if (x != was) {
                        v[i] = x;
                        row(d, model, d.params[i].name, x, v);
                    }
                v[i] = was;
            }
        }
        for (int p = 0; p < d.nPresets; ++p) row(d, d.presets[p].name, "preset", p, d.presets[p].v);
    }
    exit(0);
}

int main() { toBoardStack(); }
