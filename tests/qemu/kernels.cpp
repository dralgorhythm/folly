// Instructions per audio block per kernel, on the Cortex-M7 as QEMU runs it (mps2-an500, -icount: deterministic). Built
// and linked by tools/qemu_kernels.py with the firmware's own flags and object files. A row of kKernels: a name, a
// prepare (not counted) and one audio block; the mean of the run, or its worst block where the row says so. Every
// registered engine and world must have one (--check). docs/LEDGER.md "Kernels" holds the counts.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "core/capacity/Voices.h"
#include "../app/HostServices.h"
#include "app/KitSwap.h"
#include "app/Learned.h"
#include "app/Model.h"
#include "app/ProjectFile.h"
#include "app/ProjectMark.h"
#include "app/Sequencer.h"
#include "app/SongKnobs.h"
#include "app/SongSwap.h"
#include "app/Spelling.h"
#include "app/Transport.h"
#include "app/Ui.h"
#include "gfx/Screen.h"
#include "gfx/Tuner.h"
#include "core/Random.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "DryInstrument.h"
#include "audio/MoverWave.h"
#include "audio/Movers.h"
#include "audio/Recorder.h"
#include "audio/Resolver.h"
#include "audio/Sampler.h"
#include "audio/Strip.h"
#include "audio/WaveBanks.h"
#include "core/Crc32.h"
#include "engines/Bow.h"
#include "engines/Colour.h"
#include "engines/Amp.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Live.h"
#include "fx/FxAmp.h"
#include "fx/FxChorus.h"
#include "fx/FxComp.h"
#include "fx/FxDelay.h"
#include "fx/FxReverb.h"
#include "fx/Duck.h"
#include "fx/FxPunch.h"
#include "fx/MixGrit.h"
#include "fx/FxTone.h"
#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/LaneScope.h"
#include "fx/lane/LaneStrip.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "gfx/fonts/Fonts.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"
#include "engines/Registry.h"
#include "worlds/Aftershock.h"
#include "worlds/Ringing.h"
#include "worlds/Fireflies.h"
#include "worlds/Registry.h"
#include "worlds/Loom.h"
#include "worlds/Owls.h"
#include "worlds/Pawnshop.h"
#include "worlds/Sandpile.h"
#include "worlds/Switchyard.h"
#include "worlds/Constellation.h"
#include "worlds/Tombola.h"
#include "worlds/Traffic.h"
#include "worlds/Transport.h"
#include "worlds/WorldHost.h"
#include "app/Deck.h"

namespace {

constexpr int kBlock = I2S_BLOCK_SIZE;   // frames
constexpr float kRate = 44100.0f;   // the board's
constexpr int kWarm = 64, kRuns = 256;   // blocks before counting (lines fill, smoothers settle), then blocks counted

float inL[kBlock], inR[kBlock], outL[kBlock], outR[kBlock];

fx::FxReverb reverb;
int reverbTurn = 0, ampTurn = 0;
fx::FxDelay delay;
fx::FxChorus chorus;
fx::FxComp comp;
fx::FxTone tone;
fx::Duck duck;
fx::FxPunch punch;
fx::MixGrit grit;
float gritL[kBlock], gritR[kBlock];
fx::FxLimit limiter;
float limiterPeak[2];
fx::FxAmp amp;
// a tick (>= 115 samples at 240 BPM) falls in at most one block, so a world's block is one tick
worlds::Slot world;
worlds::TimedHit worldHits[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
core::Tick worldTick = 0;
void worldPrepare(const worlds::WorldDesc* d, const uint8_t* knobs) {
    worlds::start(world, d, 7, knobs);
    // settle
    for (worldTick = 0; worldTick < 8 * core::kTicksPerBar; ++worldTick)
        worlds::tick(world, worldTick, worldHits, cap::kWorldChannels);
}

// re-struck every 64 blocks so its layers keep sounding; a block is the host's two 16-sample segments
alignas(16) unsigned char drumPatch[cap::kPatchBytes], drumVoice[cap::kVoiceBytes];
engines::ModIn drumMod{};
int drumBlock = 0;
void drumPrepare(const char* preset) {
    const engines::HitCtx ctx{kRate};
    engines::drum::kDesc.compile(engines::presetValues(engines::drum::kDesc, preset), ctx, drumPatch);
    for (unsigned char& b : drumVoice) b = 0;
    drumBlock = 0;
}
void drumRun() {
    if (drumBlock++ % 64 == 0) {
        core::NoteEvent ev{};
        ev.note = 60;
        ev.vel = 127;
        ev.step = core::kNoStep;
        ev.ratchet = 1;
        const engines::HitCtx ctx{kRate};
        engines::drum::kDesc.start(drumVoice, drumPatch, ev, ctx);
    }
    void* vs[1] = {drumVoice};
    for (int i = 0; i < kBlock; i += 16)
        engines::drum::kDesc.render(vs, 1, drumPatch, drumMod, outL + i, nullptr, kBlock - i < 16 ? kBlock - i : 16);
}

// The governor's tail rung (audio/VoicePool.h endQuiet) at a full pool: every voice is a candidate, under -40 dB after
// a lane gain of 0.001 even at its velocity floor. Each block it ranks the pool and ends the most it may
// (cap::kStealFades: 64 frames of the voice rendered now), the fades play, and the voices it ended come back as copies,
// so the row is the rung's own cost.
struct RungClient final : audio::VoiceClient {
    bool voiceHeld(const void*) const override { return false; }
    void fadeVoice(void* v, float* l, float* r, int frames) override {
        void* vs[1] = {v};
        for (int i = 0; i < frames; i += 16) engines::drum::kDesc.render(vs, 1, drumPatch, drumMod, l + i, nullptr, 16);
        for (int i = 0; i < frames; ++i) r[i] = l[i];
    }
    void voiceTaken(int) override {}
    float voiceLevel(const void* v) const override { return engines::drum::kDesc.level(v) * 0.001f; }
    bool voiceFalls(const void*) const override { return true; }
    float voiceCost(const void*) const override { return engines::drum::kDesc.cost(drumPatch); }
};
audio::VoicePool rungPool;
RungClient rungClient;
alignas(16) unsigned char rungStruck[cap::kVoiceBytes];   // a KICK struck and one segment in: what each refill copies
void rungStrike(void* v) { memcpy(v, rungStruck, cap::kVoiceBytes); }
void rungFill() {
    for (;;) {
        void* v = rungPool.acquire(&rungClient, 0);
        if (!v) break;
        rungStrike(v);
    }
}
void rungPrepare() {
    drumPrepare("KICK");
    memset(rungStruck, 0, sizeof rungStruck);
    core::NoteEvent ev{};
    ev.note = 48;
    ev.vel = 127;
    ev.step = core::kNoStep;
    ev.ratchet = 1;
    const engines::HitCtx ctx{kRate};
    engines::drum::kDesc.start(rungStruck, drumPatch, ev, ctx);
    void* vs[1] = {rungStruck};
    float sink[16] = {};
    engines::drum::kDesc.render(vs, 1, drumPatch, drumMod, sink, nullptr, 16);
    rungPool.init(cap::kVoices);
    rungFill();
}
void rungRun() {
    rungPool.endQuiet(0.01f, 100.0f);
    rungPool.playFades(&rungClient, outL, outR, kBlock);
    // a fade is 64 frames: both blocks' worth, so the next block's rung has them free
    rungPool.playFades(&rungClient, outL, outR, kBlock);
    rungFill();   // the pool is full for the next block
}

// COLOUR on a busy mono lane: filter with its envelope, drive
engines::colour::Patch colourPatch;
engines::colour::State colourState;
float laneSum[kBlock];
int colourBlock = 0;
void colourBusy(int16_t drift) {
    int16_t v[engines::colour::kParams];
    for (int i = 0; i < engines::colour::kParams; ++i) v[i] = engines::colour::kParamDefs[i].def;
    v[engines::colour::FILTER] = -300;
    v[engines::colour::RESO] = 500;
    v[engines::colour::ENV] = 600;
    v[engines::colour::DRIVE] = 400;
    v[engines::colour::DRIFT] = drift;
    engines::colour::compile(v, kRate, colourPatch);
    engines::colour::reset(colourState);
    colourBlock = 0;
}
// colour.locks: a step locks FILTER and PAN on ten lanes in one block: colour::lay works out one cutoff (one powf) and
// the gains, not the whole patch (five powf and an expf)
engines::colour::Patch lockPatch[app::kLanes];
int16_t lockValues[app::kLanes][engines::colour::kParams];
int lockFlip = 0;
void colourLocksPrepare() {
    namespace col = engines::colour;
    for (int l = 0; l < app::kLanes; ++l) {
        for (int i = 0; i < col::kParams; ++i) lockValues[l][i] = col::kParamDefs[i].def;
        lockValues[l][col::FILTER] = -300;
        lockValues[l][col::RESO] = 500;
        col::compile(lockValues[l], kRate, lockPatch[l]);
    }
}
void colourLocks() {
    namespace col = engines::colour;
    lockFlip ^= 1;
    for (int l = 0; l < app::kLanes; ++l) {
        lockValues[l][col::FILTER] = (int16_t)(lockFlip ? -700 - l : -300);
        lockValues[l][col::PAN] = (int16_t)(lockFlip ? -1000 : 0);
        col::lay(lockValues[l], 1u << col::FILTER | 1u << col::PAN, kRate, lockPatch[l]);
    }
}
// DRIFT at full: a hit every 8 blocks draws its three offsets (as audio/EngineLanes does), its level ramps on the lane
// sum and its tone moves the cutoff
void colourDrift() {
    namespace col = engines::colour;
    if (colourBlock++ % 8 == 0) {
        const core::Tick t = (core::Tick)colourBlock * 24;
        col::hit(
            colourState, colourPatch, 1.0f,
            col::drift(colourPatch, core::rnd(7, 0, t, core::purpose::DriftLevel),
                       core::rnd(7, 0, t, core::purpose::DriftPitch), core::rnd(7, 0, t, core::purpose::DriftTone)));
    }
    for (int i = 0; i < kBlock; ++i) laneSum[i] = inL[i];   // scaled in place
    col::level(colourState, laneSum, nullptr, kBlock);
    col::process(colourState, colourPatch, kRate, laneSum, nullptr, outL, outR, kBlock);
}

// worst case: a shock every beat keeps all Aftershock's rolls live
const worlds::WorldHit kShock{0, 127, 64, 0};
void aftershockTick() {
    const bool beat = worldTick % core::kTicksPerBeat == 0;
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels, beat ? &kShock : nullptr, beat);
}
void aftershockPrepare() {
    worlds::start(world, &worlds::aftershock::kDesc, 7,
                  worlds::aftershock::kPreset[worlds::aftershock::kSeismic].knobs);
    for (worldTick = 0; worldTick < 8 * core::kTicksPerBar;) aftershockTick();   // settle
}
// dearest: a lane that fills every 16th, and ROWDY, so all four owls look through its twenty kept hits both times round
// while the next call is written
const worlds::WorldHit kHat{0, 90, 64, 0};
void owlsTick() {
    const bool step = worldTick % cap::kTicksPerStep == 0;
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels, step ? &kHat : nullptr, step);
}
void owlsPrepare() {
    worlds::start(world, &worlds::owls::kDesc, 7, worlds::owls::kPreset[worlds::owls::kParliament].knobs);
    // settle, up to where your turn is over and the answers are made
    for (worldTick = 0; worldTick < 10 * core::kTicksPerBar - kRuns / 2;) owlsTick();
}
// dearest: three full shelves that owe the most, over a lane that hits every 16th; the worst tick is a bar line's
void pawnshopTick() {
    static int told;
    const bool step = worldTick % cap::kTicksPerStep == 0;
    if (step) told = told % worlds::kNames + 1;
    const worlds::WorldHit found{(uint8_t)(told % worlds::pawnshop::kRows), 90, (uint8_t)told, 0};
    const uint8_t ago = 0;
    world.oldest = (uint8_t)((told + worlds::kNames - 60) % worlds::kNames + 1);
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels, step ? &found : nullptr, step, &ago);
}
void pawnshopPrepare() {
    static const uint8_t knobs[cap::kWorldKnobs] = {127, 127, 127, 127};
    worlds::start(world, &worlds::pawnshop::kDesc, 7, knobs);
    world.mischief = 64;
    for (worldTick = 0; worldTick < 5 * core::kTicksPerBar - kRuns / 2;) pawnshopTick();
    for (auto& row : reinterpret_cast<worlds::pawnshop::State*>(world.state)->owes)
        for (uint16_t& d : row) d = 16 * 256;
}
// dearest: a satin 8, three up, Mischief 64: every pick draws eight thread errors and works out all eight warps' ranks;
// the worst tick is a pick's 16th
void loomPrepare() {
    static const uint8_t knobs[cap::kWorldKnobs] = {120, 24, 127, 127};
    worldPrepare(&worlds::loom::kDesc, knobs);
    world.mischief = 64;
}
// Worst tick: a full pour on the centre of a square primed at 3 drops its last grain one step before the window, so the
// 120-cell avalanche (the largest a single grain starts on 8 x 8) is counted ahead in the fewest ticks. The run goes
// from that grain to the downbeat, then restores the slot to go round again.
worlds::Slot sandpileHeld;
core::Tick sandpileFrom, sandpileTo;
void sandpilePrepare() {
    uint8_t k[cap::kWorldKnobs];
    for (int i = 0; i < cap::kWorldKnobs; ++i) k[i] = worlds::sandpile::kPreset[worlds::sandpile::kFill].knobs[i];
    k[worlds::sandpile::kPour] = 127;   // a grain every step
    k[worlds::sandpile::kSite] = 0;   // on the centre
    worlds::start(world, &worlds::sandpile::kDesc, 7, k);
    auto& st = *reinterpret_cast<worlds::sandpile::State*>(world.state);
    for (uint32_t& row : st.row) row = 0x33333333u;
    st.acc = 2 << 8;   // two grains owed: the first step drops one for sure
    sandpileTo = worlds::sandpile::holdBars(k[worlds::sandpile::kHold]) * core::kTicksPerBar;
    sandpileFrom = sandpileTo - core::kTicksPerBeat - cap::kTicksPerStep;   // the last step the pour drops on
    worldTick = sandpileFrom;
    sandpileHeld = world;
}
void sandpileRelease() {
    if (worldTick == sandpileTo) {
        world = sandpileHeld;
        worldTick = sandpileFrom;
    }
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels);
}
// dearest: eight bells in 16th triplets, Mischief at the top (calls and clips drawn), a heard hit every beat (the lane
// conducting)
const worlds::WorldHit kConduct{0, 100, 64, 0};
void ringingTick() {
    const bool beat = worldTick % core::kTicksPerBeat == 0;
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels, beat ? &kConduct : nullptr, beat);
}
void ringingPrepare() {
    worlds::start(world, &worlds::ringing::kDesc, 7, worlds::ringing::kPreset[worlds::ringing::kWedding].knobs);
    world.mischief = 127;
    for (worldTick = 0; worldTick < 2 * core::kTicksPerBar;) ringingTick();   // settle
}
// dearest: all eight beads, every pair checked every tick, none settling
void tombolaPrepare() {
    uint8_t k[cap::kWorldKnobs];
    for (int i = 0; i < cap::kWorldKnobs; ++i) k[i] = worlds::tombola::kPreset[worlds::tombola::kRattle].knobs[i];
    k[worlds::tombola::kBalls] = 127;
    world.mischief = 0;   // the shared slot keeps the row before's Mischief (Ringing sets 127): this row is Mischief 0
    worldPrepare(&worlds::tombola::kDesc, k);
}
// worst tick: the most cars (24) at LIMIT 5 on a 64-cell road past four flags, Mischief braking: a step's four rules,
// its passes and its readings (the other 23 ticks only sound passes)
void trafficPrepare() {
    static const uint8_t k[cap::kWorldKnobs] = {127, 127, 127, 127};
    worldPrepare(&worlds::traffic::kDesc, k);
    world.mischief = 64;
}
// rendered in segments of at most 16 samples as the host does, re-struck every eighth block so the count covers start()
// and never an idle voice
struct EngineLane {
    const engines::EngineDesc* d = nullptr;
    alignas(16) unsigned char patch[cap::kPatchBytes];
    alignas(16) unsigned char voice[cap::kVoiceBytes];
    // the largest arena a registered engine or host row asks for
    alignas(16) unsigned char arena[engines::string::kArenaBytes];
    engines::HitCtx ctx{kRate};
    engines::ModIn mod{};
    int blocks = 0;
    void prepare(const engines::EngineDesc& desc, const int16_t* v) {
        d = &desc;
        for (unsigned char& b : voice) b = 0;
        // too big: silent, and the count shows it
        ctx.arena = desc.arenaBytes == 0 ? nullptr : desc.arenaBytes <= sizeof arena ? arena : nullptr;
        if (d->init) d->init(ctx.arena, ctx);
        d->compile(v, ctx, patch);
        mod = {};
        blocks = 0;
    }
    void block(int up = 0) {
        if (blocks++ % 8 == 0) {   // the re-strike period, in blocks
            core::NoteEvent ev{};
            ev.note = (int8_t)(60 + up);
            ev.vel = 127;
            ev.step = core::kNoStep;
            ev.ratchet = 1;
            d->start(voice, patch, ev, ctx);
        }
        void* vs[1] = {voice};
        float* r = (d->flags & engines::kMono) ? nullptr : outR;
        for (int i = 0; i < kBlock; i += 16) {   // C3's largest segment
            const int n = kBlock - i < 16 ? kBlock - i : 16;   // C3's largest segment
            d->render(vs, 1, patch, mod, outL + i, r ? r + i : nullptr, n);
        }
    }
    // a new value every block, two semitones either way, as a mover or a hand on the wheel gives
    void bendBlock() {
        mod.bend = (float)(blocks % 64 - 32) * (1.0f / 192.0f);   // a saw of 64 blocks
        block();
    }
};
EngineLane lane;
// a preset with its AMP page in use: the most the envelope costs, always on its way
void ampPrepare(const engines::EngineDesc& d, const char* preset, int attack, int stringTune = 0) {
    static int16_t v[cap::kSoundParams];
    memcpy(v, engines::presetValues(d, preset), sizeof(int16_t) * d.nParams);
    if (stringTune) v[engines::string::TUNE] = (int16_t)stringTune;
    v[attack + engines::amp::kAttack] = 20;
    v[attack + engines::amp::kDecay] = 400;
    v[attack + engines::amp::kSustain] = 500;
    v[attack + engines::amp::kRelease] = 200;
    lane.prepare(d, v);
}

