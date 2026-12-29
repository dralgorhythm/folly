// EngineDesc::cost beside the M7's instructions under QEMU. The governor, the voice stealer and MIX's meter read
// cost(). tools/qemu_kernels.py runs it and reads:
//   cost <engine>|<preset>|<case>|<said, thousandths of a unit>|<counted, instructions a block>
//   uncosted <engine>: registered, but no row here
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/SampleLib.h"
#include "audio/Strip.h"
#include "core/Capacity.h"
#include "engines/Colour.h"
#include "engines/Bow.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Live.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

namespace {
constexpr int kBlock = I2S_BLOCK_SIZE, kSeg = 32;
constexpr float kRate = 44100.0f;   // the board's
constexpr int kNsPerTick = 40, kNsPerInstruction = 64;   // SysTick at 25 MHz, qemu_kernels.py's -icount shift

volatile uint32_t& kSystCsr = *(volatile uint32_t*)0xE000E010;
volatile uint32_t& kSystRvr = *(volatile uint32_t*)0xE000E014;
volatile uint32_t& kSystCvr = *(volatile uint32_t*)0xE000E018;

float outL[kBlock], outR[kBlock], in[kBlock];
// the most an engine asks for
alignas(16) unsigned char patch[cap::kPatchBytes], voice[cap::kVoiceBytes], arena[engines::string::kArenaBytes];
int16_t cloud[1 << 16] __attribute__((section(".sdram")));
app::SampleLib* lib;
audio::Strip strip;   // cloud, as if it had come in
uint32_t noise = 22222;
float next() {
    noise = noise * 1664525u + 1013904223u;
    return (float)(int32_t)noise * (0.25f / 2147483648.0f);
}

void comesIn() {
    for (float& x : in) x = next();
    strip.block(in, kBlock, BarNow{}, 0);
}

struct Counter {
    uint64_t ticks = 0;
    int blocks = 0;
    unsigned perBlock() const {
        return blocks ? (unsigned)(ticks * kNsPerTick / kNsPerInstruction / (uint64_t)blocks) : 0;
    }
};

// The strike's own block left out, and `skip` more. MODAL's modes die away one by one and it is costed fresh; GRAIN's
// cloud takes a while to fill.
struct Engine {
    const engines::EngineDesc& d;
    int every, strikes, skip;
};
unsigned count(const Engine& e) {
    Counter c;
    engines::ModIn mod{};
    const engines::HitCtx ctx{kRate, nullptr, arena};
    memset(voice, 0, sizeof voice);
    bool alive = false;
    for (int b = 0; b < e.every * e.strikes; ++b) {
        const int at = b % e.every;
        if (e.d.flags & engines::kReadsStrip) {
            comesIn();
            if (at == 0) strip.addMark(strip.end() - 20000);
            mod.at = strip.end() - kBlock;
        }
        if (at == 0) {
            core::NoteEvent ev{};
            ev.note = 60;
            ev.vel = 127;
            ev.step = core::kNoStep;
            ev.ratchet = 1;
            if (e.d.opens && e.d.opens(patch) != engines::Open::No) e.d.open(voice, patch);
            else e.d.start(voice, patch, ev, ctx);
            alive = true;
        }
        if (!alive) continue;
        void* vs[1] = {voice};
        float* r = (e.d.flags & engines::kMono) ? nullptr : outR;
        const uint32_t t0 = kSystCvr;
        for (int i = 0; i < kBlock; i += kSeg)
            alive = e.d.render(vs, 1, patch, mod, outL + i, r ? r + i : nullptr, kSeg) != 0;
        const uint32_t t1 = kSystCvr;
        if (at > e.skip && alive) {
            c.ticks += (t0 - t1) & 0xFFFFFF;
            ++c.blocks;
        }
    }
    return c.perBlock();
}

void row(const Engine& e, const char* preset, const int16_t* v, const char* what, int n, int rungs) {
    engines::HitCtx ctx{kRate, lib, arena};
    ctx.strip = &strip;
    if (e.d.init) e.d.init(arena, ctx);
    e.d.compile(v, ctx, patch);
    if (rungs) e.d.shed(patch, (uint16_t)((1u << rungs) - 1));
    printf("cost %s|%s|%s%d|%d|%u\n", e.d.name, preset, what, n, (int)(e.d.cost(patch) * 1000.0f + 0.5f), count(e));
}

uint32_t swept = 0;   // engines, by registry index
void sweep(const Engine& e, bool knobs) {
    const engines::PresetRows& p = e.d.presets;
    for (int i = 0; i < engines::count(); ++i)
        if (engines::at(i)->id == e.d.id) swept |= 1u << i;
    constexpr int kRungs = 4;
    static int16_t v[128];
    for (int k = 0; k < p.count; ++k) {
        memcpy(v, p.values(k), e.d.nParams * sizeof(int16_t));
        if (e.d.id == core::unit::Grain) v[engines::grain::SAMPLE] = 0;
        for (int r = 0; r <= (e.d.shed ? kRungs : 0); ++r) row(e, p.name(k), v, "rung ", r, r);
        for (int i = 0; knobs && i < e.d.nParams; ++i) {
            // it moves the count over the note: cost() is the note at rest
            if (e.d.id == core::unit::Prism && i == engines::prism::ENV_TIMB) continue;
            const int16_t was = v[i];
            for (int16_t x : {e.d.params[i].lo, e.d.params[i].hi})
                if (x != was) {
                    v[i] = x;
                    row(e, p.name(k), v, e.d.params[i].name, x, 0);
                }
            v[i] = was;
        }
    }
}

void colourStages() {
    namespace col = engines::colour;
    static col::Patch p;
    static col::State s;
    struct {
        const char* name;
        int filter, env, drive, bits, rate;
    } const rows[] = {
        {"none", 0, 0, 0, 0, 0},          {"filter", -300, 0, 0, 0, 0},     {"filter+env", -300, 600, 0, 0, 0},
        {"drive", 0, 0, 400, 0, 0},       {"bits", 0, 0, 0, 600, 0},        {"rate", 0, 0, 0, 0, 600},
        {"bits+rate", 0, 0, 0, 600, 600}, {"all", -300, 600, 400, 600, 600}};
    unsigned none = 0;
    for (const auto& row : rows) {
        int16_t v[col::kParams];
        for (int i = 0; i < col::kParams; ++i) v[i] = col::kParamDefs[i].def;
        v[col::FILTER] = (int16_t)row.filter;
        v[col::ENV] = (int16_t)row.env;
        v[col::DRIVE] = (int16_t)row.drive;
        v[col::BITS] = (int16_t)row.bits;
        v[col::RATE] = (int16_t)row.rate;
        col::compile(v, kRate, p);
        col::reset(s);
        Counter c;
        for (int b = 0; b < 128; ++b) {
            for (float& x : in) x = next();
            if (b % 8 == 0) col::hit(s, p, 1.0f);
            const uint32_t t0 = kSystCvr;
            col::process(s, p, kRate, in, nullptr, outL, outR, kBlock);
            const uint32_t t1 = kSystCvr;
            c.ticks += (t0 - t1) & 0xFFFFFF;
            ++c.blocks;
        }
        if (&row == rows) none = c.perBlock();
        printf("cost COLOUR|%s|stage 0|%d|%u\n", row.name, (int)(col::cost(p) * 1000.0f + 0.5f), c.perBlock() - none);
    }
}
}   // namespace

