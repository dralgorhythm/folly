// The projects that come with the firmware. They are made here rather than kept on the card, so they are there on any card and nothing can overwrite them: loading
// one gives a project like any other, to change and save to a slot. They use only the built-in samples and show what a p-lock can do: read the locks below next to
// the same lanes without them, in the sound as well as here.
//
// Written on the v10 model (X06 #140): ten lanes, each with its own sound (an engine, its values and COLOUR) and its effects rows, and a Ground per section.
// They were regenerated from the builders of the model before the cutover and make, byte for byte, what the cutover's converter made of those (every
// step that can play; the proof is in X06's PR), so their audio and screen goldens did not move. Where a lane keeps an old builder's leftovers (a
// silent copy of a neighbour's sound, the seed rhythm's root on an empty lane) that is what the project always had on screen. COLOUR LEVEL is in
// 0.1 dB: what was the part's level times the lane's.
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "core/capacity/Voices.h"
#include "app/FactoryKits.h"
#include "app/FactoryPrism.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/Spelling.h"
#include "app/Starters.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {
namespace {

namespace col = engines::colour;
using Page = int16_t[kParamsPerPage];
namespace fp = factory_prism;
// A sampler's values as pages: its seven lane pages with GLOBAL as page 8 (as audio::sounds reads them, until Sample is a registry row).
Page* pages(Sound& s) { return reinterpret_cast<Page*>(s.params); }

enum Sample { KICK_808, KICK_PUNCH, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, CRASH, CONGA, TOM, BASS_STAB, SWEEP };
constexpr int kChordMin = 2;   // the chord list's minor triad (Theory.h kChords)
enum Send { DELAY, REVERB, CHORUS };

// ---- sounds
// A sound with the effects rows that go with it (its sends, 0..127, and its amp): the builders make one and put copies of it on lanes.
struct Patch {
    Sound s;
    int16_t send[kSends];
    int16_t amp[kFxParams];
    int8_t prism = -1;   // a synth: its fp::Id (the CATHODE patch it was, app/FactoryPrism.h), whose locks lock() maps; -1 a sampler
};

Patch patch(UnitId engine, int priority) {
    Patch p;
    makeSound(p.s, engine, engines::paramsOf);
    p.s.priority = (uint8_t)priority;
    for (int16_t& v : p.send) v = 0;   // as defaultFx leaves a row: sends off, an amp OFF with its knobs at their defaults
    for (int k = 0; k < kFxParams; ++k) p.amp[k] = (int16_t)fxDefault(FX_AMP, k);
    if (engine == core::unit::Sampler) defaultSampler(p.s.params);
    return p;
}
// A PRISM sound translated from one of the CATHODE patches these projects were written with (N-C5 #368; tools/factory_prism.py).
Patch synth(fp::Id id, int priority) {
    Patch p = patch(core::unit::Prism, priority);
    memcpy(p.s.params, fp::kSounds[id].v, sizeof fp::kSounds[id].v);
    p.prism = (int8_t)id;
    return p;
}
Patch drums() { return patch(core::unit::Sampler, 3); }

int8_t gLaneSound[cap::kLanes];   // the fp::Id each lane was last put (-1: a sampler), for lock(); a builder puts before it locks

// Lane `lane` plays a copy of `p` with `voices` from the pool, at `level` (COLOUR LEVEL, 0.1 dB; a synth adds its translation's trim). The lane keeps its MIDI channel and note.
void put(Project& pj, int lane, const Patch& p, int voices, int level) {
    gLaneSound[lane] = p.prism;
    if (p.prism >= 0) level += fp::kSounds[p.prism].trim;
    Sound& so = pj.sounds[lane];
    const uint8_t ch = so.midiCh, note = so.midiNote;
    so = p.s;
    so.midiCh = ch;
    so.midiNote = note;
    so.voices = (uint8_t)voices;
    so.colour[col::LEVEL] = (int16_t)level;
    for (int e = 0; e < kSendsUsed; ++e) setSend(pj, lane, e, p.send[e]);   // DELAY and REVERB into COLOUR, the chorus its own column
    memcpy(pj.fx.amp[lane], p.amp, sizeof p.amp);
}
void put(Project& pj, std::initializer_list<int> lanes, const Patch& p, int voices, int level) {
    for (const int l : lanes) put(pj, l, p, voices, level);
}

// A sampler lane's own sample, played out to its end at `level` (the sample's, 0..127); `choke`: in choke group G1 (a closed hat that an open one cuts).
void sampled(Project& pj, int lane, int sample, int level, bool choke = false) {
    Page* pg = pages(pj.sounds[lane]);
    pg[lanePageIndex(PG_SMP)][0] = (int16_t)sample;
    pg[lanePageIndex(PG_SMP)][7] = (int16_t)level;
    if (choke) pg[lanePageIndex(PG_SAMP)][7] = 1;
    if (sample == KICK_808 || sample == KICK_PUNCH)   // a kick holds the floor under FILL
        for (Ground& g : pj.grounds) g.lanes[lane].energy = defaultResponse(Role::Kick);
}

// ---- rhythms
// The gate a lane's steps get, on its head and on every step.
void gate(Ground& g, int lane, int gate) {
    g.lanes[lane].gate = (uint8_t)gate;
    for (int j = 0; j < cap::kMaxSteps; ++j) stepAt(g, lane, j).gate = (uint8_t)gate;
}
// A drum lane: every hit plays its sample out.
void drumLane(Ground& g, int lane) { gate(g, lane, 127); }

// A rhythm as it reads: x a hit, X an accent, o a quiet one, . nothing. Its length is the lane's; `notes`: one per hit, a position as the lane counts
// (app/Spelling.h: semitones over its ROOT on these lanes, whose sounds have no role). With none, the lane's resting position. Its ROOT is set before this.
void rhythm(const Project& pj, Ground& g, int lane, const char* hits, const int8_t* notes = nullptr) {
    LaneHead& h = g.lanes[lane];
    h.len = (uint8_t)strlen(hits);
    int next = 0;
    for (int i = 0; i < h.len; ++i) {
        if (hits[i] == '.') continue;
        StepCore& s = stepAt(g, lane, i);
        if (notes) setStepNotch(pj, g, lane, i, notes[next++]);
        placeStep(pj, g, lane, i);
        s.vel = hits[i] == 'X' ? 127 : hits[i] == 'o' ? 64 : 100;
    }
}
void euclid(const Project& pj, Ground& g, int lane, int len, int hits, int rotate) {
    LaneHead& h = g.lanes[lane];
    h.source = SRC_EUCLID;
    h.len = (uint8_t)len;
    h.euK = (uint8_t)hits;
    h.euR = (uint8_t)rotate;
    if (hits) restLane(pj, g, lane);   // (a rhythm hits steps nobody wrote: each has the lane's resting position)
}

// A Ground lasts as long as its longest lane, in whole bars.
void fitBars(Ground& g) {
    int len = 1;
    for (const LaneHead& h : g.lanes) len = h.len > len ? h.len : len;
    g.bars = (uint8_t)((len + cap::kStepsPerBar - 1) / cap::kStepsPerBar);
}

// Locks, by the value's key: a sampler value by page and slot, a send (0..127) as COLOUR's, a step's chord; a synth's as the CATHODE value it was
// written as (page and slot), which synthLock() maps to the PRISM value(s) the translation makes of it.
int cat(int page, int slot) { return page * kParamsPerPage + slot; }
int smp(int page, int slot) { return lanePageIndex(page) * kParamsPerPage + slot; }
void lock(Ground& g, int lane, int step, int key, int value) { setLock(g, stepPos(lane, step), (uint8_t)key, (int16_t)value); }
void synthLock(Ground& g, int lane, int step, int key, int value) {
    if (key == cat(PG_AMP, 6)) {   // CATHODE's AMP PAN (0..127, 64 the middle) is COLOUR's PAN on PRISM
        const int pan = (value - 64) * 1000 / 63;
        lock(g, lane, step, kLockColour + col::PAN, pan < -1000 ? -1000 : pan > 1000 ? 1000 : pan);
        return;
    }
    bool found = false;
    for (const fp::LockMap& m : fp::kLocks)   // (a value PRISM has no counterpart for, OSC 1 PD AMOUNT, has no row: the lock goes)
        if (m.sound == gLaneSound[lane] && m.cathodeKey == key && m.cathodeValue == value) { lock(g, lane, step, m.prismKey, m.prismValue); found = true; }
    if (found) return;
    // a sound the migration made no rows for (the stress scene: its locks are for cost, not sound): the nearest row of any sound on that knob
    const fp::LockMap* near = nullptr;
    for (const fp::LockMap& m : fp::kLocks)
        if (m.cathodeKey == key && (!near || abs(m.cathodeValue - value) < abs(near->cathodeValue - value))) near = &m;
    if (near && gLaneSound[lane] == fp::STRESS_L1) lock(g, lane, step, near->prismKey, near->prismValue);
}
void send(Ground& g, int lane, int step, Send to, int amount) {
    lock(g, lane, step, kLockColour + (to == DELAY ? col::DELAY : col::REVERB), sendToColour(amount));
}
void chord(Ground& g, int lane, int step, int type) { lock(g, lane, step, lockKeyOfStep(LS_CHORD), type); }

// ---- the mockup's boot state: the default kit and four seed rhythms (the factory's DEMO; NEW empties its rhythms)
// Lanes 1-3 play sound A, lanes 4-7 sound B (copies of one sound each), lanes 8-10 the drums: Kick, Snare and a closed Hat, the hat in choke group G1.
// Each lane's root, length, Euclid hits and rotation, and gate, on Grounds 1-4; Grounds 5-16 have the first one's heads and no hits.
struct Seed { uint8_t root, len, hits, rot, gate; };
constexpr int kOldSteps = 32;   // a lane's steps in the model before the cutover (what the old scenes wrote)
// The drum lanes' own rows are replaced by kDrum* below, all but the root (unused on a drum lane).
const Seed kSeeds[4][cap::kLanes] = {
    {{36, 16, 4, 0, 18}, {43, 16, 3, 2, 14}, {39, 16, 5, 1, 12}, {72, 16, 7, 0, 10}, {75, 12, 5, 0, 10}, {79, 16, 3, 5, 14}, {82, 11, 4, 0, 10}, {60, 0, 0, 0, 0}, {67, 0, 0, 0, 0}, {63, 0, 0, 0, 0}},
    {{36, 16, 5, 0, 16}, {34, 16, 2, 0, 20}, {41, 14, 3, 1, 12}, {70, 16, 9, 0, 8}, {74, 16, 5, 3, 8}, {77, 12, 4, 0, 10}, {81, 16, 2, 0, 12}, {58, 0, 0, 0, 0}, {65, 0, 0, 0, 0}, {62, 0, 0, 0, 0}},
    {{38, 16, 3, 0, 16}, {45, 8, 3, 0, 12}, {41, 16, 7, 0, 10}, {69, 16, 6, 2, 10}, {72, 16, 4, 0, 12}, {76, 9, 3, 0, 10}, {79, 16, 5, 1, 8}, {57, 0, 0, 0, 0}, {64, 0, 0, 0, 0}, {60, 0, 0, 0, 0}},
    {{36, 16, 8, 0, 8}, {36, 16, 3, 4, 8}, {48, 16, 5, 0, 8}, {84, 16, 11, 0, 4}, {79, 16, 6, 2, 4}, {91, 16, 4, 0, 4}, {72, 16, 8, 3, 6}, {60, 0, 0, 0, 0}, {60, 0, 0, 0, 0}, {60, 0, 0, 0, 0}},
};
constexpr int kFirstDrum = 7, kDrumLanes = cap::kLanes - kFirstDrum;   // lanes 8-10
const int kDrumSample[kDrumLanes] = {KICK_808, SNARE, HAT_CLOSED}, kDrumRot[kDrumLanes] = {0, 4, 0};
const int kDrumHits[kDrumLanes][4] = {{4, 5, 3, 8}, {2, 2, 2, 3}, {7, 9, 6, 11}};
constexpr int kDb100 = -42;   // a part and a lane at 100 of 127: -4.2 dB

void defaultKit(Project& pj) {
    put(pj, {0, 1, 2}, synth(fp::NEW_L1, 2), 1, kDb100);   // one sound at a time on the stack
    put(pj, {3, 4, 5, 6}, synth(fp::NEW_L4, 1), 1, kDb100);
    Patch d = drums();
    put(pj, {7, 8, 9}, d, 2, kDb100);
    for (int j = 0; j < kDrumLanes; ++j) sampled(pj, 7 + j, kDrumSample[j], pages(d.s)[lanePageIndex(PG_SMP)][7], kDrumSample[j] == HAT_CLOSED);
}

void defaultGrounds(Project& pj, bool hits) {
    for (int t = 0; t < cap::kGrounds; ++t) {
        Ground& g = pj.grounds[t];
        const bool seeded = hits && t < 4;
        for (int i = 0; i < kFirstDrum; ++i) {
            const Seed& s = kSeeds[t < 4 ? t : 0][i];
            LaneHead& h = g.lanes[i];
            h.root = s.root;
            gate(g, i, s.gate);
            euclid(pj, g, i, s.len, seeded ? s.hits : 0, s.rot);
            if (!seeded) h.source = SRC_STEPS;
        }
        for (int j = 0; j < kDrumLanes; ++j) {
            drumLane(g, 7 + j);
            g.lanes[7 + j].root = kSeeds[t < 4 ? t : 0][7 + j].root;
            euclid(pj, g, 7 + j, 16, seeded ? kDrumHits[j][t] : 0, kDrumRot[j]);
            if (!seeded) g.lanes[7 + j].source = SRC_STEPS;
        }
    }
}

void bootProject(Project& pj, bool hits) {
    makeProject(pj, engines::paramsOf);
    strcpy(pj.name, "PROJECT");
    pj.bpm = 118;
    pj.swing = 12;
    pj.master = 100;
    pj.fx.comp[kFxFollow] = (int16_t)fxMax(fxDef(FX_COMP, kFxFollow));   // an empty song's pump hears the kick
    defaultKit(pj);
    defaultGrounds(pj, hits);
    refreshIdle(pj);
}

// ---- DEMO V0: A minor at 116, the performable demo set as far as the model before the cutover could play it (tests/demo/test_demo_v0.cpp). Four
// two-bar Grounds: an opening, a build, a peak and a break with no kick, played OPEN 4, BUILD 4, PEAK 4, BREAK 2, PEAK 2 passes, so a scripted
// play-through (tests/demo/demo_v0.script) has an arc to judge. The hats and percussion are Euclid lanes, so FILL has something to lift. D02's set
// replaces it; until then it is the play-through's acceptance input. It is not on the PROJECT screen's factory list: the play-through and the
// board's session runner load it by makeDemoV0.
enum { OPEN, BUILD, PEAK, BREAK };

void demoBass(const Project& pj, Ground& g, int lane, bool open) {      // i, i, VI, VII over the Ground's two bars
    static const int8_t kNotes[] = {0, 0, 12, 0, 0, 12, -4, -4, 8, -2, -2, 10};
    g.lanes[lane].root = 33;
    gate(g, lane, 12);
    rhythm(pj, g, lane, "x..x..x.x..x..x.x..x..x.x..x..x.");
    int k = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) if (stepOn(stepAt(g, lane, i))) setStepNotch(pj, g, lane, i, kNotes[(k++) % 12]);
    for (int i = 0; i < g.lanes[lane].len; i += 4) synthLock(g, lane, i, cat(PG_FLT1, 1), (open ? 60 : 40) + (i % 16) * (open ? 3 : 1));
}

