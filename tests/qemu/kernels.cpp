// Instructions per audio block per kernel, on the Cortex-M7 as QEMU runs it (mps2-an500, -icount: deterministic, one count per
// instruction). Built with the firmware's own compile flags and linked against the firmware build's own object files
// (tools/qemu_kernels.py), so a change that slows a kernel on the M7 shows here even when the host gets faster.
//
// A kernel is a row of kKernels: a name, a prepare (boot-time setup, not counted) and one audio block of I2S_BLOCK_SIZE frames. Add a
// row when a new kernel lands (worlds, engines); the slice report and the +3% ratchet (docs/LEDGER.md "Kernels") pick it up.
// Every engine and world in the registries is listed at the end; --check fails while one has no row.
#include <stdint.h>
#include <stdio.h>

#include "audio/Resolver.h"
#include "app/Sequencer.h"
#include "app/Transport.h"
#include "engines/Cathode.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "fx/FxAmp.h"
#include "fx/FxChorus.h"
#include "fx/FxComp.h"
#include "fx/FxDelay.h"
#include "fx/FxReverb.h"
#include "lean/LeanPart.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Registry.h"
#include "worlds/Aftershock.h"
#include "worlds/Fireflies.h"
#include "worlds/Registry.h"
#include "worlds/Sandpile.h"
#include "worlds/Transport.h"
#include "worlds/WorldHost.h"