// densest: a hit every eight blocks keeps all eight grains sounding, every one stereo, an octave up, the sample in
// SDRAM as on the board. shed: both of the governor's rungs.
int16_t grainAudio[1 << 16] __attribute__((section(".sdram")));
void livePrepare(int param, int value) {
    static audio::Strip strip;
    static const BarNow now{};
    constexpr uint32_t kFrames = sizeof grainAudio / sizeof grainAudio[0];
    strip.lend(grainAudio, kFrames);
    float x[kBlock];
    uint32_t s = 1;
    for (uint32_t i = 0; i < kFrames; i += kBlock) {
        for (float& f : x) f = (float)(int32_t)(s = s * 1664525u + 1013904223u) * (0.25f / 2147483648.0f);
        strip.block(x, kBlock, now, 0);
    }
    strip.addMark(strip.end() - 60000);
    static int16_t v[engines::live::kParams];
    memcpy(v, engines::presetValues(engines::live::kDesc, "CHOPPED"), sizeof v);
    v[param] = (int16_t)value;
    lane.ctx.strip = &strip;
    lane.prepare(engines::live::kDesc, v);
    lane.mod.at = strip.end();
}
void freeStress();   // below: the instruments of the stress rows, which have run
void grainPrepare(bool shed) {
    using namespace engines::grain;
    static app::SampleLib* lib = nullptr;
    if (!lib) {
        freeStress();
        lib = new app::SampleLib;
        uint32_t s = 1;
        // a noise word's top half
        for (int16_t& x : grainAudio) {
            s = s * 1664525u + 1013904223u;
            x = (int16_t)(s >> 16);
        }
        lib->items[0] = {};
        lib->items[0].length = sizeof grainAudio / sizeof grainAudio[0];
        lib->items[0].rate = 48000;   // as the shipped samples are
        lib->items[0].data = grainAudio;
        lib->count = 1;
    }
    static int16_t v[kParams];
    memcpy(v, presetValues(kDesc, "FROST"), sizeof v);
    v[SAMPLE] = 0;
    v[DENSITY] = 1000;
    v[TUNE] = 120;
    lane.ctx.samples = lib;
    lane.prepare(kDesc, v);
    if (shed) kDesc.shed(lane.patch, 3);   // rungs 0 and 1
    lane.ctx.samples = nullptr;   // the patch holds the sample
}

// a card bank (audio/WaveBanks.h) in SDRAM, as the board holds it, from a pack built in memory (an integrated saw in
// every frame: the cost is the read, not the wave)
struct MemPack : storage::NpkSource {
    uint8_t* b = nullptr;
    uint32_t n = 0;
    uint32_t size() override { return n; }
    bool readAt(uint32_t at, void* dst, uint32_t len) override {
        if (at > n || len > n - at) return false;
        memcpy(dst, b + at, len);
        return true;
    }
};
audio::WaveBanks cardBanks __attribute__((section(".sdram")));
uint8_t cardPack[storage::kNpkHeader + storage::kNpkEntry + audio::WaveBanks::kSectionBytes]
    __attribute__((section(".sdram")));
void prismCardSetup(bool two) {
    using audio::WaveBanks;
    using namespace storage;
    static MemPack m;
    const uint32_t table = kNpkHeader + kNpkEntry;
    memset(cardPack, 0, sizeof cardPack);
    memcpy(cardPack, "NPK1", 4);
    core::wr16(cardPack + 4, 1);
    core::wr16(cardPack + 6, 1);
    core::wr32(cardPack + 8, sizeof cardPack);
    memcpy(cardPack + kNpkHeader, "BANK", 4);
    core::wr32(cardPack + kNpkHeader + 4, table);
    core::wr32(cardPack + kNpkHeader + 8, WaveBanks::kSectionBytes);
    uint8_t* h = cardPack + table;
    core::wr16(h, 0);
    h[2] = WaveBanks::kFrames;
    core::wr16(h + 4, WaveBanks::kLen);
    const float un = 1.0f / 8192.0f;
    uint32_t ub;
    memcpy(&ub, &un, 4);
    core::wr32(h + 8, ub);
    uint8_t* q = h + WaveBanks::kHeadBytes;
    for (int f = 0; f < WaveBanks::kFrames; ++f)
        for (int k = 0; k < WaveBanks::kStride; ++k) {   // the integral of a saw: a parabola, 0 at both ends
            const int x = k - WaveBanks::kLen / 2;
            core::wr16(q + 2 * (f * WaveBanks::kStride + k),
                       (uint32_t)(int16_t)((WaveBanks::kLen / 2) * (WaveBanks::kLen / 2) / 2 - x * x / 2));
        }
    core::wr32(h + 12, core::crc32(q, WaveBanks::kSampleBytes));
    core::wr32(cardPack + 12, core::crc32(cardPack + 16, sizeof cardPack - 16));
    m.b = cardPack;
    m.n = sizeof cardPack;
    cardBanks.attach(&m);
    const int16_t ids[] = {0};
    for (int i = 0; i < 4 && !cardBanks.want(ids, 1); ++i) {}   // one bank loads in one call
    static int16_t v[engines::prism::kParams];
    memcpy(v, engines::presetValues(engines::prism::kDesc, "GLASS"), sizeof v);
    v[engines::prism::BANK] = 0;
    if (two) {   // bank + bank: OSC 2 on the same bank, its own frame, a fifth up
        v[engines::prism::O2_LEVEL] = 790;
        v[engines::prism::O2_SHAPE] = 800;
        v[engines::prism::O2_TUNE] = 70;
        v[engines::prism::O2_BANK] = 0;
    }
    lane.ctx.banks = &cardBanks;
    lane.prepare(engines::prism::kDesc, v);
    lane.ctx.banks = nullptr;
}
void prismCardPrepare() { prismCardSetup(false); }
void prismCard2Prepare() { prismCardSetup(true); }

// a block's recompose with nothing moved (ten sounds), and one with a knob turned plus a note's full set of locks
// resolved over eff
app::Project resolverProject;
audio::Resolver resolver;
app::Sound resolved;
app::Lock resolverLocks[app::kLocksPerStep];
int16_t resolverTurn = 0;
void resolverPrepare() {
    app::makeDefaultProject(resolverProject);
    resolver.bind(resolverProject);
    for (int i = 0; i < app::kLocksPerStep; ++i)
        resolverLocks[i] = {app::lockKey(app::PG_FLT1 + i % 3, i), 0, (int16_t)(10 * i)};
}
void resolverNote() {
    audio::sounds::synthPages(resolverProject, 0)[app::PG_FLT1][1] = (int16_t)(resolverTurn++ & 127);
    resolver.recompose(audio::Resolver::kSounds, 1u);   // told whose: Instrument::watch
    resolver.resolve(0, resolverLocks, app::kLocksPerStep, resolved);
}

// Sequencer::process on the board's stress scene (app::makeStressProject: ten lanes, each a note on every 16th, half
// the steps locked), with a sink that does nothing. seq.step is the run's worst block (ten notes read, placed and
// queued, the last step's ten ended); seq.block is the mean, a block where nothing falls due.
struct NullSink : app::NoteSink {
    int32_t n = 0;
    int32_t noteOn(const app::NoteStart&, int) override { return n++ & 0xFFFF; }
    void noteOff(int, int32_t, int) override {}
};
NullSink seqSink;
app::Transport seqTransport;
app::Sequencer* seq = nullptr;
app::Project seqProject __attribute__((section(".sdram")));   // as the board holds it
void seqPrepare() {
    static app::Sequencer s(seqProject, seqTransport, seqSink);
    app::makeStressProject(seqProject);
    seq = &s;
    seq->setSampleRate(kRate);
    seqTransport.playing = 0;
    seq->process(kBlock, 0);   // a STOP between the two rows
    seqTransport.pat = 0;   // from the top: a row must count the same wherever it is in the list
    seqTransport.nextPat = -1;
    seqTransport.pstep = 0;
    seqTransport.fillLanded = app::FH_NONE;
    seqTransport.playing = 1;
    seqTransport.playGen = seqTransport.playGen + 1;
}
constexpr int kSeqRuns = 1024;   // blocks counted: six steps at 140 BPM
// FILL from PLAY (app/Energy.h) lifts the scene to Peak on its last beat: every lane accents, and the bar's last step
// rolls on all ten (kFillRatchets: thirty notes queued in one block). The scene leaves that step without locks; a
// player can lock it, so here it holds those of the step before.
void seqFillPrepare() {
    seqPrepare();
    app::Ground& g = seqProject.grounds[0];
    app::StepLock from[cap::kLanes * app::kLocksPerStep];
    int n = 0;
    for (int i = 0; i < g.nLocks && n < (int)(sizeof from / sizeof from[0]); ++i)
        if (g.locks[i].pos % cap::kMaxSteps == cap::kStepsPerBar - 2) from[n++] = g.locks[i];
    for (int i = 0; i < n; ++i) app::setLock(g, from[i].pos + 1, from[i].key, from[i].value);
    seqTransport.fillLanded = app::FH_FILL;
}
constexpr int kSeqFillRuns = 3 * kSeqRuns;   // eighteen steps: past the first bar's last step
// Every lane on FOLLOWS CHORD away from home: every chord moved after the notes were written, so each of the thirty is
// given its job under another chord (app/Lens.h doJob), the dearest a stored note is to read.
void seqFillChordPrepare() {
    seqFillPrepare();
    seqProject.key = 4;
    seqProject.scale = app::kScaleMinor;
    app::Ground& g = seqProject.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) {
        g.lanes[l].pitch = (uint8_t)app::Follow::Chord;
        app::homeLane(seqProject, g, l);
        for (int i = 0; i < g.lanes[l].len; ++i)
            if (app::stepOn(app::stepAt(g, l, i))) app::setStepNotch(seqProject, g, l, i, i % cap::kLanes);
    }
    // a fourth up, of the scale's seven
    for (app::ChordSlot& c : g.prog.slots) c.degree = (uint8_t)((c.degree + 3) % 7);
}
// THIN on ten lanes of 64 steps, half of what they play
void thinAll(bool fill) {
    if (fill) seqFillPrepare();
    else seqPrepare();
    app::Ground& g = seqProject.grounds[0];
    g.bars = cap::kMaxSteps / cap::kStepsPerBar;
    for (int l = 0; l < cap::kLanes; ++l) {
        for (int i = g.lanes[l].len; i < cap::kMaxSteps; ++i)
            app::stepAt(g, l, i) = app::stepAt(g, l, i % cap::kStepsPerBar);
        g.lanes[l].len = cap::kMaxSteps;
        g.lanes[l].rests = app::kThinAll / 2;
    }
}
// Every lane rides the depot, three pairs, two trams backwards, the beat before home at 1/32 (staged: these rows go
// into the ledger with the option, docs/board_checks/ride.md)
constexpr uint8_t kYardKnobs[] = {127, 80, 127, 38};
void rideAll() {
    app::Ground& g = seqProject.grounds[0];
    g.worlds[0].type = worlds::switchyard::kDesc.id;
    g.worlds[0].quantize = 0;
    memcpy(g.worlds[0].knobs, kYardKnobs, sizeof kYardKnobs);
    for (app::LaneHead& h : g.lanes) app::setRide(h, 1);
}
// A door held a little after a step line: all ten lanes drop what it had queued and play it again in the key's own
// block (the one seq.ride.again counts)
void rideAgainPrepare() {
    seqPrepare();
    rideAll();
    while (seqTransport.gstep < cap::kStepsPerBeat) seq->process(kBlock, 0);
    for (int b = 0; b < 8; ++b) seq->process(kBlock, 0);   // 6 ms after the line
    app::LiveHit key{app::LiveHit::kHands, 0, 0, 0, 0};
    key.key = 5;
    seqTransport.live.push(key);
}
void yardPrepare() { worldPrepare(&worlds::switchyard::kDesc, kYardKnobs); }
void yardTurned() {   // SHUNT turned on every beat line, where the depot has the most to do
    if (worldTick % core::kTicksPerBeat == 0) world.knobs[0] ^= 64;
    worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels);
}

