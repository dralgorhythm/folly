// The whole instrument, as a player would push it, for tools/gen_itcm.py: which code misses the instruction cache depends on what else is
// playing, so the ITCM list is picked from songs, not from single kernels (tests/qemu/kernels.cpp has those).
//
// A scene is a song, a change to it, and what happens while it plays. `scenes` lists their names; `scenes N` plays the Nth, with every block
// between sim_begin and sim_end (what the cache model counts). Engines, worlds and effect models come from their registries: a new one gets
// its scenes by itself, except an engine's presets, which need a row in kPresets. A new way of playing (a page, a card, a MIDI switch) needs
// a scene here, or gen_itcm.py cannot see its code.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/Cards.h"
#include "app/FxParams.h"
#include "app/Kit.h"
#include "app/KitSwap.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Temp.h"
#include "app/Theory.h"
#include "app/Transport.h"
#include "app/roles/EngineControl.h"
#include "audio/Instrument.h"
#include "audio/WaveBanks.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "worlds/Registry.h"
#include "app/Deck.h"

extern "C" __attribute__((noinline, noclone)) void sim_begin() { __asm volatile("nop"); }
extern "C" __attribute__((noinline, noclone)) void sim_end() { __asm volatile("nop\nnop"); }   // (two: one body would be folded into one symbol)