void demoStab(const Project& pj, Ground& g, int lane, bool longTail) {
    g.lanes[lane].root = 57;
    gate(g, lane, longTail ? 90 : 10);
    rhythm(pj, g, lane, longTail ? "x..............................." : "......x.........x.....x.........");
    for (int i = 0; i < g.lanes[lane].len; ++i) if (stepOn(stepAt(g, lane, i))) chord(g, lane, i, kChordMin);
    if (longTail) { send(g, lane, 0, REVERB, 100); return; }
    setStepNotch(pj, g, lane, 16, -4);                   // the second bar's chord moves with the bass
    setStepNotch(pj, g, lane, 22, -2);
    send(g, lane, 22, DELAY, 90);                    // the last one into the delay
}

void demoV0(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "DEMO V0");
    pj.bpm = 116;
    pj.swing = 0;

    put(pj, 0, synth(fp::DEMO_SET_L7, 2), 1, -26);   // -2.6 dB
    {
        Patch stab = synth(fp::DEMO_V0_L4, 1);
        stab.send[DELAY] = 30;
        stab.send[REVERB] = 40;
        put(pj, {3, 5, 6}, stab, 1, -105);     // -10.5 dB: lane 4 plays it; 6 and 7 hold silent copies
    }
    {
        Patch kit = drums();
        kit.send[REVERB] = 12;
        put(pj, {1, 2, 4, 7, 8, 9}, kit, 2, kDb100);
    }
    sampled(pj, 1, RIM, 76);
    sampled(pj, 2, CONGA, 92);
    sampled(pj, 4, SWEEP, 64);
    sampled(pj, 7, KICK_PUNCH, 120);
    sampled(pj, 8, CLAP, 96);
    sampled(pj, 9, HAT_CLOSED, 86, true);
    pj.fx.delay[1] = 92;             // a dotted eighth
    pj.fx.delay[2] = 58;

    for (int i = OPEN; i <= BREAK; ++i) {
        Ground& g = pj.grounds[i];
        for (const int l : {1, 2, 4, 7, 8, 9}) drumLane(g, l);
        if (i != BREAK) rhythm(pj, g, 7, "x...x...x...x...");
        if (i == BUILD || i == PEAK) rhythm(pj, g, 8, "....x.......x...");
        send(g, 8, 12, REVERB, 60);

        euclid(pj, g, 9, 16, i == BREAK ? 3 : i == OPEN ? 4 : 6, 2);
        if (i == PEAK) for (const int k : {6, 14}) { lock(g, 9, k, smp(PG_SMP, 0), HAT_OPEN); lock(g, 9, k, smp(PG_SMP, 7), 84); }

        euclid(pj, g, 1, 16, i == OPEN ? 0 : 5, 3);
        euclid(pj, g, 2, 16, i == PEAK ? 7 : 0, 1);
        for (int k = 0; k < cap::kStepsPerBar; ++k) lock(g, 2, k, smp(PG_SMP, 4), (k * 5) % 12 - 5);   // a drum that plays the tune

        if (i == BREAK) rhythm(pj, g, 4, "x...............");

        if (i != BREAK) demoBass(pj, g, 0, i == PEAK);
        else g.lanes[0].len = 32;    // the Ground keeps its two bars with the bass out
        if (i != OPEN) demoStab(pj, g, 3, i == BREAK);
        fitBars(g);
    }
    refreshIdle(pj);
}

}  // namespace