// DEMO's steps with Fireflies on A and Sandpile on B, four lanes on each through every COMBINE, B hearing a fly lane.
// seq.worlds is the mean (a world tick every ~8 blocks); seq.worlds.worst the dearest block, a share of World ticks
// (app/WorldSlots.h), never in a step's block.
app::Sequencer* worldSeq = nullptr;
void worldsPrepare() {
    static app::Project pj __attribute__((section(".sdram")));
    static app::Sequencer s(pj, seqTransport, seqSink);
    app::makeDefaultProject(pj);
    app::Ground& g = pj.grounds[0];
    g.worlds[0].type = worlds::fireflies::kDesc.id;
    memcpy(g.worlds[0].knobs, worlds::fireflies::kPreset[worlds::fireflies::kFlams].knobs, sizeof(g.worlds[0].knobs));
    g.worlds[1].type = worlds::sandpile::kDesc.id;
    memcpy(g.worlds[1].knobs, worlds::sandpile::kPreset[worlds::sandpile::kScree].knobs, sizeof(g.worlds[1].knobs));
    g.worlds[1].hear = 0;
    for (int l = 0; l < 8; ++l) {
        // the rows are of written steps; a EUCLID underneath answers AGREE more often
        g.lanes[l].under = app::SRC_STEPS;
        g.lanes[l].over = 1;
        g.lanes[l].world = (uint8_t)(l / 4);
        g.lanes[l].channel = (uint8_t)(l % 4);
        g.lanes[l].combine = (uint8_t)(l % 4);
    }
    worldSeq = &s;
    worldSeq->setSampleRate(kRate);
    seqTransport.playing = 0;
    worldSeq->process(kBlock, 0);
    seqTransport.playing = 1;
    seqTransport.playGen = seqTransport.playGen + 1;
}
constexpr int kWorldRuns = 8192;   // ~3 bars at DEMO's tempo: Sandpile (SCREE) releases every 2 bars
// stress.step: the scene through the whole instrument, its worst block, where ten notes start. The main loop's prebuild
// runs before every block, as on the board; its own cost lands in a quiet block, not the step's.
app::Transport stressTp, lateTp;
audio::Instrument* stress = nullptr;
audio::Instrument* late = nullptr;
// stress.first: the first block a fresh instrument ever renders, PLAY already down. Anything an engine builds on its
// first note lands here and nowhere else.
app::Transport firstTp;
audio::Instrument* first = nullptr;
app::SampleLib stressLib;
app::Project stressPj __attribute__((section(".sdram")));
// in the internal RAM: the heap has what .sdram leaves of the emulated board's 16 MB
int16_t stressStore[app::kFactoryFrames];
void stressScene() {
    static bool built = false;
    if (!built) {
        app::buildFactorySamples(stressLib, stressStore, app::kFactoryFrames);
        app::makeStressProject(stressPj);
        built = true;
    }
}
audio::Instrument* stressInstrument(app::Transport& tp) {   // the scene from the top on its own instrument
    stressScene();
    auto* inst = dryInstrument();
    inst->init(44100.0, stressPj, tp, stressLib);   // the board's rate
    tp.playing = 1;
    tp.playGen = 1;
    return inst;
}
void stressBlock() {
    stress->watch();
    stress->prebuild();
    stress->beginBlock();
    stress->render(outL, outR, kBlock);
}
// stress.step.late: no prebuild, every locked patch built in the interrupt: the bound when the main loop is late (a
// redraw is 52-80 ms, a 16th at 174 BPM 86 ms), so the one the governor must assume
void stressLateBlock() {
    late->beginBlock();
    late->render(outL, outR, kBlock);
}
// stress.rest: after STOP, when everything has rung out: what a block costs before any sound
void restPrepare() {
    lateTp.playing = 0;
    for (int b = 0; b < 2800; ++b) stressLateBlock();   // two seconds: everything rests
}
// stress.wires: stress.step.late with every cable at work: a MIDI clock leads it, ten lanes send their notes, THRU
// passes on a wheel that moves at every tick, and each message sent is remembered, as OUT may be cabled into IN
// (midi/Echo.h)
midi::SpscQueue<64> wiredIn;   // the firmware's own (main.cpp)
int wiredAt = 0;
void wiresPrepare() {
    lateTp.wires.set(app::Wire::ClockIn, 1);
    lateTp.wires.set(app::Wire::Thru, 1);
    late->setClockInput(true);
    late->setMidi(&wiredIn, [](const uint8_t*, int) { return true; });
    late->setSyncPins([] { return false; }, [](bool) {});
    midi::Event e;
    e.type = midi::Type::Start;
    wiredIn.push(e);
}
void wiresBlock() {
    if ((wiredAt += kBlock) >= 787) {   // a tick at 140 BPM
        wiredAt -= 787;
        midi::Event e;
        e.type = midi::Type::Clock;
        wiredIn.push(e);
        e.type = midi::Type::ControlChange;
        e.data1 = 1;
        e.data2 = (uint8_t)(wiredAt & 127);
        wiredIn.push(e);
    }
    stressLateBlock();
}
// fx.lane.*: through the lane's own host: the dry kept aside, WET, the watch for silence
uint32_t* laneLines = nullptr;
fx::lane::LaneFxPool lanePool;
fx::lane::LaneChain laneChain;
fx::FxAmp* laneAmp;
int8_t laneAmpHolder;
void laneFx(std::initializer_list<core::UnitId> effects, int model = 0, bool lite = false) {   // WET at a half
    if (!laneLines) laneLines = new uint32_t[cap::kLaneFx * (cap::kFxLineBytes / sizeof(uint32_t))];
    if (!laneAmp) {
        laneAmp = new fx::FxAmp;
        laneAmp->prepare(kRate);
    }
    laneAmpHolder = fx::lane::LaneFxPool::kFreeAmp;
    lanePool.setAmps(laneAmp, &laneAmpHolder, 1);
    lanePool.init(kRate, laneLines, cap::kLaneFx);
    laneChain.init(&lanePool);
    laneChain.shed(0, lite ? 1 : 0);
    fx::lane::Settings s = {};
    int k = 0;
    for (const core::UnitId id : effects) {
        s.rec[k].effect = id;
        fx::lane::defaults(*fx::lane::find(id), s.rec[k].v);
        s.rec[k].v[fx::lane::MODEL] = (int16_t)model;
        s.rec[k++].v[fx::lane::WET] = 500;
    }
    laneChain.set(s, {});
}
void laneFxBlock() {
    if (lanePool.place.playing) lanePool.place.beat += (float)kBlock * 2.0f / kRate;   // 120 BPM
    for (int i = 0; i < kBlock; ++i) {
        outL[i] = inL[i];
        outR[i] = inR[i];
    }
    lanePool.step();
    if (!laneChain.idle()) laneChain.process(outL, outR, kBlock, true, true);
}
// on a silent lane: past their tails, the effects sleep
void laneSilent(int blocks) {
    for (; blocks > 0; --blocks) {
        for (int i = 0; i < kBlock; ++i) outL[i] = outR[i] = 0.0f;
        lanePool.step();
        if (!laneChain.idle()) laneChain.process(outL, outR, kBlock, false, false);
    }
}
// fx.scope*: what a page that draws the sound asks of a block (fx/lane/LaneScope.h)
fx::lane::LaneScope* scope = nullptr;
void scopeSetup() {
    if (!scope) scope = new fx::lane::LaneScope;
    scope->init(kRate);
    scope->ask();
}
void scopeBlock() {
    scope->ask();
    if (!scope->running(kBlock)) return;
    for (int i = 0; i < fx::lane::LaneScope::kRings; ++i) scope->take(i, inL, inR, kBlock);
    scope->close(kBlock);
}
// fx.strip: LOW, MID, HIGH and COMP, all four off their 0 (fx/lane/LaneStrip.h)
fx::lane::LaneStrip strip;
fx::lane::LaneStrip::Law stripLaw;
void stripSetup() {
    static const int16_t v[] = {40, -30, 20, 600};
    stripLaw.prepare(kRate);
    strip.corners(stripLaw, 220, 3200);
    strip.set(v);
    strip.wake();
}
void stripBlock() {
    for (int i = 0; i < kBlock; ++i) {
        outL[i] = inL[i];
        outR[i] = inR[i];
    }
    strip.process(stripLaw, outL, outR, kBlock);
}
// fx.strip.cut: LOW CUT alone. fx.strip.wide: WIDTH alone
void stripCutSetup() {
    static const int16_t none[fx::lane::LaneStrip::kKnobs] = {}, v[fx::lane::LaneStrip::kTurns] = {200, 0, 100};
    stripSetup();
    strip.set(none);
    strip.shape(stripLaw, v);
    strip.wake();
}
void stripWideSetup() {
    static const int16_t v[fx::lane::LaneStrip::kTurns] = {20, 0, 160};
    stripCutSetup();
    strip.clear();
    strip.shape(stripLaw, v);
    strip.wake();
}
// one line after another to be cleared, 2 KB of it a block
void laneClearBlock() {
    if (!lanePool.clearing()) {
        fx::lane::Unit* u = lanePool.take(fx::lane::find(core::unit::LaneDelay));
        u->dirty = cap::kFxLineBytes;
        lanePool.give(u);
    }
    lanePool.step();
}
// fx.lane.three.moved: the same three with all four of a lane's movers on them, so each hands its values over every
// block (LaneChain::move)
uint32_t laneMoves = 0;
void laneFxMoved() {
    const float by = (float)(++laneMoves % 64) * (1.0f / 128.0f) - 0.25f;   // a saw of 64 blocks, half the travel
    laneChain.move(0, 1, by);
    laneChain.move(1, 0, by);
    laneChain.move(1, 2, by);
    laneChain.move(2, 1, by);
    laneFxBlock();
}
// stress.voices: 24 held voices, the whole pool, with the ladder at its bottom (a load source that always reads an
// overrun). This is what the governor can save a full pool to, so it must fit.
app::Transport voicesTp;
audio::Instrument* voices = nullptr;
app::Project voicesPj __attribute__((section(".sdram")));
void voicesPrepare() {
    stressScene();
    delete[] laneLines;   // every fx.lane row has run, and the emulated board's memory is nearly full
    laneLines = nullptr;
    delete scope;
    scope = nullptr;
    app::makeVoiceStressProject(voicesPj);
    voices = dryInstrument();
    voices->init(44100.0, voicesPj, voicesTp, stressLib);
    voices->setLoadSource([] { return 1.0f; });
    voicesTp.playing = 1;
    voicesTp.playGen = 1;
}
void voicesBlock() {
    voices->watch();
    voices->prebuild();
    voices->beginBlock();
    voices->render(outL, outR, kBlock);
}
// stress.kit: a kit lands (app/KitSwap.h) on the scene's step line, six lanes changing engine: the ladder, the patches
// and the settings of every sound that moved, on top of the step's own notes.
app::Transport kitTp;
audio::Instrument* kitInst = nullptr;
app::Project kitPj;   // in the internal RAM, as stressStore is: .sdram has no room left for it
app::Kit kitStaged __attribute__((section(".sdram")));
int kitBlocks = 0;
// kKitPost: the block the main loop posts it in, so it lands on the scene's dearest line, at 295. kKitDrums: the lanes
// it gives DRUM
constexpr int kKitPost = 200, kKitRuns = 300, kKitDrums = 6;
// A landing that missed its row's window must not leave an ordinary step's cost in the row: this makes it read what no
// ledger row holds.
void notInWindow() {
    for (volatile int i = 0; i < 4000000; i = i + 1) {}
}
void kitPrepare() {
    stressScene();
    app::makeStressProject(kitPj);
    kitStaged.fx = kitPj.fx;
    kitStaged.kit = 2;
    for (int l = 0; l < app::kLanes; ++l) {
        kitStaged.sounds[l] = kitPj.sounds[l];
        if (l < kKitDrums) app::makeSound(kitStaged.sounds[l], core::unit::Drum, engines::paramsOf);
    }
    kitTp.kit.staged = &kitStaged;
    delete voices;   // stress.voices has run, and the emulated board's memory is nearly full
    voices = nullptr;
    kitInst = dryInstrument();
    kitInst->init(44100.0, kitPj, kitTp, stressLib);
    kitTp.playing = 1;
    kitTp.playGen = 1;
    kitBlocks = 0;
}
void kitBlock() {
    // the first block counted. Block 0 is a fresh instrument's, which is stress.first's to say
    if (kitBlocks++ == kKitPost) {
        kitTp.kit.posted = 1;
        kitTp.landings.push(core::Landing{core::LandKind::KitSwap, core::LandGrid::Step, 0, 0, 1});
    }
    kitInst->watch();
    kitInst->prebuild();
    kitInst->beginBlock();
    kitInst->render(outL, outR, kBlock);
    if (kitBlocks == kKitPost + kKitRuns && kitTp.kit.landed == 0) notInWindow();
}
// stress.songkit: the song changes the kit on a slot's downbeat (songKitLand): the player's own sounds are put away
// first, on a table with a card on every lane's COLOUR.
app::Transport songKitTp;
audio::Instrument* songKitInst = nullptr;
app::Project songKitPj __attribute__((section(".sdram")));
app::Kit songKitStaged __attribute__((section(".sdram"))), songKitOwn __attribute__((section(".sdram")));
constexpr int kSongKitFrom = 2200, kSongKitRuns = 300;   // blocks: the second slot's downbeat is at 2363
void songKitPrepare() {
    stressScene();
    app::makeStressProject(songKitPj);
    songKitPj.grounds[0].bars = 1;
    songKitPj.rowLen = songKitPj.nRowEvents = 0;
    app::rowSlotInsert(songKitPj, 0, 0);
    app::rowSlotInsert(songKitPj, 1, 0);
    songKitPj.row[1].kit = 2;
    app::rowEventAdd(songKitPj, 0, 0,
                     core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, app::cardId("D07")});
    songKitStaged.fx = songKitPj.fx;
    songKitStaged.kit = 1;
    for (int l = 0; l < app::kLanes; ++l) {
        songKitStaged.sounds[l] = songKitPj.sounds[l];
        if (l < kKitDrums) app::makeSound(songKitStaged.sounds[l], core::unit::Drum, engines::paramsOf);
    }
    songKitTp.kit.staged = &songKitStaged;
    songKitTp.songKit.home = &songKitOwn;
    songKitTp.songKit.ready = 2;
    songKitInst = dryInstrument();
    songKitInst->init(44100.0, songKitPj, songKitTp, stressLib);
    songKitTp.startRow = 0;
    songKitTp.songPlaying = 1;
    songKitTp.playing = 1;
    songKitTp.playGen = 1;
}
void songKitBlock() {
    songKitInst->watch();
    songKitInst->prebuild();
    songKitInst->beginBlock();
    songKitInst->render(outL, outR, kBlock);
}
// stress.song: another song comes in on a downbeat (app/SongSwap.h, Sequencer::songLand): six lanes change engine as in
// stress.kit, Ground, sounds and effects change places, and the new row has a change on its first step. The song that
// comes has no slices, loops or phrases in use: song.land.most is what those add at the very most.
app::Transport songTp;
audio::Instrument* songInst = nullptr;
// those rows have run: the emulated board has no room for two more songs
app::Project &songPj = songKitPj, &songNext = kitPj;
int songBlocks = 0;
void songPrepare() {
    stressScene();
    app::makeStressProject(songPj);
    app::makeStressProject(songNext);
    for (app::Project* p : {&songPj, &songNext}) {
        p->grounds[0].bars = 1;
        p->rowLen = p->nRowEvents = 0;
    }
    for (int l = 0; l < kKitDrums; ++l) app::makeSound(songNext.sounds[l], core::unit::Drum, engines::paramsOf);
    app::rowSlotInsert(songNext, 0, 0);
    app::rowSlotInsert(songNext, 1, 0);
    app::rowEventAdd(songNext, 0, 0,
                     core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, app::cardId("D07")});
    songTp.song.other = &songNext;
    delete songKitInst;   // every row before this one has run, and the emulated board's memory is nearly full
    songKitInst = nullptr;
    delete kitInst;
    kitInst = nullptr;
    songInst = dryInstrument();
    songInst->init(44100.0, songPj, songTp, stressLib);
    songTp.playing = 1;
    songTp.playGen = 1;
    songBlocks = 0;
}
void songBlock() {
    // before the bar's last step is played at block 2215, where the turn is taken: it lands on the downbeat at 2363
    if (songBlocks++ == kSongKitFrom + 2) {
        songTp.song.ground = 0;
        songTp.song.row = 1;
        songTp.song.need = app::songswap::needs(songPj, songNext, 0);
        songTp.song.posted = (uint8_t)(songTp.song.posted + 1);
        songTp.rowNext = app::RowNext::Loop;
        songTp.rowNextAt = (uint8_t)app::kGrounds;
    }
    songInst->watch();
    songInst->prebuild();
    songInst->beginBlock();
    songInst->render(outL, outR, kBlock);
    if (songBlocks == kSongKitFrom + kSongKitRuns && !(songTp.song.landed == songTp.song.posted && songTp.songPlaying))
        notInWindow();
}
// stress.card: a song of one-bar slots when a card that closes every lane's filter (Deep Water) lands on a downbeat:
// every lane's cost, the ladder and every filter in one block. The window holds the landing, not the bars before it.
app::Transport cardTp;
audio::Instrument* cardInst = nullptr;
app::Project cardPj __attribute__((section(".sdram")));
constexpr int kCardSlots = 3, kCardFrom = 2200, kCardRuns = 300;   // blocks: the second slot's downbeat is at 2363
void cardScene(uint16_t id) {
    cardPj.grounds[0].bars = 1;
    cardPj.rowLen = 0;
    cardPj.nRowEvents = 0;
    cardPj.rowLoop = false;
    for (int i = 0; i < kCardSlots; ++i) app::rowSlotInsert(cardPj, i, 0);
    app::rowEventAdd(cardPj, 1, 0, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id});
    delete cardInst;   // stress.card's, when this is stress.replay: the emulated board has no room for one more
    cardInst = dryInstrument();
    cardInst->init(44100.0, cardPj, cardTp, stressLib);
    cardTp.startRow = 0;
    cardTp.songPlaying = 1;
    cardTp.playing = 1;
    cardTp.playGen = 1;
}
void cardPrepare() {
    stressScene();
    app::makeStressProject(cardPj);
    cardScene(app::cardId("D07"));
}
// stress.replay: a card makes every lane repeat its last bar: the landing, and the steps read from the hit ring after
// it.
void replayPrepare() {
    stressScene();
    app::makeStressProject(cardPj);
    app::MintedCard& m = cardPj.minted[0];
    m.id = app::kMintBase;
    m.slot = (uint8_t)app::CardSlot::When;
    m.nFx = 1;
    m.fx[0] = app::MintFx{(uint8_t)app::CardDo::Replay, (uint8_t)app::CardTarget::All, 0, 0, 1, 0};
    cardScene(app::kMintBase);
}
void cardBlock() {
    cardInst->watch();
    cardInst->prebuild();
    cardInst->beginBlock();
    cardInst->render(outL, outR, kBlock);
}
// stress.knobs: a song that glides as many knobs as it can hold (app/SongKnobs.h) the whole way. The moves are spread
// over the step's blocks.
app::Transport knobsTp;
audio::Instrument* knobsInst = nullptr;
app::Project knobsPj __attribute__((section(".sdram")));
void knobsPrepare() {
    stressScene();
    app::makeStressProject(knobsPj);
    knobsPj.rowLen = 0;
    knobsPj.nRowEvents = 0;
    knobsPj.rowLoop = true;
    knobsPj.moves.n = 0;
    app::rowSlotInsert(knobsPj, 0, 0);
    const int end = (int)app::rowSlotSteps(knobsPj, 0) - 1;
    int n = 0;
    const auto glides = [&](const app::SongKnob& k) {
        const app::KnobRange r = app::knobRange(k, engines::paramsOf);
        if (!r.known || r.jumps || n == cap::kSongKnobs || !app::knobSpot(knobsPj, k, 0).at) return;
        app::moveSet(knobsPj.moves, app::moveOf(0, 0, k, r.lo));
        app::moveSet(knobsPj.moves, app::moveOf(0, (uint32_t)end, k, r.hi));
        ++n;
    };
    using app::MoveKind;
    for (int l = 0; l < cap::kLanes; ++l)
        glides({core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)l});
    // an engine's first knobs
    for (int i = 0; i < 4; ++i)
        for (int l = 0; l < cap::kLanes; ++l)
            glides({knobsPj.sounds[l].engine, MoveKind::Sound, (uint8_t)i, (uint8_t)l});
    delete cardInst;   // stress.replay has run: there is not room for one more beside it
    cardInst = nullptr;
    knobsInst = dryInstrument();
    knobsInst->init(44100.0, knobsPj, knobsTp, stressLib);
    knobsTp.startRow = 0;
    knobsTp.songPlaying = 1;
    knobsTp.playing = 1;
    knobsTp.playGen = knobsTp.playGen + 1;
}
void knobsBlock() {
    knobsInst->watch();
    knobsInst->prebuild();
    knobsInst->beginBlock();
    knobsInst->render(outL, outR, kBlock);
}
// stress.pedal: the same song, round its end and in again, while a MORPH pedal (app/Learned.h) sweeps as many knobs as
// a TEMP hold can turn, on all six engine lanes, a pass of the main loop every 11 blocks. No load source: with one the
// governor's answer to a small change is a jump.
HostServices pedalEngine;
app::MorphHold pedal;
int pedalAt = 0, pedalBlocks = 0;
void pedalPrepare() {
    app::TempLog& log = knobsTp.temp;
    int n = 0;
    for (int i = 4; i < cap::kSoundParams; ++i)   // past the knobs the song has
        for (int l = 0; l < cap::kLanes && n < cap::kTempEdits; ++l) {
            app::LearnedSpot s;
            if (!app::knobSpot(knobsPj, 0,
                               app::KnobRef{app::KnobRef::Value, (uint8_t)l, (uint8_t)i, knobsPj.sounds[l].engine}, s))
                continue;
            app::TempEdit e{(uint32_t)((uint8_t*)s.at - (uint8_t*)&knobsPj), 0, (uint8_t)s.wide, 0};
            e.home = (int16_t)app::tempGet(knobsPj, e);
            const int far = (s.hi - s.lo) / 4;
            e.put = (int16_t)(e.home > (s.lo + s.hi) / 2 ? s.lo + far : s.hi - far);
            app::tempPut(knobsPj, e, e.put);
            log.e[n++] = e;
        }
    log.n = (uint8_t)n;
    log.held = 1;
    pedal.take(knobsPj, 0, log);
    log.pedal = 1;
}
void pedalBlock() {
    if (++pedalBlocks % 11 == 0) {   // about 8 ms
        pedalAt = (pedalAt + 3) % (2 * app::kCcTop);
        pedal.sweep(knobsPj, 0, knobsTp.temp, pedalEngine, pedalAt < app::kCcTop ? pedalAt : 2 * app::kCcTop - pedalAt);
    }
    knobsBlock();
}
constexpr int kPedalRuns = 2400;   // a bar at 140 BPM: the song is one long, so it goes round once
// hold.longest: the longest the panel keeps the audio interrupt out (app::AudioHold is PRIMASK on the board), in the
// biggest song there can be: a kit that changes every lane's engine lands, the panel clears the locks it left, and UNDO
// takes it all back: while the song plays, stopped, and under a slot's kit.
struct HoldClock : HostServices {
    int depth = 0;
    uint32_t from = 0, longest = 0;
    static uint32_t ticks() { return *(volatile uint32_t*)0xE000E018; }   // kSystCvr, below
    void holdAudio(bool hold) override {
        if (hold) {
            if (depth++ == 0) from = ticks();
            return;
        }
        if (--depth) return;
        const uint32_t took = (from - ticks()) & 0xFFFFFF;
        if (took > longest) longest = took;
    }
};
// stress.retune: every synth lane on MODAL, the dearest engine to compile, and every lane's knobs moved in one block, a
// few blocks before a step. The governor reads the scene's own last block, as on the board: notes that land with the
// change must wait for it to be paid.
app::Transport retuneTp;
audio::Instrument* retuned = nullptr;
int retuneAt = 0;
float retuneLoad = 0.0f;
// the interrupt's part alone: with every lane moved, prebuild (the main loop's) is a quarter of a block of its own
uint32_t retuneTook = 0;
uint32_t retuneSeed = 1;
int retuneDraw(const core::ParamDef& k, uint32_t& seed = retuneSeed) {
    seed = seed * 1664525u + 1013904223u;
    return k.lo + (int)((seed >> 8) % (uint32_t)(k.hi - k.lo + 1));
}
void retunePrepare() {
    delete knobsInst;   // as knobsPrepare: no room for one more beside it
    knobsInst = nullptr;
    stressScene();
    app::makeStressProject(knobsPj);
    for (app::Sound& so : knobsPj.sounds)
        if (so.engine != core::unit::Sampler) app::makeSound(so, core::unit::Modal, engines::paramsOf);
    retuned = dryInstrument();
    retuned->init(44100.0, knobsPj, retuneTp, stressLib);
    retuned->setLoadSource([] { return retuneLoad; });
    retuneTp.playing = 1;
    retuneTp.playGen = 1;
}
void retuneBlock() {
    if (++retuneAt % 37 == 0)   // often, and a block or two before a step line
        for (app::Sound& so : knobsPj.sounds)
            if (so.engine == core::unit::Modal)
                for (int p = 0; p < engines::modal::kDesc.nParams; ++p) {
                    static uint32_t ampSeed = 1;   // its own: the rest is drawn as it was before AMP
                    so.params[p] = (int16_t)retuneDraw(engines::modal::kDesc.params[p],
                                                       p < engines::modal::ATTACK ? retuneSeed : ampSeed);
                }
    retuned->watch();
    retuned->prebuild();
    const uint32_t from = HoldClock::ticks();
    retuned->beginBlock();
    retuned->render(outL, outR, kBlock);
    // a block in instructions (1.95 cycles each at 520 MHz) and SysTicks an instruction (shift 6), read 1% high: at the
    // true figure one of the governor's decisions hangs on a load change of 0.2%, and the count jumps 5% between two
    // values with it. This is the dearer one
    constexpr float kBlockTicks = 193300.0f * 1.6f * 0.99f;
    retuneTook = (from - HoldClock::ticks()) & 0xFFFFFF;
    retuneLoad = (float)retuneTook / kBlockTicks;
}
// stress.mix: an amp, the chorus, the reverb and COMP on over the scene, all asleep before PLAY, so all of it wakes in
// one block. With the board's two clocks: the load of the block before, and the cycle counter by which a block's note
// starts leave room for the effects they wake.
audio::Instrument* mixed = nullptr;
app::Transport mixTp;
float mixLoad = 0.0f;
uint32_t mixTook = 0;
uint32_t boardCycles() {
    static uint64_t ticks = 0;
    static uint32_t was = 0;
    const uint32_t now = 0xFFFFFF - HoldClock::ticks();
    ticks += (now - was) & 0xFFFFFF;
    was = now;
    return (uint32_t)(ticks * 39 / 32);   // 0.625 instructions a tick, 1.95 cycles each
}
void mixBlock() {
    const uint32_t from = HoldClock::ticks();
    mixed->beginBlock();
    mixed->render(outL, outR, kBlock);
    mixTook = (from - HoldClock::ticks()) & 0xFFFFFF;
    mixLoad = (float)mixTook / (193300.0f * 1.6f);
}
// stress.movers: the same mix with four movers on every lane, the most there can be; the governor hears their cost
// through the load. stress.mix.movers: the mix's own four instead, on the dearest it has: the filter, and the three
// bands of the EQ, which are flat without them.
void mixPrepareWith(bool movers, bool gold = false) {
    delete mixed;
    stressScene();
    app::makeStressProject(cardPj);   // the card rows below make it again
    if (movers)
        for (int l = 0; l < app::kLanes; ++l)
            for (int i = 0; i < cap::kMovers; ++i) {
                constexpr uint8_t kTo[cap::kMovers] = {app::MTGT_FILTER, app::MTGT_SEND_B, app::MTGT_PAN,
                                                       app::MTGT_PITCH};
                app::Mover& m = cardPj.sounds[l].movers[i];
                m = app::moverOn(app::moverWave((audio::Wave)((l + i) % audio::kWaves)), kTo[i], 500);
                m.rate = (int16_t)(i & 1 ? -300 - 40 * l : core::kTicksPerBar >> i);   // some by the bar, some in Hz
            }
    for (int i = 0; i < cap::kMovers; ++i) {
        constexpr uint8_t kTo[cap::kMovers] = {app::MIX_FILTER, app::MIX_LOW, app::MIX_MID, app::MIX_HIGH};
        cardPj.mixMovers[i] = gold ? app::moverOn(app::moverWave((audio::Wave)i), kTo[i], 700) : app::Mover{};
        cardPj.mixMovers[i].rate = (int16_t)(core::kTicksPerBar >> i);
    }
    mixed = dryInstrument();
    mixed->init(44100.0, cardPj, mixTp, stressLib);
    cardPj.fx.comp[0] = 1;
    cardPj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(cardPj, p, 0, 40);
    cardPj.fx.amp[0][0] = 2;   // CRUNCH
    cardPj.fx.amp[0][1] = 50;
    mixTp.playing = 0;
    mixed->setCycleCounter(boardCycles);
    mixed->setLoadSource([] { return mixLoad; });
    for (int b = 0; b < 1400; ++b) mixBlock();   // a second: everything rests
    mixTp.playGen = mixTp.playGen + 1;
    mixTp.playing = 1;
}
void mixPrepare() { mixPrepareWith(false); }
void freeStress() {   // the emulated board's memory is full: the rows that come after these need the room
    delete mixed;
    mixed = nullptr;
    delete retuned;
    retuned = nullptr;
}
// engine.compile: the dearest compile() of any engine over random sounds: it runs in the audio interrupt for every lane
// that changes in a block. engine.compile.dear: of those marked kDearCompile, which take turns, a lane a block. An
// engine over the first must get cheaper or take the mark.
uint32_t compileWorst = 0;
void compileRun(bool dear) {
    alignas(16) static uint8_t patch[cap::kPatchBytes];
    compileWorst = 0;
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc& d = *engines::at(e);
        if (((d.flags & engines::kDearCompile) != 0) != dear) continue;
        retuneSeed = 1;
        for (int i = 0; i < 200; ++i) {   // enough to meet the dearest settings within a few per cent
            int16_t v[cap::kSoundParams] = {};
            for (int p = 0; p < d.nParams; ++p) v[p] = (int16_t)retuneDraw(d.params[p]);
            const uint32_t from = HoldClock::ticks();
            d.compile(v, {kRate, nullptr, nullptr, nullptr}, patch);
            const uint32_t took = (from - HoldClock::ticks()) & 0xFFFFFF;
            if (took > compileWorst) compileWorst = took;
        }
    }
}
struct Deaf : app::NoteSink {
    int32_t noteOn(const app::NoteStart&, int) override { return -1; }
    void noteOff(int, int32_t, int) override {}
};
alignas(16) uint8_t holdUiAt[sizeof(app::Ui)] __attribute__((section(".sdram")));
app::Project holdPj __attribute__((section(".sdram")));
app::Kit holdKit __attribute__((section(".sdram"))), holdStaged __attribute__((section(".sdram")));
app::Transport holdTp;
Deaf deaf;
HoldClock* holds = nullptr;
app::Ui* holdUi = nullptr;
app::Sequencer* holdSeq = nullptr;
uint32_t holdLongest = 0;
void holdFor(int blocks) {
    for (int b = 0; b < blocks; ++b) {
        holdSeq->process(kBlock, holds->now);
        if (b % 11 == 10) {
            holds->now += 8;
            holdUi->tick();
        }   // about 8 ms
    }
}
void holdPrepare() {
    // their rows have run, and the emulated board's memory is nearly full
    for (audio::Instrument** done : {&knobsInst, &songInst, &first, &late, &stress, &mixed}) {
        delete *done;
        *done = nullptr;
    }
    stressScene();
    app::makeDemo(holdPj);
    for (int g = 0; g < app::kGrounds; ++g) {
        if (g) holdPj.grounds[g] = holdPj.grounds[0];
        app::Ground& to = holdPj.grounds[g];
        for (int k = 0; to.nLocks < cap::kGroundLocks; ++k)
            for (int s = 0; s < cap::kMaxSteps; ++s)
                for (int l = 0; l < app::kLanes && to.nLocks < cap::kGroundLocks; ++l)
                    app::setLock(to, app::stepPos(l, s), (uint8_t)k, 1);
    }
    app::kitOf(holdPj, "K", holdKit);
    for (int l = 0; l < app::kLanes; ++l)
        app::makeSound(holdKit.sounds[l],
                       holdPj.sounds[l].engine == core::unit::Drum ? core::unit::Metal : core::unit::Drum,
                       engines::paramsOf);
    holds = new HoldClock;
    holds->lib = &stressLib;
    holdSeq = new app::Sequencer(holdPj, holdTp, deaf);
    holdSeq->setSampleRate(44100.0);
    holdTp.kit.staged = &holdStaged;
    holdUi = new (holdUiAt) app::Ui(holdPj, holdTp, stressLib, *holds);
    holdUi->startedOn({(int16_t)app::kNoSlot, false});
}
// UNDO of a kit on the player's own sounds while the song plays on its slot's kit, with a card down that adds to a
// sound. Leaves the song's page on.
uint32_t holdUnderKit() {
    static app::Kit home __attribute__((section(".sdram")));
    const auto tap = [](app::Key k) {
        holdUi->keyDown(k);
        holdUi->keyUp(k);
    };
    holdTp.songKit.home = &home;
    app::rowSlotInsert(holdPj, 0, 0);
    holdPj.row[0].kit = 1;
    holdPj.rowLoop = true;
    holdUi->keyDown(app::Key::Shift);
    tap(app::Key::Lane);
    holdUi->keyUp(app::Key::Shift);
    const uint32_t bare = app::projectMark(holdPj);
    const app::CardCtx on{holdTp.pat, 0, nullptr};
    holdTp.cards.land(holdPj, app::cardId("M02"), on);
    holdUi->undoing().start();
    const uint32_t was = app::projectMark(holdPj);
    holds->now += 5000;
    holdUi->undoing().begin(holds->now);
    holdUi->undoing().name("KIT", true);
    holdUi->undoing().lands("KIT", true);
    app::postKitSwap(holdPj, holdTp, *holds, holdKit, core::LandGrid::Step);
    holdFor(200);
    app::kitOf(holdPj, "S", holdStaged);   // the slot's kit, staged by hand
    holdTp.songKit.ready = holdPj.row[0].kit;
    tap(app::Key::Play);
    holdFor(400);
    bool ok = holdTp.songKit.on && app::projectMark(holdPj) != was;
    holds->longest = 0;
    for (int i = 0; i < 3 && home.sounds[0].engine == holdKit.sounds[0].engine; ++i) {
        tap(app::Key::SongK);
        holdFor(200);
    }
    ok = ok && holdTp.songKit.on;
    const uint32_t longest = holds->longest;
    tap(app::Key::Stop);
    app::songKitHome(holdPj, holdTp);
    ok = ok && was != bare && app::projectMark(holdPj) == was;
    holdTp.cards.lift(holdPj, app::CardSlot::Where, on);
    ok = ok && app::projectMark(holdPj) == bare;
    holdPj.row[0].kit = 0;
    holdTp.songKit.home = nullptr;
    return ok ? longest : 0xFFFFFF;
}
void holdRun() {
    const uint32_t was = app::projectMark(holdPj);
    bool back = true;
    uint32_t longest = 0;
    for (const app::Key first : {app::Key::Play, app::Key::Stop}) {
        holdUi->keyDown(first);
        holdUi->keyUp(first);
        holdFor(400);
        holdUi->keyDown(app::Key::Info);   // a press opens the gesture, as OK on the kit's row does
        holdUi->keyUp(app::Key::Info);
        holdUi->undoing().name("KIT", true);
        holdUi->undoing().lands("KIT", true);
        holds->longest = 0;
        const app::KitPost at = app::postKitSwap(holdPj, holdTp, *holds, holdKit, core::LandGrid::Step);
        holdFor(700);
        back = back && at == (first == app::Key::Play ? app::KitPost::Posted : app::KitPost::Landed) &&
            app::projectMark(holdPj) != was;
        bool undone = false;
        // what the panel cleared after the landing can be a gesture of its own
        for (int i = 0; i < 3 && !undone; ++i) {
            holdUi->keyDown(app::Key::SongK);
            holdUi->keyUp(app::Key::SongK);
            holdFor(200);
            undone = app::projectMark(holdPj) == was;
        }
        back = back && undone;
        if (holds->longest > longest) longest = holds->longest;
    }
    const uint32_t underKit = holdUnderKit();
    if (underKit > longest) longest = underKit;
    holdLongest = back ? longest : 0xFFFFFF;   // a run that did not take it back measured something else
}
// hold.pedal: the same for MORPH's pedal, which has all the values TEMP can hold and moves them every pass of the main
// loop. Every block the audio waits for the panel can come late, however light it is.
void holdPedalPrepare() {
    const auto tap = [](app::Key k) {
        holdUi->keyDown(k);
        holdUi->keyUp(k);
    };
    if (holdTp.playing) tap(app::Key::Stop);
    tap(app::Key::Play);
    tap(app::Key::Flt2);
    holdUi->keyDown(app::Key::StepK);
    for (int k = 0; k < cap::kPageKnobs; ++k)
        for (int l = 0; l < app::kLanes && holdTp.temp.n < cap::kTempEdits; ++l) {
            holdUi->layerDown(l);
            holdUi->layerUp(l);
            for (int n = 0; n < 12; ++n) holdUi->turn(k, k % 2 ? 1 : -1);   // far enough that each value moves
        }
    holdUi->keyUp(app::Key::StepK);
    holdFor(11);   // one pass of the panel
}
void holdPedalRun() {
    const bool all = holdTp.temp.n == cap::kTempEdits && holdTp.songPlaying;
    holds->longest = 0;
    for (int cc = 4; cc < app::kCcTop; cc += 3) {   // the pedal's steps
        holdUi->pedalTo(cc);
        holdUi->midiKnobs();
        holdFor(11);
    }
    // a hold that is not there measured something else
    holdLongest = all && holdTp.temp.pedal ? holds->longest : 0xFFFFFF;
}
// pass.pedal: the main loop's work for the panel in one pass while that pedal moves, the picture apart (on the board
// eight or so of these to a picture). pass.list: working out the picture of PRISM's filter page, before a pixel of it
// is drawn.
uint32_t passLongest = 0;
void passPedalRun() {
    passLongest = 0;
    for (int cc = 4; cc < app::kCcTop; cc += 3) {   // the pedal's steps
        holds->now += 8;   // about 8 ms
        holdUi->pedalTo(cc);
        const uint32_t from = HoldClock::ticks();
        holdUi->midiKnobs();
        holdUi->tick();
        const uint32_t took = (from - HoldClock::ticks()) & 0xFFFFFF;
        if (took > passLongest) passLongest = took;
    }
    if (!holdTp.temp.pedal) passLongest = 0xFFFFFF;   // a pass without the hold measured something else
}
void passListRun() {
    alignas(8) static uint8_t arena[gfx::kFrameArenaBytes] __attribute__((section(".sdram")));
    gfx::Canvas cv(arena, sizeof arena);
    int prism = 0;
    while (prism < app::kLanes - 1 && holdPj.sounds[prism].engine != core::unit::Prism) ++prism;
    holdUi->keyDown(app::Key::Shift);   // nine dots and the lane's key: the lane on screen, and no note
    holdUi->layerDown(prism);
    holdUi->layerUp(prism);
    holdUi->keyUp(app::Key::Shift);
    holdUi->settle();
    gfx::drawScreen(cv, *holdUi);   // tables made once
    holdUi->pedalTo(64);
    holdUi->midiKnobs();
    const uint32_t from = HoldClock::ticks();
    gfx::drawScreen(cv, *holdUi);
    passLongest = (from - HoldClock::ticks()) & 0xFFFFFF;
}
// pass.home: the same for HOME, which draws every step of ten lanes, its Grounds full of locks.
void passHomeRun() {
    alignas(8) static uint8_t arena[gfx::kFrameArenaBytes] __attribute__((section(".sdram")));
    gfx::Canvas cv(arena, sizeof arena);
    holdUi->keyDown(app::Key::Lane);
    holdUi->keyUp(app::Key::Lane);
    holdUi->settle();
    gfx::drawScreen(cv, *holdUi);
    const uint32_t from = HoldClock::ticks();
    gfx::drawScreen(cv, *holdUi);
    // another page measured something else
    passLongest = holdUi->mode() == app::Mode::Play ? (from - HoldClock::ticks()) & 0xFFFFFF : 0xFFFFFF;
}
// pass.tune: the scale on LIVE's page works out one low note, which takes it the longest (at most 30 times a second)
void passTuneRun() {
    static audio::Strip strip;
    static gfx::Tuner tuner;
    constexpr uint32_t kFrames = sizeof grainAudio / sizeof grainAudio[0];
    strip.lend(grainAudio, kFrames);
    float x[kBlock], t = 0.0f;
    passLongest = 0;
    for (uint32_t ms = 1000; ms < 1400; ms += 40) {
        for (int at = 0; at < 1764; at += kBlock) {
            for (float& f : x) f = 0.5f * t - 0.25f, t += 41.2f / 44100.0f, t -= t >= 1.0f ? 1.0f : 0.0f;
            strip.block(x, kBlock, {}, 0);
        }
        const uint32_t from = HoldClock::ticks();
        tuner.look(&strip, ms);
        const uint32_t took = (from - HoldClock::ticks()) & 0xFFFFFF;
        if (took > passLongest) passLongest = took;
    }
    if (!tuner.steady() || tuner.note() != 28) passLongest = 0xFFFFFF;   // it measured something else
}
constexpr int kStressRuns = 600;   // four steps at 140 BPM, two of them locked