namespace {
#define IN_SDRAM __attribute__((section(".sdram")))
constexpr int kBlock = I2S_BLOCK_SIZE;
constexpr int kSynths = 6, kLanes = 10;   // count-ok: the stress song's lanes, synths first, then samplers
constexpr int kStep = 149;                // blocks in a sixteenth at the stress song's tempo, about
constexpr int kShort = 2600, kLong = 5000;

app::Transport tp;
app::SampleLib lib;
app::Project pj IN_SDRAM;
int16_t store[app::kFactoryFrames] IN_SDRAM;
app::Ground& ground() { return pj.grounds[0]; }

uint32_t seed = 1;
int random(int lo, int hi) {
    seed = seed * 1664525u + 1013904223u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}
bool oneIn(int n) { return random(0, n - 1) == 0; }

// ---- songs
void stress() { app::makeStressProject(pj); }
void voices() { app::makeVoiceStressProject(pj); }
void demoEveryLane() { app::makeDemo(pj); for (app::Sound& s : pj.sounds) s.mute = 0; }
void demoV0() { app::makeDemoV0(pj); }
template <int N> void factory() { app::makeFactoryProject(N, pj); }
void exact() { app::makeExactScene(pj); }

// ---- engines: every preset, then random sounds, six at a time, new ones every step
struct Presets { const engines::EngineDesc* engine; const char* first; size_t stride; int n; };
#define PRESETS(ns) {&engines::ns::kDesc, (const char*)engines::ns::kPresets[0].v, sizeof engines::ns::kPresets[0], engines::ns::kPresetCount}
const Presets kPresets[] = {PRESETS(drum), PRESETS(metal), PRESETS(fm), PRESETS(modal), PRESETS(string), PRESETS(prism), PRESETS(grain)};
constexpr int kPresetRows = sizeof kPresets / sizeof kPresets[0];

void playPresets(int row, int block) {
    if (block % kStep) return;
    const Presets& p = kPresets[row];
    for (int i = 0; i < kSynths; ++i) {
        pj.sounds[i].engine = p.engine->id;
        memcpy(pj.sounds[i].params, p.first + (size_t)((block / kStep * kSynths + i) % p.n) * p.stride, p.engine->nParams * sizeof(int16_t));
    }
}
void defaultSounds(int engine) {
    const engines::EngineDesc& d = *engines::at(engine);
    for (int i = 0; i < kSynths; ++i) {
        pj.sounds[i].engine = d.id;
        for (int p = 0; p < d.nParams; ++p) pj.sounds[i].params[p] = d.params[p].def;
    }
}
void randomSounds(int engine, int block) {
    if (!block || block % kStep) return;
    const engines::EngineDesc& d = *engines::at(engine);
    for (int i = 0; i < kSynths; ++i)
        for (int p = 0; p < d.nParams; ++p) if (oneIn(3)) pj.sounds[i].params[p] = (int16_t)random(d.params[p].lo, d.params[p].hi);
}
void randomSamplers(int, int block) {
    if (!block || block % kStep) return;
    constexpr int kSample = 0, kMode = 2;   // these stay: another sample or mode may be silent
    for (int lane = kSynths; lane < kLanes; ++lane)
        for (int page = 0; page < app::kLanePages; ++page)
            for (int i = 0; i < 8; ++i) {
                const auto& d = app::pageDef(app::kLanePageIds[page]).p[i];
                if ((page == 0 && (i == kSample || i == kMode)) || !d.name || d.max <= d.min || !oneIn(3)) continue;
                pj.sounds[lane].params[page * 8 + i] = (int16_t)random(d.min, d.max);
            }
}
void randomColour(int, int block) {
    using namespace engines::colour;
    if (!block || block % kStep) return;
    for (int lane = 0; lane < kLanes; ++lane) {
        for (int i = 0; i < kParams; ++i) if (oneIn(2)) pj.sounds[lane].colour[i] = (int16_t)random(kParamDefs[i].lo, kParamDefs[i].hi);
        pj.sounds[lane].colour[LEVEL] = 0;
    }
}
void neutralColour(int) {
    using namespace engines::colour;
    for (int lane = 0; lane < kLanes; ++lane) for (int i = 0; i < kParams; ++i) pj.sounds[lane].colour[i] = kParamDefs[i].def;
    pj.sounds[0].colour[RATE] = (int16_t)((kParamDefs[RATE].lo + kParamDefs[RATE].hi) / 2);   // (one part alone: chance rarely deals it)
}
void loopedSamples(int grit) {
    constexpr int kLoop = 3, kGritPage = 4;
    for (int lane = kSynths; lane < kLanes; ++lane) {
        pj.sounds[lane].params[kLoop] = 2;
        if (grit) for (int i = 0; i < 7; ++i) pj.sounds[lane].params[kGritPage * 8 + i] = 40;
    }
}

void slicedSamples(int mode) {   // STEP or SYNC, slices at random, some backwards
    for (int lane = kSynths; lane < kLanes; ++lane) {
        const auto param = [lane](int p) -> int16_t& {
            int page = 0;
            while (app::kLanePageIds[page] != app::PG_SLC) ++page;
            return pj.sounds[lane].params[page * 8 + p];
        };
        const int sample = pj.sounds[lane].params[0];
        app::SliceMap* m = app::sliceMapFor(pj, sample);
        if (!m) continue;
        m->sample = (int16_t)sample;
        m->count = 8;
        m->frames = lib.items[sample].length;
        for (int i = 0; i < m->count; ++i) m->s[i] = {m->frames / m->count * (uint32_t)i, 0, 127, 0, 0};
        param(app::SLC_MODE) = (int16_t)(mode ? app::SLICE_SYNC : app::SLICE_STEP);
        param(app::SLC_RANDOM) = 60;
        param(app::SLC_REVRND) = 40;
    }
}

// PRISM on wavetables from the card: one bank, every frame the integral of a saw.
audio::WaveBanks* playBanks = nullptr;   // the instrument plays these when set
struct MemPack : storage::NpkSource {
    uint8_t b[storage::kNpkHeader + storage::kNpkEntry + audio::WaveBanks::kSectionBytes];
    uint32_t size() override { return sizeof b; }
    bool readAt(uint32_t at, void* dst, uint32_t len) override {
        if (at > sizeof b || len > sizeof b - at) return false;
        memcpy(dst, b + at, len);
        return true;
    }
};
void cardBanks(int) {
    using audio::WaveBanks;
    using namespace storage;
    using namespace engines;
    static MemPack& m = *new MemPack;
    memset(m.b, 0, sizeof m.b);
    constexpr uint32_t table = kNpkHeader + kNpkEntry;
    memcpy(m.b, "NPK1", 4);
    npkWr16(m.b + 4, 1);
    npkWr16(m.b + 6, 1);
    npkWr32(m.b + 8, sizeof m.b);
    memcpy(m.b + kNpkHeader, "BANK", 4);
    npkWr32(m.b + kNpkHeader + 4, table);
    npkWr32(m.b + kNpkHeader + 8, WaveBanks::kSectionBytes);
    uint8_t* h = m.b + table;
    h[2] = WaveBanks::kFrames;
    npkWr16(h + 4, WaveBanks::kLen);
    const float unit = 1.0f / 8192.0f;
    uint32_t bits;
    memcpy(&bits, &unit, 4);
    npkWr32(h + 8, bits);
    uint8_t* q = h + WaveBanks::kHeadBytes;
    for (int f = 0; f < WaveBanks::kFrames; ++f)
        for (int k = 0; k < WaveBanks::kStride; ++k) {
            constexpr int half = WaveBanks::kLen / 2;
            npkWr16(q + 2 * (f * WaveBanks::kStride + k), (uint32_t)(int16_t)(half * half / 2 - (k - half) * (k - half) / 2));
        }
    npkWr32(h + 12, ~npkCrcUpdate(0xFFFFFFFFu, q, WaveBanks::kSampleBytes));
    npkWr32(m.b + 12, ~npkCrcUpdate(0xFFFFFFFFu, m.b + 16, sizeof m.b - 16));
    static audio::WaveBanks banks IN_SDRAM;
    banks.attach(&m);
    const int16_t ids[] = {0};
    for (int i = 0; i < 4 && !banks.want(ids, 1); ++i) {}   // count-ok: one bank loads in a call or two
    for (int i = 0; i < kSynths; ++i) {
        int16_t* p = pj.sounds[i].params;
        pj.sounds[i].engine = prism::kDesc.id;
        memcpy(p, prism::findPreset("GLASS")->v, sizeof prism::kPresets[0].v);
        p[prism::BANK] = 0;
        if (i & 1) { p[prism::O2_LEVEL] = 790; p[prism::O2_SHAPE] = 800; p[prism::O2_BANK] = 0; }
    }
    playBanks = &banks;
}

// ---- lanes and worlds
void world(int k) {
    const worlds::WorldDesc& d = *worlds::at(k);
    for (int s = 0; s < 2; ++s) {
        ground().worlds[s].type = d.id;
        if (d.presets) memcpy(ground().worlds[s].knobs, d.preset[(1 + s) % d.presets].knobs, sizeof d.preset[0].knobs);
    }
    ground().worlds[1].hear = 0;   // world 2 hears world 1
    for (int l = 0; l < 8; ++l) {
        app::LaneHead& h = ground().lanes[l];
        h.source = app::SRC_WORLD;
        h.world = (uint8_t)(l / 4);
        h.channel = (uint8_t)(l % 4);
        h.combine = (uint8_t)(l % 4);
    }
}
void newWorlds(int, int block) {
    if (block % kStep != 40) return;
    app::WorldSetup& w = ground().worlds[0];
    w.type = worlds::at(block / kStep % worlds::count())->id;
    w.seed += 1;
}
void laneSources(int) {   // FOLLOW, PHRASE, KEY and CHORD pitch, conditions, dice, ratchets, micro
    app::Ground& g = ground();
    app::Phrase& ph = pj.phrases[0];
    ph.id = 1;
    ph.len = 16;
    for (int k = 0; k < 16; ++k) {
        ph.steps[k] = app::stepAt(g, 0, k);
        ph.steps[k].flags = app::kStepOn;
        ph.steps[k].note = (int8_t)(k % 7);
    }
    for (int l : {1, 7}) { g.lanes[l].source = app::SRC_FOLLOW; g.lanes[l].follow = (uint8_t)(l - 1); }
    for (int l : {2, 8}) { g.lanes[l].source = app::SRC_PHRASE; g.lanes[l].phrase = 1; }
    g.lanes[2].pitch = (uint8_t)app::Follow::Key;
    for (int l : {3, 4}) g.lanes[l].pitch = (uint8_t)app::Follow::Chord;
    g.lanes[3].stray = 60;
    for (int l : {0, 3, 4, 5, 6, 9})
        for (int k = 0; k < 16; ++k) {
            app::StepCore& c = app::stepAt(g, l, k);
            if (k % 3 == 1) c.cond = app::condAofB(1, 2);
            if (k % 4 == 2) c.prob = 70;
            if (k % 5 == 3) c.micro = 20;
            c.energy = app::packEnergy(0, 3, 1 + k % 4);
        }
}
void inKey(int) {   // every lane in key, every step on, arpeggios of every kind
    for (int l = 0; l < kLanes; ++l) {
        app::LaneHead& h = ground().lanes[l];
        h.pitch = (uint8_t)(l & 1 ? app::Follow::Key : app::Follow::Chord);
        h.stray = 40;
        if (l % 2 == 0) { h.arp.mode = (uint8_t)(1 + l / 2); h.arp.rate = 5; h.arp.oct = 2; h.arp.gate = 50; }
        for (int k = 0; k < 16; ++k) {
            app::StepCore& c = app::stepAt(ground(), l, k);
            c.flags = app::kStepOn;
            c.note = (int8_t)(k % 5);
            c.energy = app::packEnergy(0, 3, 1 + k % 3);
        }
    }
}
void fullQueue(int) {   // wide strums of the biggest chord behind long gates, faster than they leave: starts are dropped, a world's first
    world(1);
    pj.bpm = 240;
    int big = 0, most = 0, v[app::kMaxChordNotes];
    for (int c = 0; c < app::kChordCount; ++c) { const int n = app::chordNotes(48, c, 0, 0, v); if (n > most) { most = n; big = c; } }
    for (int lane = 0; lane < kLanes; ++lane) {
        if (lane % 4) ground().lanes[lane].source = app::SRC_STEPS;
        ground().lanes[lane].arp.mode = 0;
        for (int k = 0; k < 16; ++k) {
            app::StepCore& c = app::stepAt(ground(), lane, k);
            c.flags |= app::kStepOn;
            c.gate = 127;
            app::setLock(ground(), app::stepPos(lane, k), app::lockKeyOfStep(app::LS_CHORD), (int16_t)big);
            app::setLock(ground(), app::stepPos(lane, k), app::lockKeyOfStep(app::LS_STRUM), 120);
        }
    }
}

// ---- effects
void fullMix(int) {
    pj.fx.comp[0] = 1;
    pj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    pj.fx.amp[0][0] = 2;
    pj.fx.amp[0][1] = 50;
}
int models(int view) { return app::fxDef(view, view == app::FX_AMP ? 0 : app::kFxModel).nList; }
void delayModel(int m) { app::setFxModel(pj.fx, app::FX_DELAY, m); if (m == 0) pj.fx.delay[app::kFxCharacter] = 64; }
void reverbModel(int m) { app::setFxModel(pj.fx, app::FX_REVERB, m); }
void ampModel(int m) { pj.fx.amp[0][0] = pj.fx.amp[1][0] = (int16_t)(m + 1); pj.fx.amp[0][1] = 90; }   // (0 is OFF)
void punch(int repeat) { pj.fx.punch[0] = (int16_t)repeat; pj.fx.punch[1] = 100; pj.fx.punch[2] = 60; }
void duckAndComp(int) {
    using namespace engines::colour;
    pj.fx.comp[0] = 1;
    for (int i = 0; i < kSynths; ++i) pj.sounds[i].colour[DUCK] = (int16_t)(kParamDefs[DUCK].hi / 2);
}
void turnEffects(int, int block) {   // every knob of every effect, and every model
    if (block % 15) return;
    if (block % 450 == 0) {
        const int n = block / 450;
        app::setFxModel(pj.fx, app::FX_REVERB, n % models(app::FX_REVERB));
        app::setFxModel(pj.fx, app::FX_DELAY, n % models(app::FX_DELAY));
        pj.fx.amp[0][0] = (int16_t)(1 + n % (models(app::FX_AMP) - 1));
    }
    const int16_t v = (int16_t)(block / 15 * 37 % 128);
    const auto turn = [v](int view, int16_t* at, int from) {
        for (int i = from; i < app::kFxParams; ++i) { const app::FxParamDef& d = app::fxDef(view, i); at[i] = (int16_t)(d.list ? v % (d.nList ? d.nList : 1) : v); }
    };
    turn(app::FX_REVERB, pj.fx.reverb, 0);
    turn(app::FX_DELAY, pj.fx.delay, 0);
    turn(app::FX_CHORUS, pj.fx.chorus, 0);
    turn(app::FX_AMP, pj.fx.amp[0], 1);
    turn(app::FX_COMP, pj.fx.comp, 1);
    pj.fx.comp[0] = 1;
}

// ---- playing
audio::Instrument* in = nullptr;
int now = 0;
void sendAll(int first, int last, int v) {
    for (int p = 0; p < app::kFxParts; ++p) for (int s = first; s <= last; ++s) app::setSend(pj, p, s, v);
}
void post(core::LandKind kind, int a, int b, int c) { tp.landings.push({kind, core::LandGrid::Step, (uint8_t)a, (uint8_t)b, (uint16_t)c}); }

float loadClimbs() { return now < 250 ? 0.3f : 0.93f; }   // the governor's ladder, a rung at a time
void governed(int, int block) { if (block == 0) in->setLoadSource(loadClimbs); }

void cards(int, int block) {   // one down each step, up two steps later: ramps and LIFE run meanwhile
    const int n = block / kStep;
    if (block % kStep == 20) post(core::LandKind::CardLand, n % kLanes, 0, app::kDeck[n % app::kDeckCards].id);
    if (block % kStep == 60 && n >= 2) post(core::LandKind::CardLift, (int)app::kDeck[(n - 2) % app::kDeckCards].slot, 0, 0);
}
void temp(int, int block) {   // held for two steps with two turns in it, let go, every six steps
    static app::EngineControl engine;
    static app::Temp& t = *new app::Temp(tp.temp, tp.cards, engine);
    const int at = block % (6 * kStep);
    core::Landing l;
    if (at == 60) t.press();
    if (at == 90 || at == 200) t.edit(pj, 0, [] { for (int i = 0; i < 4; ++i) { pj.sounds[i].colour[engines::colour::FILTER] += 60; pj.sounds[i].listens[0].depth += 10; } });
    if (at == 380 && t.release(pj, l)) tp.landings.push(l);
}
app::Kit kits[2] IN_SDRAM, stagedKit IN_SDRAM;
void twoKits(int) {
    tp.kit.staged = &stagedKit;
    app::kitOf(pj, "A", kits[0]);
    app::Project* d = new app::Project;
    app::makeDemo(*d);
    app::kitOf(*d, "B", kits[1]);
    delete d;
}
void swapKits(int, int block) {
    if (block % (2 * kStep) != 40) return;
    memcpy((void*)&stagedKit, &kits[block / (2 * kStep) & 1 ? 0 : 1], sizeof stagedKit);
    tp.kit.posted = tp.kit.posted + 1;
    post(core::LandKind::KitSwap, 0, 0, tp.kit.posted);
}
void liveKeys(int, int block) {
    if (block % 23 == 0) for (int l = 0; l < kLanes; l += 3) tp.live.push({(uint8_t)((l + block / 23) % kLanes), 100, 0, (uint32_t)block, 1});
}
void transport(int, int block) {   // stop and play, tempo, chords, sends to nothing and back, send slots swapped
    switch (block % 600) {
        case 100: pj.bpm = (uint16_t)(90 + block / 10); break;
        case 150: post(core::LandKind::Chord, 3, 0, 0); break;
        case 200: sendAll(0, 1, 0); break;
        case 300: tp.playing = 0; break;
        case 380: tp.playing = 1; tp.playGen = tp.playGen + 1; break;
        case 400: sendAll(0, 1, 60); break;
        case 450: for (int s = 0; s < 2; ++s) pj.fx.slots[s] = (int16_t)((block / 600 + s) % 3); break;
        case 500: reverbModel(block / 600 % models(app::FX_REVERB)); break;
        default: break;
    }
}
void midiSwitches(int, int block) {   // a send slot and an insert off and on, the reverb asleep and awake
    const int at = block % 700;
    if (at == 100 || at == 300) { in->slotOn(0, at == 300); in->insertOn(0, at == 300); }
    if (at == 350) { sendAll(1, 1, 0); pj.fx.reverb[1] = 0; }
    if (at == 650) sendAll(1, 1, 50);
}

// ---- the list
struct Scene {
    const char* name;
    void (*song)();
    void (*setup)(int arg);
    void (*play)(int arg, int block);   // before each block
    int blocks;
    int n = 1;                          // plays n scenes, arg 0..n-1
};
const Scene kScenes[] = {
    {"stress", stress, nullptr, nullptr, kShort},
    {"full mix", stress, fullMix, nullptr, kShort},
    {"voices", voices, nullptr, nullptr, kShort},
    {"demo, every lane", demoEveryLane, nullptr, nullptr, kLong},
    {"demo V0", demoV0, nullptr, nullptr, kLong},
    {"factory 0", factory<0>, nullptr, nullptr, kLong},
    {"factory 1", factory<1>, nullptr, nullptr, kLong},
    {"factory 2", factory<2>, nullptr, nullptr, kLong},
    {"exact", exact, nullptr, nullptr, kLong},
    {"engine presets", stress, nullptr, playPresets, kShort, kPresetRows},
    {"engine at random", stress, defaultSounds, randomSounds, kShort, engines::count()},
    {"samplers at random", stress, nullptr, randomSamplers, kShort},
    {"COLOUR at random", stress, nullptr, randomColour, kShort},
    {"COLOUR neutral", stress, neutralColour, nullptr, kShort},
    {"looped samples", stress, loopedSamples, nullptr, kShort, 2},
    {"sliced samples", stress, slicedSamples, nullptr, kShort, 2},
    {"card banks", stress, cardBanks, nullptr, kShort},
    {"world", stress, world, nullptr, kShort, worlds::count()},
    {"worlds changing", stress, nullptr, newWorlds, kShort},
    {"lane sources", stress, laneSources, nullptr, kShort},
    {"in key", stress, inKey, midiSwitches, kShort},
    {"full event queue", stress, fullQueue, nullptr, kShort},
    {"delay", stress, delayModel, nullptr, kShort, models(app::FX_DELAY)},
    {"reverb", stress, reverbModel, nullptr, kShort, models(app::FX_REVERB)},
    {"amp", stress, ampModel, nullptr, kShort, models(app::FX_AMP) - 1},
    {"PUNCH", stress, punch, nullptr, kShort, 2},
    {"DUCK and COMP", stress, duckAndComp, nullptr, kShort},
    {"effect knobs", stress, nullptr, turnEffects, kLong},
    {"governor", voices, nullptr, governed, kShort},
    {"governor, full mix", stress, fullMix, governed, kShort},
    {"FILL", stress, [](int) { tp.fillLanded = app::FH_FILL; }, nullptr, kShort},
    {"cards", stress, nullptr, cards, kLong},
    {"TEMP", stress, [](int glide) { pj.tempRelease = (uint8_t)glide; }, temp, kShort, 2},
    {"kits", stress, twoKits, swapKits, kShort},
    {"live keys", stress, nullptr, liveKeys, kShort},
    {"transport", stress, laneSources, transport, kShort},
};

void run(const Scene& s, int arg) {
    app::buildFactorySamples(lib, store, app::kFactoryFrames);
    s.song();
    if (s.setup) s.setup(arg);
    app::refreshIdle(pj);
    in = new audio::Instrument;
    in->init(44100.0, pj, tp, lib);
    if (playBanks) in->setBanks(playBanks);
    tp.playing = 1;
    tp.playGen = 1;
    static float l[kBlock], r[kBlock];
    for (now = 0; now < s.blocks; ++now) {
        if (s.play) s.play(arg, now);
        in->prebuild();
        sim_begin();
        in->beginBlock();
        in->render(l, r, kBlock);
        sim_end();
    }
}
}  // namespace

int main(int argc, char** argv) {
    const int want = argc > 1 ? atoi(argv[argc - 1]) : -1;
    int i = 0;
    for (const Scene& s : kScenes)
        for (int arg = 0; arg < s.n; ++arg, ++i) {
            if (want < 0) { if (s.n > 1) printf("scene %s %d\n", s.name, arg); else printf("scene %s\n", s.name); }
            else if (i == want) run(s, arg);
        }
    return want < i ? 0 : 1;
}