void makeDefaultProject(Project& pj) { bootProject(pj, true); }

void makeNewProject(Project& pj) {
    bootProject(pj, false);
    strcpy(pj.name, "NEW PROJECT");
}

// The CPU stress scene of instrument-design.md §8.1 (a board session's run, board/Session.h): six synth lanes on 1-6 at one voice and four sample lanes
// on 7-10, every 16th at 140 BPM, half the steps locked, delay and reverb on every sound. Not on the factory list.
constexpr int kStressSynths = 6, kStressDrums = cap::kLanes - kStressSynths;
void makeStressProject(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "STRESS");
    pj.bpm = 140;
    pj.swing = 0;
    static const int8_t kNotes[16] = {0, 3, 7, 10, 12, 10, 7, 3, 0, 5, 7, 12, 15, 12, 7, 5};
    for (int i = 0; i < 6; ++i) {
        Patch s = synth(fp::STRESS_L1, i == 0 ? 2 : 1);
        s.send[DELAY] = 40;
        s.send[REVERB] = 40;
        put(pj, i, s, 1, kDb100);
    }
    Patch kit = drums();
    kit.send[DELAY] = 40;
    kit.send[REVERB] = 40;
    put(pj, {6, 7, 8, 9}, kit, 1, kDb100);
    static const int kDrums[kStressDrums] = {KICK_808, SNARE, HAT_CLOSED, CONGA};
    for (int j = 0; j < kStressDrums; ++j) sampled(pj, 6 + j, kDrums[j], 100, j == 3);   // (lane 10 keeps the boot kit's choke group)
    for (Ground& g : pj.grounds)
        for (LaneHead& h : g.lanes) h.energy = ER_BOTH;   // the worst case: under FILL every lane rolls, the kick too (Kernels seq.step.fill)
    Ground& g = pj.grounds[0];
    for (int i = 0; i < kStressSynths; ++i) {
        g.lanes[i].root = (uint8_t)(36 + i * 7);
        gate(g, i, 12);
        rhythm(pj, g, i, "xxxxxxxxxxxxxxxx", kNotes);
        for (int k = 0; k < cap::kStepsPerBar; k += 2) synthLock(g, i, k, cat(PG_FLT1, 1), 40 + k * 5);   // half the steps: a locked cutoff, so a note-on builds its own patch
    }
    for (int j = 0; j < kStressDrums; ++j) {
        drumLane(g, 6 + j);
        rhythm(pj, g, 6 + j, "xxxxxxxxxxxxxxxx");
        for (int k = 0; k < cap::kStepsPerBar; k += 2) lock(g, 6 + j, k, smp(PG_SAMP, 1), 20 + k * 4);
    }
    refreshIdle(pj);
}