// The sampler (audio/Sampler.h) on hits from the scene's sampled lanes (6-9), at the board's rate. sampler.voice and
// sampler.grit: one hit re-struck every 128 blocks (93 ms, a 16th at 160 BPM), so the cutoff sweep (120 ms) never
// settles; the old hit's 6 ms fade overlaps the new one for 8 blocks in 128. sampler.fine: a fifth up, where a hit is
// read twice a sample.
audio::Sampler sampler;
audio::SampleHit samplerHit;
int samplerBlock = 0;
void samplerPrepare(bool grit, int semis = 2) {
    stressScene();
    sampler.init(44100.0);
    // two semitones up: pitched, read once a sample
    audio::makeHit(audio::sounds::samplerPages(stressPj, 0, 6), nullptr, 0, semis, 100, stressLib, 44100.0, samplerHit);
    samplerHit.mode = 1;   // gated, so the hit lasts past its sample's one-shot length
    // filtered: LP sweeping down, HP, drive
    samplerHit.cutoff = 1200;
    samplerHit.peak = 9000;
    samplerHit.q = 2.0f;
    samplerHit.hpf = 60;
    samplerHit.drive = 0.3f;
    if (grit) {   // bits and rate down, companding, the clip, the pitch wandering both ways
        samplerHit.bits = 8;
        samplerHit.srHz = 11025;
        samplerHit.compand = 0.5f;
        samplerHit.clip = 0.4f;
        samplerHit.drift = 0.3f;
        samplerHit.wow = 0.3f;
    }
    samplerBlock = 0;
}
void samplerRun() {
    if (samplerBlock++ % 128 == 0) sampler.start(samplerHit, 1, 0);
    sampler.render(outL, outR, kBlock);
}
// sampler.noteon: makeHit with a locked DECAY, and start, for the four sampled lanes, as a step that strikes them all
// does in the interrupt
void samplerNoteOnPrepare() {
    stressScene();
    sampler.init(44100.0);
}
void samplerNoteOn() {
    for (int j = 0; j < 4; ++j) {
        const app::Lock decay{(uint8_t)(app::lanePageIndex(app::PG_SAMP) * app::kParamsPerPage + 1), 0,
                              (int16_t)(20 + j * 8)};
        audio::SampleHit h;
        if (audio::makeHit(audio::sounds::samplerPages(stressPj, 0, 6 + j), &decay, 1, 0, 100, stressLib, 44100.0, h,
                           stressPj.key))
            sampler.start(h, 4, 0);
    }
}