namespace {

constexpr int kBlock = I2S_BLOCK_SIZE;       // the firmware's audio block (frames)
constexpr float kRate = 48000.0f;
constexpr int kWarm = 64, kRuns = 256;     // blocks before counting (lines fill, smoothers settle), then blocks counted

float inL[kBlock], inR[kBlock], outL[kBlock], outR[kBlock];

fx::FxReverb reverb;
fx::FxDelay delay;
fx::FxChorus chorus;
fx::FxComp comp;
fx::FxAmp amp;
audio::SharedTables tables;
lean::Part synth;

// the lean synth (the default engine) on the default sound, playing `notes` notes
void synthPrepare(int notes) {
    static bool built = false;
    if (!built) { tables.build(); built = true; }
    static app::Sound part;
    part = app::Sound{};
    app::defaultSynthPages(audio::sounds::pagesOf(part));
    static audio::Patch patch;
    audio::makePatch(part, nullptr, 0, 0, patch);
    static lean::Params prm;
    lean::makeParams(patch, tables, prm);
    synth.init(kRate, tables);
    synth.setVoices(lean::kMaxVoices);
    for (int n = 0; n < notes; ++n) synth.noteOn(48 + 7 * n, 0.8f, prm);
}

// A voice steal across parts (S03 #130, audit): two parts on a one-voice pool take it from each other on every block, so a block holds one
// steal (the 64-frame fade of the voice taken, audio/StealFade.h), the new note's start, and both parts' render.
lean::VoicePool stealPool;
lean::Part stealA, stealB;
lean::Params stealPrm;
bool stealTurn = false;
void stealPrepare() {
    synthPrepare(0);
    static app::Sound part;
    part = app::Sound{};
    app::defaultSynthPages(audio::sounds::pagesOf(part));
    static audio::Patch patch;
    audio::makePatch(part, nullptr, 0, 0, patch);
    lean::makeParams(patch, tables, stealPrm);
    stealPool.init(1);
    stealA.init(kRate, tables, &stealPool);
    stealB.init(kRate, tables, &stealPool);
    stealA.noteOn(48, 0.8f, stealPrm);
}
void stealRun() {
    stealTurn = !stealTurn;
    (stealTurn ? stealB : stealA).noteOn(stealTurn ? 55 : 48, 0.8f, stealPrm);
    stealA.render(outL, outR, kBlock);
    stealB.render(outL, outR, kBlock);
}

// a world runs once per tick, and a tick (>= 115 samples at 240 BPM) falls in at most one block, so a world's block is one tick
worlds::Slot world;
worlds::TimedHit worldHits[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
core::Tick worldTick = 0;
void worldPrepare(const worlds::WorldDesc* d, const uint8_t* knobs) {
    worlds::start(world, d, 7, knobs);
    for (worldTick = 0; worldTick < 8 * core::kTicksPerBar; ++worldTick) worlds::tick(world, worldTick, worldHits, cap::kWorldChannels);   // settle
}

// an engine voice on one lane, re-struck every 64 blocks so its layers keep sounding; a block is the host's two 16-sample segments
alignas(16) unsigned char drumPatch[cap::kPatchBytes], drumVoice[cap::kVoiceBytes];
engines::ModIn drumMod{};
int drumBlock = 0;
void drumPrepare(const char* preset) {
    const engines::HitCtx ctx{kRate, nullptr, nullptr, nullptr};
    engines::drum::kDesc.compile(engines::drum::findPreset(preset)->v, ctx, drumPatch);
    for (unsigned char& b : drumVoice) b = 0;
    drumBlock = 0;
}
void drumRun() {
    if (drumBlock++ % 64 == 0) {
        core::NoteEvent ev{};
        ev.note = 60; ev.vel = 127; ev.step = core::kNoStep; ev.ratchet = 1;
        const engines::HitCtx ctx{kRate, nullptr, nullptr, nullptr};
        engines::drum::kDesc.start(drumVoice, drumPatch, ev, ctx);
    }
    void* vs[1] = {drumVoice};
    for (int i = 0; i < kBlock; i += 16) engines::drum::kDesc.render(vs, 1, drumPatch, drumMod, outL + i, nullptr, kBlock - i < 16 ? kBlock - i : 16);
}

// COLOUR on a busy mono lane: filter with its envelope, drive
engines::colour::Patch colourPatch;
engines::colour::State colourState;

// Aftershock's worst case: a shock every beat keeps all its rolls live
const worlds::WorldHit kShock{0, 127, 64, 0};
void aftershockTick() {
    const bool beat = worldTick % core::kTicksPerBeat == 0;
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels, beat ? &kShock : nullptr, beat);
}
void aftershockPrepare() {
    worlds::start(world, &worlds::aftershock::kDesc, 7, worlds::aftershock::kPreset[worlds::aftershock::kSeismic].knobs);
    for (worldTick = 0; worldTick < 8 * core::kTicksPerBar;) aftershockTick();   // settle
}
// Sandpile's worst tick: a release's plan, counted on a copy, then its first hit. The pile is primed at 3 with one
// grain dammed on the centre (a 120-cell avalanche, the largest a single grain can start on 8 x 8); every run
// restores that slot and ticks the window's first tick.
worlds::Slot sandpileHeld;
void sandpilePrepare() {
    uint8_t k[cap::kWorldKnobs];
    for (int i = 0; i < cap::kWorldKnobs; ++i) k[i] = worlds::sandpile::kPreset[worlds::sandpile::kFill].knobs[i];
    k[worlds::sandpile::kPour] = 0;
    worlds::start(world, &worlds::sandpile::kDesc, 7, k);
    auto& st = *reinterpret_cast<worlds::sandpile::State*>(world.state);
    for (uint8_t& c : st.cell) c = 3;
    st.cell[(worlds::sandpile::kSide / 2) * worlds::sandpile::kSide + worlds::sandpile::kSide / 2] = 4;
    const core::Tick window = worlds::sandpile::holdBars(k[worlds::sandpile::kHold]) * core::kTicksPerBar - core::kTicksPerBeat;
    for (worldTick = 0; worldTick < window; ++worldTick) worlds::tick(world, worldTick, worldHits, cap::kWorldChannels);
    sandpileHeld = world;
}
void sandpileRelease() {
    world = sandpileHeld;
    worlds::tick(world, worldTick, worldHits, cap::kWorldChannels);
}
// one engine lane (C3): one compiled preset, one voice, rendered in segments of at most 16 samples as the host does, re-struck every
// eighth block so the count covers start() and a sounding hit, never an idle voice
struct EngineLane {
    const engines::EngineDesc* d = nullptr;
    alignas(16) unsigned char patch[cap::kPatchBytes];
    alignas(16) unsigned char voice[cap::kVoiceBytes];
    alignas(16) unsigned char arena[64];   // the lane state of a host row (CATHODE's LFO, order, seed)
    engines::HitCtx ctx{kRate, &tables, nullptr, arena};
    engines::ModIn mod{};
    int blocks = 0;
    void prepare(const engines::EngineDesc& desc, const int16_t* v) {
        d = &desc;
        for (unsigned char& b : voice) b = 0;
        if (d->init) d->init(d->arenaBytes ? arena : nullptr, ctx);
        d->compile(v, ctx, patch);
        blocks = 0;
    }
    void block() {
        if (blocks++ % 8 == 0) {   // count-ok: the re-strike period, in blocks
            core::NoteEvent ev{};
            ev.note = 60; ev.vel = 127; ev.step = core::kNoStep; ev.ratchet = 1;
            d->start(voice, patch, ev, ctx);
        }
        void* vs[1] = {voice};
        float* r = (d->flags & engines::kMono) ? nullptr : outR;
        for (int i = 0; i < kBlock; i += 16) {   // count-ok: C3's largest segment
            const int n = kBlock - i < 16 ? kBlock - i : 16;   // count-ok: C3's largest segment
            d->render(vs, 1, patch, mod, outL + i, r ? r + i : nullptr, n);
            mod.t += (uint32_t)n;
        }
    }
};
EngineLane lane;

// The resolver (S12): a block's recompose with nothing moved (ten sounds), and one with a knob turned plus a note's full set of locks
// resolved over eff (what a p-locked note start costs before its patch is made)
app::Project resolverProject;
audio::Resolver resolver;
app::Sound resolved;
app::Lock resolverLocks[app::kLocksPerStep];
int16_t resolverTurn = 0;
void resolverPrepare() {
    app::makeDefaultProject(resolverProject);
    resolver.bind(resolverProject);
    for (int i = 0; i < app::kLocksPerStep; ++i) resolverLocks[i] = {app::lockKey(app::PG_FLT1 + i % 3, i), 0, (int16_t)(10 * i)};
}
void resolverNote() {
    audio::sounds::synthPages(resolverProject, 0)[app::PG_FLT1][1] = (int16_t)(resolverTurn++ & 127);
    resolver.recompose();
    resolver.resolve(0, resolverLocks, app::kLocksPerStep, resolved);
}

// CATHODE as a C3 row (host row, lean/LeanEngine.cpp): the lean.voice1 sound through compile/start/render, to set against lean.voice1
void cathodePrepare() {
    synthPrepare(0);   // builds the tables once
    static app::Sound s;
    app::defaultSynthPages(audio::sounds::pagesOf(s));
    lane.prepare(engines::cathode::kDesc, s.params);
}


// The sequencer (app/Sequencer.cpp, audio interrupt): one call is one step of the DEMO factory project, everything it queues delivered, so a
// row is the block that holds a step (the interrupt's step peak, less the instrument's note starts: the sink does nothing). seq.step.landing:
// the same with a landing on every step (P01, core/Landing.h).
struct NullSink : app::NoteSink {
    int32_t h = 0;
    int32_t noteOn(const app::NoteStart&, int) override { return h++ & 0xffff; }
    void noteOff(int, int32_t, int) override {}
};
app::Project seqPj;
app::Transport seqTp;
NullSink seqSink;
app::Sequencer* seqp;
int seqFrames;
uint8_t seqFlips = 0;
void seqPrepare() {
    app::makeFactoryProject(0, seqPj);
    static app::Sequencer s(seqPj, seqTp, seqSink);
    seqp = &s;
    s.setSampleRate(kRate);
    seqFrames = (int)(kRate * 60.0 / seqPj.bpm / 4.0) + 1;   // one call = one step
    seqTp.gstep = -1; seqTp.pstep = 0; seqTp.playGen = 1; seqTp.playing = 1;
}
void seqStep() { seqp->process(seqFrames, 0); }
void seqStepLand() {
    seqTp.landings.push(core::Landing{core::LandKind::MuteFlip, core::LandGrid::Step, 5, 0, ++seqFlips});
    seqp->process(seqFrames, 0);
}

struct Kernel {
    const char* name;
    void (*prepare)();
    void (*block)();
};

const Kernel kKernels[] = {
    {"seq.step", seqPrepare, seqStep},
    {"seq.step.landing", seqPrepare, seqStepLand},
    {"fx.reverb", [] { reverb.prepare(kRate); reverb.set(0.7f, 2.5f, 6000, 20, 1, 0.3f, 120, 0.5f); },
     [] { reverb.process(inL, inR, outL, outR, kBlock); }},
    {"fx.delay", [] { delay.prepare(kRate); delay.set(375, 0.45f, 5000, 0.5f, 0.2f, 120, 0.5f); },
     [] { delay.process(inL, inR, outL, outR, kBlock); }},
    {"fx.chorus", [] { chorus.prepare(kRate); chorus.set(0.6f, 0.5f, 8, 0.2f, 1, 8000, 100, 0.5f); },
     [] { chorus.process(inL, inR, outL, outR, kBlock); }},
    {"fx.comp", [] { comp.prepare(kRate); comp.set(true, -18, 4, 5, 120, 6, 1, 80); },
     [] { comp.process(outL, outR, kBlock); }},
    {"fx.amp", [] { amp.prepare(kRate); fx::AmpSettings a; a.model = 2; a.drive = 0.5f; amp.set(a); },
     [] { amp.process(outL, outR, kBlock); }},
    {"lean.voice1", [] { synthPrepare(1); }, [] { synth.render(outL, outR, kBlock); }},
    {"lean.voices5", [] { synthPrepare(lean::kMaxVoices); }, [] { synth.render(outL, outR, kBlock); }},
    {"lean.steal", stealPrepare, stealRun},
    {"resolver.idle", resolverPrepare, [] { resolver.recompose(); }},
    {"resolver.note", resolverPrepare, resolverNote},
    {"engine.drum.snare", [] { drumPrepare("SNARE"); }, drumRun},
    {"engine.drum.kick", [] { drumPrepare("KICK"); }, drumRun},
    {"colour.busy",
     [] {
         int16_t v[engines::colour::kParams];
         for (int i = 0; i < engines::colour::kParams; ++i) v[i] = engines::colour::kParamDefs[i].def;
         v[engines::colour::FILTER] = -300; v[engines::colour::RESO] = 500; v[engines::colour::ENV] = 600; v[engines::colour::DRIVE] = 400;
         engines::colour::compile(v, kRate, colourPatch);
         engines::colour::reset(colourState);
     },
     [] { engines::colour::process(colourState, colourPatch, kRate, inL, nullptr, outL, outR, kBlock); }},
    {"world.fireflies", [] { worldPrepare(&worlds::fireflies::kDesc, worlds::fireflies::kPreset[worlds::fireflies::kFlams].knobs); },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.transport", [] { static const uint8_t knobs[4] = {64, 0, 0, 0}; worldPrepare(&worlds::transport::kDesc, knobs); },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.aftershock", aftershockPrepare, aftershockTick},
    {"world.sandpile", [] { worldPrepare(&worlds::sandpile::kDesc, worlds::sandpile::kPreset[worlds::sandpile::kScree].knobs); },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.sandpile.release", sandpilePrepare, sandpileRelease},
    {"engine.metal", [] { lane.prepare(engines::metal::kDesc, engines::metal::findPreset("CYMBAL")->v); }, [] { lane.block(); }},
    {"engine.fm", [] { lane.prepare(engines::fm::kDesc, engines::fm::findPreset("BELL")->v); }, [] { lane.block(); }},
    {"engine.fm.chord", [] { lane.prepare(engines::fm::kDesc, engines::fm::findPreset("CHORD")->v); }, [] { lane.block(); }},
    {"engine.modal", [] { lane.prepare(engines::modal::kDesc, engines::modal::findPreset("TOM")->v); }, [] { lane.block(); }},
    {"engine.cathode", cathodePrepare, [] { lane.block(); }},
};

// SysTick runs from QEMU's virtual clock; under -icount shift=S an instruction is 2^S ns and the 25 MHz SysTick ticks every 40 ns
volatile uint32_t& kSystCsr = *(volatile uint32_t*)0xE000E010;
volatile uint32_t& kSystRvr = *(volatile uint32_t*)0xE000E014;
volatile uint32_t& kSystCvr = *(volatile uint32_t*)0xE000E018;

uint32_t noise = 22222;
float next() { noise = noise * 1664525u + 1013904223u; return (int32_t)noise * (0.25f / 2147483648.0f); }

}  // namespace

int main() {
    kSystRvr = 0xFFFFFF;
    kSystCvr = 0;
    kSystCsr = 5;   // on, the processor clock, no interrupt
    for (const Kernel& k : kKernels) {
        k.prepare();
        uint64_t ticks = 0;
        for (int b = 0; b < kWarm + kRuns; ++b) {
            for (int i = 0; i < kBlock; ++i) { inL[i] = next(); inR[i] = next(); outL[i] = inL[i]; outR[i] = inR[i]; }
            const uint32_t t0 = kSystCvr;
            k.block();
            const uint32_t t1 = kSystCvr;
            if (b >= kWarm) ticks += (t0 - t1) & 0xFFFFFF;
        }
        printf("kernel %s %llu\n", k.name, (unsigned long long)(ticks * 40 / kRuns));   // virtual ns per block: instructions << shift
    }
    // every registered unit, so qemu_kernels.py --check fails while one has no Kernels row (engine.<name>* / world.<name>)
    for (int i = 0; i < engines::count(); ++i) printf("unit engine %s\n", engines::at(i)->name);
    for (int i = 0; i < worlds::count(); ++i) printf("unit world %s\n", worlds::at(i)->name);
    return 0;
}