// The board's voice-count stress (K6): the stress scene asking for every voice of the pool (cap::kVoices). The six synth lanes take 4 voices
// each and hold every note (gate 127), and lanes 1-3 play a minor triad on every step, so notes take over sounding voices each 16th.
constexpr int kVoiceStressVoices = 4, kVoiceStressChordLanes = 3, kHoldGate = 127;
void makeVoiceStressProject(Project& pj) {
    makeStressProject(pj);
    strcpy(pj.name, "VOICES");
    Ground& g = pj.grounds[0];
    for (int i = 0; i < kStressSynths; ++i) {
        pj.sounds[i].voices = kVoiceStressVoices;
        gate(g, i, kHoldGate);
    }
    for (int i = 0; i < kVoiceStressChordLanes; ++i)
        for (int k = 0; k < cap::kStepsPerBar; ++k) chord(g, i, k, kChordMin);
    refreshIdle(pj);
}

static_assert(kStarterCount == cap::kStarters, "a row on PROJECTS for every Starter");
const char* factoryProjectName(int i) { return i == 0 ? "DEMO" : kDemoRow + i == kEmptyRow ? "NEW SONG" : kStarters[kDemoRow + i - kNewRow].name; }

void makeFactoryProject(int i, Project& pj, const KitBank* kits) {
    if (i == 0) { makeDemo(pj); return; }
    makeNewProject(pj);
    if (kDemoRow + i == kEmptyRow) emptySong(pj);
    else dealStarter(pj, kStarters[kDemoRow + i - kNewRow].card, 0, true, kits);
    memset(pj.name, 0, sizeof pj.name);
    strcpy(pj.name, factoryProjectName(i));   // the song is called after its Starter until it is renamed (a saved copy keeps it)
}