// screen.page: a page opening, all 27 strips drawn once (gfx::Canvas::raster, what Lcd::resume runs in the main loop)
uint16_t pageStrip[gfx::kWidth * 20];
uint8_t pageArt[320 * 180 / 2];
gfx::Backdrop pageGround;
gfx::Canvas* page = nullptr;
void pagePrepare() {
    freeStress();   // stress.retune's has run; the page and the rows after it need the room
    static uint8_t arena[32 * 1024];
    static gfx::Canvas c(arena, sizeof arena);
    uint32_t n = 1;
    for (uint8_t& p : pageArt) {
        n = n * 1664525u + 1013904223u;
        p = (uint8_t)(n >> 24);
    }
    pageArt[0] = 0x21;
    pageArt[1] = 0x43;   // the figure's key colours: 1 is see-through
    pageGround.px = pageArt;
    pageGround.w = 320;
    pageGround.h = 180;
    pageGround.art = 3;
    for (int i = 0; i < gfx::kBackdropColours; ++i) pageGround.pal[i] = (uint16_t)(i * 0x1082);
    page = &c;
    c.begin(pageGround);
    static int16_t ys[gfx::kWidth], to[gfx::kWidth];
    static uint8_t pick[gfx::kWidth];
    for (int i = 0; i < gfx::kWidth; ++i) {
        ys[i] = (int16_t)(200 + (i * 7 % 64));
        to[i] = (int16_t)(ys[i] + 40);
        pick[i] = (uint8_t)(i >> 5 & 1);
    }
    c.curve(0, ys, gfx::kWidth, 3, 0xffffff, 420, 0x3060a0, 120);
    c.columns(0, ys, to, pick, gfx::kWidth / 3, 0xd08040, 0x8040d0, 3);
    c.figure(600, 250, 60, 40, pageGround, 0, 1, 0x4080c0, 0xc0e0ff, 0, 128);
    for (int k = 0; k < 8; ++k) {
        const int x = 52 + k % 4 * 233, y = k < 4 ? 6 : 484;
        c.fill(x + 2, y + 3, 156, 50, 0x000000, 70, 12);
        c.fill(x, y, 156, 50, 0x202830, 200, 12);
        c.stroke(x, y, 156, 50, 1, 0xffffff, false, 40, 12);
    }
    for (int i = 0; i < 40; ++i)
        c.text(gfx::fonts::kDisplay600_16, 20 + i % 4 * 230, 80 + i / 4 * 36, "CUTOFF 1200 HZ", 0xe0e8f0);
}
uint32_t pageTook = 0;   // a strip at a time: the whole page is longer than SysTick's 24 bits
void pageBlock() {
    pageTook = page->overflowed() ? 0xFFFFFF : 0;
    for (int y = 0; y < gfx::kHeight; y += 20) {
        const uint32_t from = HoldClock::ticks();
        page->raster(pageStrip, y, 20);
        pageTook += (from - HoldClock::ticks()) & 0xFFFFFF;
    }
}