int main() {
    kSystRvr = 0xFFFFFF;
    kSystCvr = 0;
    kSystCsr = 5;   // on, the processor clock, no interrupt
    lib = new app::SampleLib;
    for (int16_t& x : cloud) x = (int16_t)(next() * 100000.0f);
    lib->items[0] = {};
    lib->items[0].length = sizeof cloud / sizeof cloud[0];
    lib->items[0].rate = 48000;   // as the shipped samples are
    lib->items[0].data = cloud;
    lib->count = 1;
    using namespace engines;
    sweep({prism::kDesc, 64, 2, 0}, true);
    sweep({fm::kDesc, 64, 2, 0}, true);
    sweep({modal::kDesc, 8, 8, 0}, true);
    sweep({metal::kDesc, 64, 2, 0}, true);
    sweep({string::kDesc, 64, 3, 0}, true);
    sweep({drum::kDesc, 64, 3, 0}, false);
    sweep({grain::kDesc, 384, 1, 128}, false);
    sweep({bow::kDesc, 64, 3, 0}, true);
    strip.lend(cloud, sizeof cloud / sizeof cloud[0]);
    for (int b = 0; b < 2048; ++b) comesIn();
    sweep({live::kDesc, 64, 3, 0}, true);
    for (int i = 0; i < engines::count(); ++i)
        if (!(swept >> i & 1)) printf("uncosted %s\n", engines::at(i)->name);
    colourStages();
    return 0;
}