void makeDemoV0(Project& pj) { demoV0(pj); }

// The cutover's exact scene (X04 #138): DEMO's sounds and rhythms on Ground 1, one lane per sound of the model before the cutover (lanes 8 to 10 empty
// and muted), every level at 0 dB, and a chord, a strum, a tap, dice, a cutoff lock, a send lock, a sample lock, sends, an amp, a chorus send and a
// sliced sampler lane (its slices: tests/audio, exact-v10). Its render did not move through the type flip, and its golden pins it since.
void makeExactScene(Project& pj) {
    makeDefaultProject(pj);
    Patch a = synth(fp::NEW_L1, 2), b = synth(fp::NEW_L4, 1), d = drums();
    a.send[REVERB] = 60;                   // A to the reverb
    d.send[DELAY] = 50;                    // the drums to the delay
    Patch a2 = synth(fp::EXACT_L4, 2), b2 = b;   // (A's copy is a darker A, so it does not sound like its source)
    a2.send[REVERB] = 0;
    b2.send[DELAY] = 40;                   // the copy of B to the delay (X10b: the chorus is a slot's, not in this project)
    b.amp[0] = 2;                          // B through an amp
    b.amp[1] = 90;
    Patch d2 = d;
    d2.send[DELAY] = 0;
    put(pj, 0, a, 2, 0);
    put(pj, 1, b, 2, 0);
    put(pj, 2, d, 4, 0);
    put(pj, 3, a2, 2, 0);
    put(pj, 4, b2, 2, 0);
    put(pj, {5, 6}, d2, 4, 0);
    put(pj, {7, 8, 9}, a, 2, 0);
    for (const int l : {7, 8, 9}) pj.sounds[l].mute = 1;
    sampled(pj, 2, KICK_808, pages(d.s)[lanePageIndex(PG_SMP)][7]);
    sampled(pj, 5, SNARE, pages(d.s)[lanePageIndex(PG_SMP)][7]);
    sampled(pj, 6, HAT_CLOSED, pages(d.s)[lanePageIndex(PG_SMP)][7], true);
    pages(pj.sounds[6])[lanePageIndex(PG_SLC)][SLC_MODE] = SLICE_STEP;

    Ground& g = pj.grounds[0];
    static Ground demo;
    demo = g;
    static const int8_t kFrom[cap::kLanes] = {0, 3, 7, 1, 4, 8, 9, -1, -1, -1};   // DEMO's lane each lane takes
    for (int i = 0; i < cap::kLanes; ++i) {
        clearLaneLocks(g, i);
        const int from = kFrom[i] < 0 ? 0 : kFrom[i];
        const uint8_t follow = g.lanes[i].follow;   // (never itself)
        g.lanes[i] = demo.lanes[from];
        g.lanes[i].follow = follow;
        for (int j = 0; j < cap::kMaxSteps; ++j) stepAt(g, i, j) = stepAt(demo, from, j);
        if (kFrom[i] < 0) { g.lanes[i].source = SRC_STEPS; g.lanes[i].euK = 0; }
    }
    chord(g, 0, 0, 3);
    lock(g, 0, 0, lockKeyOfStep(LS_INV), 1);
    chord(g, 0, 4, 2);
    lock(g, 0, 4, lockKeyOfStep(LS_STRUM), 30);
    stepAt(g, 0, 4).vel = 70;
    placeStep(pj, g, 0, 2);
    for (int j = 0; j < kOldSteps; ++j) {
        synthLock(g, 1, j, cat(PG_FLT1, 1), 20 + 5 * (j % 8));
        send(g, 3, j, REVERB, 110);
        if (j % 2) stepAt(g, 4, j).prob = 60;
        lock(g, 6, j, smp(PG_SLC, SLC_SLICE), j % 4);
    }
    lock(g, 2, 8, smp(PG_SMP, 0), 4);
    refreshIdle(pj);
}

}  // namespace app