// song.land*: a song changed on the bar (app/SongSwap.h), the interrupt's half alone, to add to the step it falls on.
// Plain: no slices, loops or phrases in use (songswap::needs). Most: every slice map, loop fit and phrase in use and a
// full song row, all on the line: what a card in the row's first slot asks for. Ground: no such card, the most a Ground
// can play (a phrase a lane). An exchange costs the same each way, so every run is the same work.
app::SongNeed landNeed;
app::Project &landA = songKitPj, &landB = kitPj;   // stress.kit and stress.songkit have run: no room for two more songs
void landPrepare(bool most) {
    app::makeStressProject(landA);
    app::makeStressProject(landB);
    for (app::Project* p : {&landA, &landB}) {
        p->nRowEvents = most ? cap::kRowEvents : 0;
        for (auto& x : p->slices) x.sample = most ? 0 : -1;
        for (auto& x : p->loops) x.sample = most ? 0 : -1;
        for (auto& x : p->phrases) x.id = most ? 1 : 0;
    }
    landNeed = app::songswap::needs(landA, landB, 0);
    if (most) landNeed.phrases = (1u << cap::kLanes) - 1;
}
// mover.waves: four on each of ten lanes, all seven waves among them, WITH SONG on the even movers and runs from a note
// on the odd ones.
constexpr int kMovers = 40;
audio::WaveSet moverSet[kMovers];
audio::WaveRun moverRun[kMovers];
float moverOut[kMovers];
uint32_t moverBlock = 0;
void moversPrepare() {
    for (int i = 0; i < kMovers; ++i) {
        audio::WaveSet& s = moverSet[i];
        s = audio::WaveSet();
        s.wave = (audio::Wave)(i % audio::kWaves);
        s.start = i & 1 ? audio::WaveStart::EachNote : audio::WaveStart::WithSong;
        s.cycleTicks = i % 4 < 2 ? 12u << (i % 6) : 0u;   // beats, or 5.5 Hz
        s.hz = 5.5f;
        s.skew = 0.3f;
        s.fadeSec = 0.5f;
        moverRun[i].begin(s, 0);
    }
    moverBlock = 0;
}
void moversRun() {
    const uint32_t sample = moverBlock++ * kBlock;
    const float ticks = (float)sample * (192.0f / kRate);   // 120 BPM
    const core::Tick t = (core::Tick)ticks;
    for (int i = 0; i < kMovers; ++i) {
        const audio::WaveSet& s = moverSet[i];
        float w;
        if (i & 1) {
            moverRun[i].advance(s, kBlock / kRate, 192.0f);
            w = audio::waveAt(s, moverRun[i].place(), (uint32_t)i) * moverRun[i].up;
        } else {
            w = audio::waveAt(s, audio::songPlace(s, t, ticks - (float)t, sample, 1.0f / kRate), (uint32_t)i);
        }
        moverOut[i] += (w - moverOut[i]) * 0.3f;
    }
}
// mover.lanes: the same forty as a song plays them (audio/Movers.h): two waves, a World and VEL on four targets, a hit
// on every lane every eighth block. mover.glide: every one in the glide after a click of its RATE, the dearest a block
// of movers gets. mover.hits: all forty on other lanes' hits.
audio::MoverHost moverHost;
audio::MoverSum moverSum;
audio::MoverHost::Block moverIn;
app::Mover moverLane[app::kLanes][cap::kMovers];
void moverLanesPrepare() {
    moverHost.reset();
    moverIn = {};
    moverIn.invRate = 1.0f / kRate;
    moverIn.seconds = (float)kBlock / kRate;
    moverIn.ticksPerSecond = 192.0f;
    for (int l = 0; l < app::kLanes; ++l)
        for (int i = 0; i < cap::kMovers; ++i) {
            app::Mover& m = moverLane[l][i];
            m = app::Mover{};
            m.source = i < 2 ? app::moverWave((audio::Wave)((l + i * 3) % audio::kWaves))
                : i == 2     ? (uint8_t)app::MSRC_WORLD
                             : (uint8_t)app::MSRC_VEL;
            m.target = i == 0 ? (uint8_t)0
                : i == 1      ? (uint8_t)app::MTGT_PITCH
                : i == 2      ? (uint8_t)app::MTGT_PAN
                              : (uint8_t)app::MTGT_SEND_A;
            m.start = (uint8_t)(i == 1 ? audio::WaveStart::EachNote : audio::WaveStart::WithSong);
            m.depth = 700;
            m.rate = (int16_t)(i ? -550 : 96);
            m.skew = 300;
            m.fade = i < 2 ? 500 : 0;   // a reading's is its GLIDE: mover.hits has them
        }
    moverBlock = 0;
}
void moverHitsPrepare() {
    moverLanesPrepare();
    for (int l = 0; l < app::kLanes; ++l)
        for (int i = 0; i < cap::kMovers; ++i) {
            app::Mover& m = moverLane[l][i];
            m.source = (uint8_t)(app::MSRC_LANE + (l + i) % cap::kLanes);
            m.rate = core::kTicksPerBeat;
            m.fade = 500;
        }
}
// mover.loud: how loud each of the ten lanes sounds, for movers that follow it.
float loudIn[2][kBlock];
void moverLoudPrepare() {
    moverHost.reset();
    for (int i = 0; i < kBlock; ++i) loudIn[0][i] = (float)(i * 7 % 13) * 0.1f - 0.6f, loudIn[1][i] = -loudIn[0][i];
}
void moverLoudRun() {
    for (int l = 0; l < app::kLanes; ++l) moverHost.loud(l, audio::loudnessOf(loudIn[0], loudIn[1], kBlock));
}
void moverLanesRun(bool glide) {
    const uint32_t at = moverBlock++;
    const float ticks = (float)(at * kBlock) * (192.0f / kRate);
    moverIn.tick = (core::Tick)ticks;
    moverIn.part = ticks - (float)moverIn.tick;
    moverIn.sample = at * kBlock;
    moverIn.world[0][0] = (uint16_t)(at * 97);
    for (int l = 0; l < app::kLanes; ++l) {
        // two rates, a click every block
        if (glide)
            for (app::Mover& m : moverLane[l]) m.rate = (int16_t)(at & 1 ? 96 : 48);
        if (at % 8 == 0) {
            moverHost.struck(l, (uint8_t)(60 + l));
            moverHost.hit(l, (uint8_t)(60 + l), 0);
        }
        moverHost.block(l, moverLane[l], engines::drum::kDesc.listen, true, moverIn, 7, moverSum);
    }
    moverHost.heard();
}
// mover.notes: a pad under a mover for each note (audio/NoteMove.h): six notes struck apart, so each is an engine call
// of its own. mover.chord: the same six struck at once, which stay one call.
audio::EngineLanes* padLanes;
app::Mover padMovers[cap::kMovers];
int16_t padColour[engines::colour::kParams], padParams[cap::kSoundParams];
audio::MoverHost::Block padIn;
void padBlock() {
    moverHost.block(0, padMovers, engines::find(core::unit::Prism)->listen, true, padIn, 7, moverSum);
    bool apart = false;
    for (int j = 0; j < cap::kLaneVoices; ++j)
        if (audio::NoteMove* n = padLanes->noteMove(0, j)) apart |= moverHost.note(0, *n, moverSum, padIn);
    padLanes->partNotes(0, apart);
    engines::ModIn m{};
    for (int i = 0; i < cap::kListenPoints; ++i) m.listen[i] = moverSum.point[i];
    m.bend = moverSum.lane[0];
    padLanes->setMod(0, m);
    padLanes->setGain(0, 1.0f);
    for (int i = 0; i < kBlock; i += audio::EngineLanes::kSeg)
        padLanes->render(0, outL + i, outR + i, audio::EngineLanes::kSeg);
}
int32_t padHeld[6];
void padPrepare(bool together) {
    static audio::VoicePool pool;
    pool.init(cap::kVoices);
    if (!padLanes) padLanes = new audio::EngineLanes;
    padLanes->init(kRate, &pool, nullptr);
    padLanes->faderOutside(true);
    const engines::EngineDesc* d = engines::find(core::unit::Prism);
    for (int i = 0; i < d->nParams; ++i) padParams[i] = d->params[i].def;
    for (int i = 0; i < engines::colour::kParams; ++i) padColour[i] = engines::colour::kParamDefs[i].def;
    padLanes->bind(0, core::unit::Prism, padParams, padColour, 6, 1);
    moverHost.reset();
    for (app::Mover& m : padMovers) m = app::Mover{};
    for (int i = 0; i < 2; ++i) {
        app::Mover& m = padMovers[i];
        m.source = app::moverWave(i ? audio::Wave::Triangle : audio::Wave::Sine);
        m.target = i ? (uint8_t)0 : (uint8_t)app::MTGT_PITCH;
        m.start = (uint8_t)audio::WaveStart::EachNote;
        m.depth = 500;
        m.rate = (int16_t)(i ? 96 : -550);
        m.fade = 200;
    }
    padIn = {};
    padIn.invRate = 1.0f / kRate;
    padIn.seconds = (float)kBlock / kRate;
    padIn.ticksPerSecond = 192.0f;
    for (int n = 0; n < 6; ++n) {
        if (!together || !n) {
            moverHost.hit(0, 100, 0);
            moverHost.block(0, padMovers, d->listen, true, padIn, 7, moverSum);
        }
        core::NoteEvent ev{};
        ev.note = (int8_t)(48 + 4 * n);
        ev.vel = 100;
        ev.gate = 0xFFFF;
        ev.step = core::kNoStep;
        ev.ratchet = 1;
        const int32_t h = padHeld[n] = padLanes->start(0, ev);
        moverHost.begin(0, *padLanes->noteMove(0, audio::EngineLanes::slotOf(h)));
        for (int b = 0; !together && b < 40; ++b) padBlock();
    }
}
// lane.slide: those six with no mover, each on a glide of its own that never ends. mover.chord less its movers is what
// they cost at rest.
void slideBlock() {
    if (moverBlock++ % 32 == 0)   // a new glide every 23 ms
        for (int n = 0; n < 6; ++n) padLanes->slide(0, padHeld[n], (moverBlock & 32 ? 1 : -1) * (n + 2), 0.06f);
    for (int i = 0; i < kBlock; i += audio::EngineLanes::kSeg)
        padLanes->render(0, outL + i, outR + i, audio::EngineLanes::kSeg);
}
// mover.colour: FILTER, LEVEL and PAN of ten lanes moved at once (EngineLanes::move) over a COLOUR at rest, so each
// runs a filter that only its mover opened.
audio::EngineLanes* swayLanes;
int16_t swayColour[engines::colour::kParams];
void swayPrepare() {
    static audio::VoicePool pool;
    pool.init(cap::kVoices);
    if (!swayLanes) swayLanes = new audio::EngineLanes;
    swayLanes->init(kRate, &pool, nullptr);
    swayLanes->faderOutside(true);
    for (int i = 0; i < engines::colour::kParams; ++i) swayColour[i] = engines::colour::kParamDefs[i].def;
    for (int l = 0; l < app::kLanes; ++l) swayLanes->bind(l, core::kNoUnit, nullptr, swayColour, 1, 1);
    moverBlock = 0;
}
void swayRun(float depth) {
    const int at = (int)(moverBlock++ % 200);
    const float w = depth * 0.01f * (float)(at < 100 ? at - 50 : 150 - at);   // a slow triangle
    for (int l = 0; l < app::kLanes; ++l) {
        swayLanes->setGain(l, 1.0f);
        swayLanes->move(l, w, 0.5f * w, 0.5f - w);
        for (int i = 0; i < kBlock; i += audio::EngineLanes::kSeg)
            swayLanes->renderInput(l, inL + i, inL + i, outL + i, outR + i, audio::EngineLanes::kSeg);
    }
}
// pass.keep: that song copied, compared and packed a part a pass, to be kept while it plays (Ui::keepPlaying,
// Card::beginKeep): the longest of those passes.
void passKeepRun() {
    const uint32_t from = HoldClock::ticks();
    const app::Project& song = holdUi->clean();
    const uint32_t mark = app::projectMark(song);
    uint32_t longest = (from - HoldClock::ticks()) & 0xFFFFFF;
    // its rows have run: the emulated board has no room for one more
    app::ProjectPack pack((uint8_t*)&songKitPj, sizeof(songKitPj));
    for (bool more = true; more;) {
        const uint32_t part = HoldClock::ticks();
        more = app::packMore(pack, song, &stressLib);
        const uint32_t took = (part - HoldClock::ticks()) & 0xFFFFFF;
        if (took > longest) longest = took;
    }
    passLongest = mark && pack.bytes() > 64 * 1024 ? longest : 0xFFFFFF;   // a smaller song measured something else
}
struct Kernel {
    const char* name;
    void (*prepare)();
    void (*block)();
    int runs = kRuns;   // blocks counted
    bool worst = false;   // the row is the run's worst block, not its mean (a cost that falls in one block in many)
    int warm = kWarm;   // 0 counts the very first block (what a first note builds late shows only there)
    const uint32_t* own = nullptr;   // the row times itself: its ticks, left here by `block`
};

// A take of one bar that goes round with the song (REC, in bars), in place of the mix
audio::Recorder* taker;
audio::LineIn takerLine;
int takeAt;
void takeBlock() {
    BarNow now;
    now.playing = true;
    if (takeAt % 64 == 0) {
        now.at = 3;
        now.bar = takeAt / 64;
    }
    ++takeAt;
    taker->block(takerLine, outL, outR, kBlock, now);
}
void takePrepare() {
    static audio::Recorder r;
    static int16_t room[66 * kBlock];
    taker = &r;
    audio::Recorder::Config c;
    c.source = audio::Recorder::Output;
    c.bars = 1;
    r.start(room, sizeof room / sizeof room[0], c);
    takeAt = 0;
    while (r.state() != audio::Recorder::Done) takeBlock();
}

// REC open on the line input: the meter and MONITOR run, a FREE take fills
uint32_t lineWords[2 * kBlock];
void lineBlock() {
    takerLine.block(lineWords, kBlock);
    taker->block(takerLine, outL, outR, kBlock);
}
void linePrepare() {
    static audio::Recorder r;
    static int16_t room[330 * kBlock];
    taker = &r;
    for (int i = 0; i < 2 * kBlock; ++i) lineWords[i] = (uint32_t)(i * 77777777);
    takerLine.want(audio::LineIn::Page, true);
    r.setListening(true);
    r.setMonitor(0.5f);
    r.start(room, sizeof room / sizeof room[0], audio::Recorder::Config{});
}

const Kernel kKernels[] = {
    {"fx.reverb",
     [] {
         reverb.prepare(kRate);
         reverb.set(0.7f, 2.5f, 6000, 20, 1, 0.3f, 120, 0.5f);
     },
     [] {
         reverb.process(inL, outL, outR, kBlock); /* mono: L + R */
     }},
    // SIZE turned without a pause: a line is always on its way, so this is the most the default reverb can cost
    {"fx.reverb.size",
     [] {
         reverb.prepare(kRate);
         reverb.set(0.7f, 2.5f, 6000, 20, 1, 0.3f, 120, 0.5f);
         reverbTurn = 0;
     },
     [] {
         if (reverbTurn++ % 32 == 0) reverb.set(reverbTurn % 64 < 32 ? 0.2f : 0.9f, 2.5f, 6000, 20, 1, 0.3f, 120, 0.5f);
         reverb.process(inL, outL, outR, kBlock);
     }},
    // the envelope with a start in every block (its dearest case) and one ducked fader (each ducked part costs that
    // loop again)
    {"fx.pump",
     [] {
         duck.prepare(kRate);
         duck.set(160, 1, 1);
         duck.reset();
     }, /* the same with FOLLOW at the top: the dip worked out from the source's sound */
     [] {
         duck.render(outL, 0, kBlock, inL, inR);
         duck.endCall();
         for (int i = 0; i < kBlock; ++i) outR[i] += inL[i] * (1.0f - 0.8f * outL[i]);
     }},
    {"fx.duck", [] { duck.prepare(kRate); },
     [] {
         duck.hit(3);
         duck.render(outL, 0, kBlock);
         duck.endCall();
         for (int i = 0; i < kBlock; ++i) outR[i] += inL[i] * (1.0f - 0.8f * outL[i]);
     }},
    {"fx.punch",
     [] {
         punch.prepare(kRate);
         punch.setModel(fx::FxPunch::FILTER);
         punch.set(-600, 300);
         punch.reset();
     }, /* PUNCH, a low pass half way down: the filter's steady cost */
     [] { punch.process(outL, outR, kBlock); }},
    {"fx.punch.rec",
     [] {
         punch.prepare(kRate);
         punch.setModel(fx::FxPunch::REPEAT);
         punch.setBpm(120);
         punch.set(0, 0);
     }, /* REPEAT at the centre: it only records */
     [] { punch.process(outL, outR, kBlock); }},
    {"fx.punch.repeat",
     [] {
         punch.prepare(kRate);
         punch.setModel(fx::FxPunch::REPEAT);
         punch.setBpm(120);
         punch.set(0, 0);
         for (int b = 0; b < (int)kRate / kBlock; ++b) {
             for (int i = 0; i < kBlock; ++i) {
                 outL[i] = inL[i];
                 outR[i] = inR[i];
             }
             punch.process(outL, outR, kBlock);
         } /* it waits for a quarter of sound */
         punch.set(700, 0);
         punch.process(outL, outR, kBlock);
     }, /* REPEAT looping a sixteenth */
     [] { punch.process(outL, outR, kBlock); }},
    {"fx.punch.stop",
     [] {
         punch.prepare(kRate);
         punch.setModel(fx::FxPunch::TAPE);
         punch.setBpm(120);
         punch.set(-200, 0);
     }, /* TAPE stopping over a half note */
     [] { punch.process(outL, outR, kBlock); }},
    {"fx.punch.wobble",
     [] {
         punch.prepare(kRate);
         punch.setModel(fx::FxPunch::TAPE);
         punch.setBpm(120);
         punch.set(1000, 0);
     }, /* TAPE wobbling, the knob at its end */
     [] { punch.process(outL, outR, kBlock); }},
    {"fx.limit", [] { limiter.prepare(kRate); }, /* the master limiter on a quiet mix: MAIN's gain and the meters */
     [] {
         for (int i = 0; i < kBlock; ++i) {
             outL[i] = inL[i];
             outR[i] = inR[i];
         }
         limiter.process(outL, outR, kBlock, 0.1f, limiterPeak[0], limiterPeak[1]);
     }},
    {"fx.limit.work", [] { limiter.prepare(kRate); }, /* the same turning a loud mix down */
     [] {
         for (int i = 0; i < kBlock; ++i) {
             outL[i] = inL[i];
             outR[i] = inR[i];
         }
         limiter.process(outL, outR, kBlock, 8.0f, limiterPeak[0], limiterPeak[1]);
     }},
    {"fx.delay",
     [] {
         delay.prepare(kRate);
         delay.set(375, 0.45f, 5000, 0.5f, 0.2f, 120, 0.5f);
     },
     [] { delay.process(inL, inR, outL, outR, kBlock); }},
    {"fx.chorus",
     [] {
         chorus.prepare(kRate);
         chorus.set(0.6f, 0.5f, 8, 0.2f, 1, 8000, 100, 0.5f);
     },
     [] { chorus.process(inL, inR, outL, outR, kBlock); }},
    {"fx.tone",
     [] {
         tone.prepare(kRate);
         tone.set(4, -3, 2);
         tone.reset();
     }, /* the mix's LOW, MID and HIGH off their 0; nothing at 0 */
     [] {
         for (int i = 0; i < kBlock; ++i) {
             outL[i] = inL[i];
             outR[i] = inR[i];
         }
         tone.process(outL, outR, kBlock);
     }},
    {"fx.comp",
     [] {
         comp.prepare(kRate);
         comp.set(true, -18, 4, 5, 120, 6, 1, 80);
     },
     [] { comp.process(outL, outR, kBlock); }},
    {"fx.amp",
     [] {
         amp.prepare(kRate);
         fx::AmpSettings a;
         a.model = 2;
         a.drive = 0.5f;
         amp.set(a);
     },
     [] { amp.process(outL, outR, kBlock); }},
    /* the amp's first block after a reset or a model change: every row pushed at once, then a block */
    {"fx.amp.first",
     [] {
         amp.prepare(kRate);
         fx::AmpSettings a;
         a.model = 2;
         a.drive = 0.5f;
         amp.set(a);
     },
     [] {
         amp.reset();
         amp.process(outL, outR, kBlock);
     }},
    /* every knob of it moved at once, as a sound that brings its amp does: the refresh, then the glide of the cab and
       the tones; worst block */
    {"fx.amp.turn",
     [] {
         amp.prepare(kRate);
         fx::AmpSettings a;
         a.model = 2;
         a.drive = 0.5f;
         amp.set(a);
         amp.process(outL, outR, kBlock);
         ampTurn = 0;
     },
     [] {
         if (ampTurn++ % 32 == 0) {
             const float k = ampTurn % 64 < 32 ? 0.8f : 0.3f;
             fx::AmpSettings a;
             a.model = 2;
             a.drive = k;
             a.bassDb = a.midDb = a.trebleDb = 6 * k;
             a.presence = k;
             amp.set(a);
         }
         amp.process(outL, outR, kBlock);
     },
     kRuns, true},
    /* the same amp stepped to LITE by the governor: the one-stage chain */
    {"fx.amp.lite",
     [] {
         amp.prepare(kRate);
         fx::AmpSettings a;
         a.model = 2;
         a.drive = 0.5f;
         a.lite = true;
         amp.set(a);
     },
     [] { amp.process(outL, outR, kBlock); }},
    /* one lane, each with its host: the copy, WET and the sleep */
    {"fx.lane.none", [] { laneFx({}); }, laneFxBlock},
    {"fx.lane.three", [] { laneFx({core::unit::LaneCrush, core::unit::LaneDelay, core::unit::LaneRoom}); },
     laneFxBlock},
    {"fx.lane.three.moved", [] { laneFx({core::unit::LaneCrush, core::unit::LaneDelay, core::unit::LaneRoom}); },
     laneFxMoved},
    {"fx.lane.clear", [] { laneFx({}); }, laneClearBlock},
    // 12 seconds, past any tail
    {"fx.lane.asleep",
     [] {
         laneFx({core::unit::LaneAmp, core::unit::LaneDelay, core::unit::LaneRoom});
         laneSilent(16384);
     },
     [] { laneSilent(1); }},
    // past the catch its first hit starts
    {"fx.lane.listens",
     [] {
         laneFx({core::unit::LaneStutter});
         lanePool.place = {};
         for (int b = 0; b < 4000; ++b) laneFxBlock();
     },
     laneFxBlock},
    {"fx.scope", scopeSetup, scopeBlock},
    {"fx.strip", stripSetup, stripBlock},
    {"fx.strip.cut", stripCutSetup, stripBlock},
    {"fx.strip.wide", stripWideSetup, stripBlock},
    {"fx.grit",
     [] {
         grit.reset();
         grit.set(500, 400, 300);
         memcpy(outL, inL, sizeof outL);
         memcpy(outR, inR, sizeof outR);
     }, /* the mix's DRIVE, BITS and RATE, all three */
     [] { grit.process(outL, outR, gritL, gritR, kBlock, kRate); }},
    {"pool.tailrung", rungPrepare, rungRun, kRuns, true},
    {"resolver.idle", resolverPrepare, [] { resolver.recompose(audio::Resolver::kSounds, resolver.inTurn()); }},
    {"resolver.note", resolverPrepare, resolverNote},
    {"engine.drum.snare", [] { drumPrepare("SNARE"); }, drumRun},
    {"engine.drum.kick", [] { drumPrepare("KICK"); }, drumRun},
    {"engine.drum.amp", [] { ampPrepare(engines::drum::kDesc, "KICK", engines::drum::ATTACK); }, [] { lane.block(); }},
    {"colour.busy", [] { colourBusy(0); },
     [] { engines::colour::process(colourState, colourPatch, kRate, inL, nullptr, outL, outR, kBlock); }},
    {"colour.drift", [] { colourBusy(1000); }, colourDrift},
    {"colour.locks", colourLocksPrepare, colourLocks},
    {"world.fireflies",
     [] { worldPrepare(&worlds::fireflies::kDesc, worlds::fireflies::kPreset[worlds::fireflies::kFlams].knobs); },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.transport",
     [] {
         static const uint8_t knobs[4] = {64, 0, 0, 0};
         worldPrepare(&worlds::transport::kDesc, knobs);
     },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.aftershock", aftershockPrepare, aftershockTick},
    {"world.owls", owlsPrepare, owlsTick},
    {"world.owls.worst", owlsPrepare, owlsTick, kRuns, true},
    {"world.pawnshop", pawnshopPrepare, pawnshopTick},
    {"world.pawnshop.worst", pawnshopPrepare, pawnshopTick, kRuns, true},
    {"world.sandpile",
     [] { worldPrepare(&worlds::sandpile::kDesc, worlds::sandpile::kPreset[worlds::sandpile::kScree].knobs); },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.sandpile.release", sandpilePrepare, sandpileRelease, kRuns, true},
    {"world.loom", loomPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.loom.pick", loomPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }, kRuns,
     true},
    {"world.constellation",
     [] {
         worldPrepare(&worlds::constellation::kDesc,
                      worlds::constellation::kPreset[worlds::constellation::kZodiac].knobs);
     },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.constellation.step",
     [] {
         static const uint8_t knobs[4] = {64, 0, 64, 127};
         worldPrepare(&worlds::constellation::kDesc, knobs);
     },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }, kRuns, true},
    {"world.ringing", ringingPrepare, ringingTick},
    {"world.tombola", tombolaPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.tombola.worst", tombolaPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); },
     kRuns, true},
    {"world.traffic",
     [] {
         world.mischief = 0;
         worldPrepare(&worlds::traffic::kDesc, worlds::traffic::kPreset[worlds::traffic::kRushHour].knobs);
     },
     [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); }},
    {"world.traffic.step", trafficPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); },
     kRuns, true},
    {"world.switchyard", yardPrepare, [] { worlds::tick(world, worldTick++, worldHits, cap::kWorldChannels); },
     kSeqRuns},
    {"world.switchyard.turned", yardPrepare, yardTurned, 2 * kSeqRuns, true},
    {"seq.step.ride",
     [] {
         seqPrepare();
         rideAll();
     },
     [] { seq->process(kBlock, 0); }, kSeqRuns, true},
    {"seq.step.ride.fill",
     [] {
         seqFillPrepare();
         rideAll();
     },
     [] { seq->process(kBlock, 0); }, kSeqFillRuns, true},
    {"seq.ride.again", rideAgainPrepare, [] { seq->process(kBlock, 0); }, 1, true, 0},
    {"seq.block", seqPrepare, [] { seq->process(kBlock, 0); }, kSeqRuns},
    {"seq.step", seqPrepare, [] { seq->process(kBlock, 0); }, kSeqRuns, true},
    {"seq.step.fill", seqFillPrepare, [] { seq->process(kBlock, 0); }, kSeqFillRuns, true},
    {"seq.step.fill.scale",
     [] {
         seqFillPrepare();
         seqProject.key = 4;
         seqProject.scale = app::kScaleMinor;
     },
     [] { seq->process(kBlock, 0); }, kSeqFillRuns, true},
    {"seq.step.fill.chord", seqFillChordPrepare, [] { seq->process(kBlock, 0); }, kSeqFillRuns, true},
    {"seq.worlds", worldsPrepare, [] { worldSeq->process(kBlock, 0); }, kWorldRuns},
    {"seq.worlds.worst", worldsPrepare, [] { worldSeq->process(kBlock, 0); }, kWorldRuns, true},
    // PLAY's block too (warm 0), and four bars of written steps: the dearest a cut can be. Must come after the rows
    // that share its transport
    {"seq.step.thin", [] { thinAll(false); }, [] { seq->process(kBlock, 0); }, kSeqRuns, true, 0},
    {"seq.step.fill.thin", [] { thinAll(true); }, [] { seq->process(kBlock, 0); }, kSeqFillRuns, true, 0},
    {"stress.step",
     [] {
         if (!stress) stress = stressInstrument(stressTp);
     },
     stressBlock, kStressRuns, true},
    {"stress.first", [] { first = stressInstrument(firstTp); },
     [] {
         first->beginBlock();
         first->render(outL, outR, kBlock);
     },
     1, true, 0},
    {"stress.mix", mixPrepare, mixBlock, 1400, true, 0, &mixTook},
    {"stress.mix.movers", [] { mixPrepareWith(false, true); }, mixBlock, 1400, true, 0, &mixTook},
    {"stress.movers", [] { mixPrepareWith(true); }, mixBlock, 1400, true, 0, &mixTook},
    {"stress.step.late",
     [] {
         if (!late) late = stressInstrument(lateTp);
     },
     stressLateBlock, kStressRuns, true},
    {"stress.rest", restPrepare, stressLateBlock, kStressRuns},   // stress.step.late's instrument
    {"stress.wires", wiresPrepare, wiresBlock, kStressRuns, true},
    {"stress.voices", voicesPrepare, voicesBlock, kStressRuns, true, 450},   // warm: three steps, the climb
    {"stress.kit", kitPrepare, kitBlock, kKitRuns, true, kKitPost},
    {"stress.songkit", songKitPrepare, songKitBlock, kSongKitRuns, true, kSongKitFrom},
    {"stress.card", cardPrepare, cardBlock, kCardRuns, true, kCardFrom},
    {"stress.replay", replayPrepare, cardBlock, kCardRuns, true, kCardFrom},
    {"stress.knobs", knobsPrepare, knobsBlock, kStressRuns, true, 450},
    {"stress.pedal", pedalPrepare, pedalBlock, kPedalRuns, true, 0},
    {"hold.longest", holdPrepare, holdRun, 1, true, 0, &holdLongest},
    // hold.longest's song, on the same panel
    {"hold.pedal", holdPedalPrepare, holdPedalRun, 1, true, 0, &holdLongest},
    {"pass.pedal", [] {}, passPedalRun, 1, true, 0, &passLongest},   // that song and that hold
    {"pass.list", [] {}, passListRun, 1, true, 0, &passLongest},
    {"pass.home", [] {}, passHomeRun, 1, true, 0, &passLongest},
    {"pass.keep", [] {}, passKeepRun, 1, true, 0, &passLongest},
    {"pass.tune", [] {}, passTuneRun, 1, true, 0, &passLongest},
    {"stress.retune", retunePrepare, retuneBlock, kStressRuns, true, kWarm, &retuneTook},
    {"screen.page", pagePrepare, pageBlock, 1, true, 0, &pageTook},
    {"engine.compile", [] {}, [] { compileRun(false); }, 1, true, 0, &compileWorst},
    {"engine.compile.dear", [] {}, [] { compileRun(true); }, 1, true, 0, &compileWorst},
    {"sampler.voice", [] { samplerPrepare(false); }, samplerRun},
    {"sampler.grit", [] { samplerPrepare(true); }, samplerRun},
    {"sampler.fine", [] { samplerPrepare(false, 7); }, samplerRun},
    {"sampler.bend",
     [] {
         samplerPrepare(false);
         sampler.setBend(1.0f / 12.0f);
     },
     samplerRun},
    {"sampler.noteon", samplerNoteOnPrepare, samplerNoteOn},
    {"engine.metal",
     [] { lane.prepare(engines::metal::kDesc, engines::presetValues(engines::metal::kDesc, "CYMBAL")); },
     [] { lane.block(); }},
    {"engine.fm", [] { lane.prepare(engines::fm::kDesc, engines::presetValues(engines::fm::kDesc, "BELL")); },
     [] { lane.block(); }},
    {"engine.fm.chord", [] { lane.prepare(engines::fm::kDesc, engines::presetValues(engines::fm::kDesc, "CHORD")); },
     [] { lane.block(); }},
    {"engine.metal.bend",
     [] { lane.prepare(engines::metal::kDesc, engines::presetValues(engines::metal::kDesc, "CYMBAL")); },
     [] { lane.bendBlock(); }},
    {"engine.fm.chord.bend",
     [] { lane.prepare(engines::fm::kDesc, engines::presetValues(engines::fm::kDesc, "CHORD")); },
     [] { lane.bendBlock(); }},
    {"engine.modal.bend",
     [] { lane.prepare(engines::modal::kDesc, engines::presetValues(engines::modal::kDesc, "BELL")); },
     [] { lane.bendBlock(); }},
    {"engine.modal.amp", [] { ampPrepare(engines::modal::kDesc, "TOM", engines::modal::ATTACK); },
     [] { lane.block(); }},
    {"engine.modal", [] { lane.prepare(engines::modal::kDesc, engines::presetValues(engines::modal::kDesc, "TOM")); },
     [] { lane.block(); }},
    {"engine.string",
     [] { lane.prepare(engines::string::kDesc, engines::presetValues(engines::string::kDesc, "PIPE")); },
     [] { lane.block(); }},
    // the hit's block: a low string its envelope has brought down
    {"engine.string.amp", [] { ampPrepare(engines::string::kDesc, "PLUCK", engines::string::ATTACK, 240); },
     [] { lane.block(); }, kRuns, true},
    {"engine.bow", [] { lane.prepare(engines::bow::kDesc, engines::presetValues(engines::bow::kDesc, "CELLO")); },
     [] { lane.block(); }},
    // a note from silence every block, the lowest the lines hold: seven lanes that start together pay it seven times
    {"engine.bow.start", [] { lane.prepare(engines::bow::kDesc, engines::presetValues(engines::bow::kDesc, "CELLO")); },
     [] {
         memset(lane.voice, 0, sizeof lane.voice);
         lane.blocks = 0;
         lane.block(-12);
     }},
    {"engine.live", [] { livePrepare(engines::live::WHEN, engines::live::BEAT); }, [] { lane.block(); }},
    {"engine.live.tuned", [] { livePrepare(engines::live::TUNE, 70); }, [] { lane.block(); }},
    // held: with the search for where the next head fits, shared over the blocks before its turn
    {"engine.live.turn", [] { livePrepare(engines::live::TUNE, 70); }, [] { lane.block(), lane.blocks = 1; }, kRuns,
     true},
    {"engine.live.hit", [] { livePrepare(engines::live::WHEN, engines::live::HIT1); }, [] { lane.block(); }},
    {"engine.grain", [] { grainPrepare(false); }, [] { lane.block(); }},
    {"engine.grain.shed", [] { grainPrepare(true); }, [] { lane.block(); }},
    {"engine.prism.va",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "SAW BASS")); },
     [] { lane.block(); }},
    {"engine.prism.va.hicut",
     [] {
         static int16_t v[engines::prism::kParams];
         memcpy(v, engines::presetValues(engines::prism::kDesc, "SAW BASS"), sizeof v);
         v[engines::prism::HI_CUT] = 9500;
         lane.prepare(engines::prism::kDesc, v);
     },
     [] { lane.block(); }},
    {"engine.prism.va.grit",
     [] {
         static int16_t v[engines::prism::kParams];
         memcpy(v, engines::presetValues(engines::prism::kDesc, "SAW BASS"), sizeof v);
         using namespace engines::prism;
         v[BITS] = 8;
         v[RATE] = 220;
         v[GRIT_MIX] = 1000;
         v[COMPAND] = 1000;
         v[DRIFT] = 500;
         v[LOOP_ERR] = 500;
         v[WOW] = 500;
         lane.prepare(kDesc, v);
     },
     [] { lane.block(); }},
    {"engine.prism.pwm",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "PWM PAD")); },
     [] { lane.block(); }},
    {"engine.prism.supersaw",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "HYPER")); },
     [] { lane.block(); }},
    {"engine.prism.supersaw.stack",
     [] {
         static int16_t v[engines::prism::kParams];
         memcpy(v, engines::presetValues(engines::prism::kDesc, "HYPER"), sizeof v);
         v[engines::prism::STACK] = 4;
         v[engines::prism::TIMBRE] = 667;
         lane.prepare(engines::prism::kDesc, v);
     },
     [] { lane.block(); }},
    {"engine.prism.wavetable",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "GLASS")); },
     [] { lane.block(); }},
    {"engine.prism.wavetable.card", prismCardPrepare, [] { lane.block(); }},
    {"engine.prism.wavetable.card2", prismCard2Prepare, [] { lane.block(); }},
    {"engine.prism.fold",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "FOLD PLUCK")); },
     [] { lane.block(); }},
    {"engine.prism.chip",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "CHIP ARP")); },
     [] { lane.block(); }},
    {"engine.prism.additive",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "DRAWBAR")); },
     [] { lane.block(); }},
    {"engine.prism.formant",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "CHOIR")); },
     [] { lane.block(); }},
    {"engine.prism.pd",
     [] { lane.prepare(engines::prism::kDesc, engines::presetValues(engines::prism::kDesc, "PD KEYS")); },
     [] { lane.block(); }},
    {"mover.waves", moversPrepare, moversRun},
    {"mover.lanes", moverLanesPrepare, [] { moverLanesRun(false); }},
    {"mover.hits", moverHitsPrepare, [] { moverLanesRun(false); }},
    {"mover.loud", moverLoudPrepare, moverLoudRun},
    {"mover.glide", moverLanesPrepare, [] { moverLanesRun(true); }},
    {"mover.notes", [] { padPrepare(false); }, padBlock},
    {"mover.chord", [] { padPrepare(true); }, padBlock},
    {"lane.slide",
     [] {
         padPrepare(true);
         padLanes->setGain(0, 1.0f);
         moverBlock = 0;
     },
     slideBlock},
    {"mover.colour", swayPrepare, [] { swayRun(0.4f); }},
    {"song.land", [] { landPrepare(false); }, [] { app::songswap::first(landA, landB, 0, false, landNeed); }, 8, true,
     0},
    {"song.land.most", [] { landPrepare(true); }, [] { app::songswap::first(landA, landB, 0, true); }, 8, true, 0},
    {"song.land.ground", [] { landPrepare(true); }, [] { app::songswap::first(landA, landB, 0, true, landNeed); }, 8,
     true, 0},
    // last but one: an instrument more than the rows above leave room for
    {"stress.song", songPrepare, songBlock, kSongKitRuns, true, kSongKitFrom},
    {"rec.round", takePrepare, takeBlock},
    {"rec.line", linePrepare, lineBlock},
};

// SysTick runs from QEMU's virtual clock; under -icount shift=S an instruction is 2^S ns and the 25 MHz SysTick ticks
// every 40 ns
volatile uint32_t& kSystCsr = *(volatile uint32_t*)0xE000E010;
volatile uint32_t& kSystRvr = *(volatile uint32_t*)0xE000E014;
volatile uint32_t& kSystCvr = *(volatile uint32_t*)0xE000E018;

uint32_t noise = 22222;
float next() {
    noise = noise * 1664525u + 1013904223u;
    return (int32_t)noise * (0.25f / 2147483648.0f);
}

}   // namespace

void measure(const Kernel& k) {
    k.prepare();
    uint64_t ticks = 0;
    uint32_t most = 0;
    for (int b = 0; b < k.warm + k.runs; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            inL[i] = next();
            inR[i] = next();
            outL[i] = inL[i];
            outR[i] = inR[i];
        }
        const uint32_t t0 = kSystCvr;
        k.block();
        const uint32_t t1 = kSystCvr;
        const uint32_t took = k.own ? *k.own : (t0 - t1) & 0xFFFFFF;
        if (b >= k.warm) {
            ticks += took;
            if (took > most) most = took;
        }
    }
    // virtual ns per block: instructions << shift
    printf("kernel %s %llu\n", k.name,
           (unsigned long long)(k.worst ? (uint64_t)most * 40 : ticks * 40 / (uint64_t)k.runs));
}

// fx.lane.<effect>[.<model>][.lite]: every effect of the registry, on each of its models (the first has no name of its
// own) and, on the first, in its cheaper way.
struct {
    core::UnitId id;
    int model;
    bool lite;
} laneRow;
void laneFxRows() {
    const uint32_t was = noise;   // the rows of kKernels must hear what they always heard
    for (int e = 0; e < fx::lane::count(); ++e) {
        const fx::lane::EffectDesc& d = *fx::lane::at(e);
        for (int m = 0; m <= d.nModels; ++m) {
            const bool lite = m == d.nModels;
            if (lite && !d.lite) continue;
            laneRow = {d.id, lite ? 0 : m, lite};
            char name[64];
            snprintf(name, sizeof name, "fx.lane.%s%s%s", d.name, lite || m ? "." : "",
                     lite    ? "lite"
                         : m ? d.params[fx::lane::MODEL].list[m]
                             : "");
            for (char* c = name; *c; ++c) *c = *c == ' ' ? '_' : (char)tolower(*c);
            // One that plays with the bar is counted at the end of one, where it works
            measure({name,
                     [] {
                         laneFx({laneRow.id}, laneRow.model, laneRow.lite);
                         const bool bar = fx::lane::find(laneRow.id)->place != nullptr;
                         lanePool.place = {fx::lane::kPlaceBeats - 1.05f, bar};
                         // past the catch's first slice
                         for (int b = 0; bar && b < 400; ++b) {
                             for (int i = 0; i < kBlock; ++i) {
                                 inL[i] = next();
                                 inR[i] = next();
                             }
                             laneFxBlock();
                         }
                     },
                     laneFxBlock});
        }
    }
    noise = was;
}

int main() {
    kSystRvr = 0xFFFFFF;
    kSystCvr = 0;
    kSystCsr = 5;   // on, the processor clock, no interrupt
    laneFxRows();
    for (const Kernel& k : kKernels) measure(k);
    // every registered unit, so qemu_kernels.py --check fails while one has no Kernels row (engine.<name>* /
    // world.<name>)
    for (int i = 0; i < engines::count(); ++i) printf("unit engine %s\n", engines::at(i)->name);
    for (int i = 0; i < worlds::count(); ++i) printf("unit world %s\n", worlds::at(i)->name);
    return 0;
}
