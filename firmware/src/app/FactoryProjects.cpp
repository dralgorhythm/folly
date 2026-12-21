// The projects that come with the firmware. They are made here rather than kept on the card, so they are there on any card and nothing can overwrite them: loading
// one gives a project like any other, to change and save to a slot. They use only the built-in samples and show what a p-lock can do: read the locks below next to
// the same lanes without them, in the sound as well as here.
//
// Written on the v10 model (X06 #140): ten lanes, each with its own sound (an engine, its values and COLOUR) and its effects rows, and a Ground per section.
// They were regenerated from the builders of the model before the cutover and make, byte for byte, what the cutover's converter made of those (every
// step that can play; the proof is in X06's PR), so their audio and screen goldens did not move. Where a lane keeps an old builder's leftovers (a
// silent copy of a neighbour's sound, the seed rhythm's root on an empty lane) that is what the project always had on screen. COLOUR LEVEL is in
// 0.1 dB: what was the part's level times the lane's.
#include <string.h>

#include <initializer_list>

#include "app/Model.h"
#include "app/Params.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {
namespace {

namespace col = engines::colour;
using Page = int16_t[kParamsPerPage];
// A sound's values as pages: CATHODE's nine, or a sampler's seven lane pages with GLOBAL as page 8 (as audio::sounds reads them, until Cathode and
// Sample are registry rows: X04 phase 2).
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
};

Patch patch(UnitId engine, int priority) {
    Patch p;
    makeSound(p.s, engine, engines::paramsOf);
    p.s.priority = (uint8_t)priority;
    for (int16_t& v : p.send) v = 0;   // as defaultFx leaves a row: sends off, an amp OFF with its knobs at their defaults
    for (int k = 0; k < kFxParams; ++k) p.amp[k] = (int16_t)fxDefault(FX_AMP, k);
    int16_t synth[kSynthPages][kParamsPerPage];
    defaultSynthPages(synth);
    if (engine == core::unit::Sampler) {
        defaultLanePages(pages(p.s));
        memcpy(pages(p.s)[PG_GLOB], synth[PG_GLOB], sizeof(Page));   // GLOBAL, where CATHODE keeps it
    } else memcpy(pages(p.s), synth, sizeof synth);
    return p;
}
Patch synth(int priority) { return patch(core::unit::Cathode, priority); }
Patch drums() { return patch(core::unit::Sampler, 3); }
Page& page(Patch& p, int pg) { return pages(p.s)[pg]; }

// Lane `lane` plays a copy of `p` with `voices` from the pool, at `level` (COLOUR LEVEL, 0.1 dB). The lane keeps its MIDI channel and note.
void put(Project& pj, int lane, const Patch& p, int voices, int level) {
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

// A rhythm as it reads: x a hit, X an accent, o a quiet one, . nothing. Its length is the lane's; `notes`: one per hit.
void rhythm(Ground& g, int lane, const char* hits, const int8_t* notes = nullptr) {
    LaneHead& h = g.lanes[lane];
    h.len = (uint8_t)strlen(hits);
    int next = 0;
    for (int i = 0; i < h.len; ++i) {
        if (hits[i] == '.') continue;
        StepCore& s = stepAt(g, lane, i);
        s.flags |= kStepOn;
        s.vel = hits[i] == 'X' ? 127 : hits[i] == 'o' ? 64 : 100;
        if (notes) s.note = notes[next++];
    }
}
void euclid(Ground& g, int lane, int len, int hits, int rotate) {
    LaneHead& h = g.lanes[lane];
    h.source = SRC_EUCLID;
    h.len = (uint8_t)len;
    h.euK = (uint8_t)hits;
    h.euR = (uint8_t)rotate;
}

// A Ground lasts as long as its longest lane, in whole bars.
void fitBars(Ground& g) {
    int len = 1;
    for (const LaneHead& h : g.lanes) len = h.len > len ? h.len : len;
    g.bars = (uint8_t)((len + cap::kStepsPerBar - 1) / cap::kStepsPerBar);
}

// Locks, by the value's key: a CATHODE value by page and slot, a sampler value by page and slot, a send (0..127) as COLOUR's, a step's chord.
int cat(int page, int slot) { return page * kParamsPerPage + slot; }
int smp(int page, int slot) { return lanePageIndex(page) * kParamsPerPage + slot; }
void lock(Ground& g, int lane, int step, int key, int value) { setLock(g, stepPos(lane, step), (uint8_t)key, (int16_t)value); }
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
    Patch a = synth(2), b = synth(1), d = drums();
    applyPreset(pages(a.s), kBootSounds[0]);   // the boot sounds (not presets: no name)
    applyPreset(pages(b.s), kBootSounds[1]);
    page(b, PG_FLT1)[1] = 96;
    put(pj, {0, 1, 2}, a, 1, kDb100);
    put(pj, {3, 4, 5, 6}, b, 1, kDb100);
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
            euclid(g, i, s.len, seeded ? s.hits : 0, s.rot);
            if (!seeded) h.source = SRC_STEPS;
        }
        for (int j = 0; j < kDrumLanes; ++j) {
            drumLane(g, 7 + j);
            g.lanes[7 + j].root = kSeeds[t < 4 ? t : 0][7 + j].root;
            euclid(g, 7 + j, 16, seeded ? kDrumHits[j][t] : 0, kDrumRot[j]);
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
    defaultKit(pj);
    defaultGrounds(pj, hits);
    refreshIdle(pj);
}

// ---- TECHNO: F minor at 132. One acid line, one chord stab, the rest drums, and all the movement in locks.
void technoAcid(Ground& g, int lane, int lowest, int highest) {
    static const int8_t kNotes[] = {0, 0, 12, 0, 3, 0, -2, 0, 12, 0, 7, 3};
    g.lanes[lane].root = 41;
    gate(g, lane, 14);
    rhythm(g, lane, "X.xxX.xxX.xxX.xx", kNotes);
    int k = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) {    // the filter opens over the bar, and shuts on the last hits
        if (!stepOn(stepAt(g, lane, i))) continue;
        const int up = i < 12 ? i : 2 * (15 - i);
        lock(g, lane, i, cat(PG_FLT1, 1), lowest + (highest - lowest) * up / 12);
        if (++k % 4 == 0) lock(g, lane, i, cat(PG_FLT1, 2), 118);   // and every fourth hit screams
    }
    send(g, lane, 10, DELAY, 90);                    // one note thrown into the delay
}

void technoStab(Ground& g, int lane, bool open) {
    g.lanes[lane].root = 53;
    gate(g, lane, 10);
    rhythm(g, lane, "x..x..x.........");
    for (const int i : {0, 3, 6}) chord(g, lane, i, kChordMin);
    lock(g, lane, 0, cat(PG_FLT1, 1), open ? 74 : 58);
    lock(g, lane, 3, cat(PG_FLT1, 1), open ? 88 : 66);
    lock(g, lane, 6, cat(PG_FLT1, 1), open ? 104 : 76);
    send(g, lane, 6, REVERB, 90);                    // the last one rings out
    lock(g, lane, 6, cat(PG_AMP, 1), 62);
}

void technoHats(Ground& g, int lane, bool open) {
    rhythm(g, lane, "oxooXxoooxooXxoo");
    for (int i = 0; i < cap::kStepsPerBar; ++i) lock(g, lane, i, smp(PG_SAMP, 1), 18 + (i % 4) * 14);   // tight to loose over each beat
    if (!open) return;
    for (const int i : {6, 14}) {
        lock(g, lane, i, smp(PG_SMP, 0), HAT_OPEN);  // the closed hat's lane plays the open one here
        lock(g, lane, i, smp(PG_SMP, 7), 90);
    }
}

void technoRim(Ground& g, int lane) {
    rhythm(g, lane, "..x..x....x..x.x");
    static const struct { int step, pitch; } kTune[] = {{2, 0}, {5, 3}, {10, -2}, {13, 7}, {15, 12}};
    for (const auto& t : kTune) lock(g, lane, t.step, smp(PG_SMP, 4), t.pitch);
    send(g, lane, 13, DELAY, 100);
}

void makeTechno(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "TECHNO");
    pj.bpm = 132;
    pj.swing = 0;

    Patch acid = synth(2);
    page(acid, PG_OSC1)[0] = 2;
    page(acid, PG_FLT1)[0] = 5;      // ACID
    page(acid, PG_FLT1)[1] = 40;
    page(acid, PG_FLT1)[2] = 88;
    page(acid, PG_FLT1)[3] = 30;
    page(acid, PG_FLT1)[5] = 74;
    page(acid, PG_AMP)[0] = 0;
    page(acid, PG_AMP)[1] = 34;
    page(acid, PG_AMP)[2] = 0;
    page(acid, PG_AMP)[3] = 14;
    page(acid, PG_AMP)[5] = 127;
    acid.send[DELAY] = 18;
    Patch stab = synth(1);
    page(stab, PG_OSC1)[0] = 2;
    page(stab, PG_OSC2)[0] = 2;
    page(stab, PG_OSC2)[6] = 96;
    page(stab, PG_OSC2)[4] = 0;
    page(stab, PG_OSC2)[5] = 9;
    page(stab, PG_FLT1)[1] = 70;
    page(stab, PG_FLT1)[2] = 36;
    page(stab, PG_FLT1)[5] = 30;
    page(stab, PG_AMP)[0] = 0;
    page(stab, PG_AMP)[1] = 30;
    page(stab, PG_AMP)[2] = 0;
    page(stab, PG_AMP)[3] = 26;
    stab.send[DELAY] = 52;
    stab.send[REVERB] = 90;   // (34 on the HALL: the PLATE's shorter tail needs more send for the same level, Jordan 2026-12-20)
    Patch kit = drums();
    kit.send[REVERB] = 50;
    put(pj, 0, acid, 1, -21);              // -2.1 dB
    put(pj, {3, 4, 5, 6}, stab, 1, -102);  // -10.2 dB: lane 4 plays the stab; 5 to 7 hold silent copies of it
    put(pj, {1, 2, 7, 8, 9}, kit, 2, kDb100);
    sampled(pj, 1, RIM, 78);
    sampled(pj, 2, SWEEP, 70);
    sampled(pj, 7, KICK_PUNCH, 120);
    sampled(pj, 8, CLAP, 96);
    sampled(pj, 9, HAT_CLOSED, 88, true);
    pj.fx.delay[1] = 92;             // a dotted eighth
    pj.fx.delay[2] = 62;

    for (int i = 0; i < 4; ++i) {
        Ground& g = pj.grounds[i];
        const bool lastBars = i == 3;
        for (const int l : {1, 2, 7, 8, 9}) drumLane(g, l);
        rhythm(g, 7, lastBars ? "x...x...x...x.oo" : "x...x...x...x...");
        lock(g, 7, 12, smp(PG_SMP, 4), lastBars ? -5 : 0);
        if (lastBars) { lock(g, 7, 14, smp(PG_SMP, 4), 3); lock(g, 7, 15, smp(PG_SMP, 4), 7); }
        rhythm(g, 8, "....x.......x...");
        send(g, 8, 12, REVERB, 115);
        technoHats(g, 9, i > 0);
        if (i > 0) technoRim(g, 1);
        if (lastBars) rhythm(g, 2, "x...............");
        if (i > 0) technoAcid(g, 0, i == 1 ? 28 : 34, i == 1 ? 58 : 96);
        if (i > 1) technoStab(g, 3, i == 3);
        fitBars(g);
    }
    refreshIdle(pj);
}

// ---- MASCHINE: A minor at 124, straight as a ruler. A sequenced bass, a clean lead, bleeps and pitched percussion; the bleeps are a copy of the lead's sound,
// turned into something else by nothing but locks.
void maschineBass(Ground& g, int lane, bool open) {
    static const int8_t kNotes[] = {0, 0, 12, 0, -5, -2, 0, 3};
    g.lanes[lane].root = 33;
    gate(g, lane, 16);
    rhythm(g, lane, "x.x.x.x.x.x.x.x.", kNotes);
    for (int i = 0; i < cap::kStepsPerBar / 2; ++i) lock(g, lane, i * 2, cat(PG_FLT1, 1), (open ? 56 : 42) + (i % 4) * (open ? 12 : 6));   // stepping up, like a hand on a sequencer's knob
}

void maschineLead(Ground& g, int lane) {
    static const int8_t kNotes[] = {0, 3, 5, 7, 12, 10, 7, 5, 3, 5};
    g.lanes[lane].root = 57;
    gate(g, lane, 70);
    rhythm(g, lane, "x...x.x.x...x...x...x.x.x...x.x.");
    int k = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) if (stepOn(stepAt(g, lane, i))) { stepAt(g, lane, i).note = kNotes[k < 10 ? k : 9]; ++k; }
    lock(g, lane, 8, cat(PG_OSC1, 2), 96);           // the same oscillator, hollow
    lock(g, lane, 16, cat(PG_OSC1, 3), 1);           // an octave up, for one note
    lock(g, lane, 16, cat(PG_AMP, 1), 90);
    lock(g, lane, 24, cat(PG_OSC1, 2), 96);
    send(g, lane, 30, DELAY, 110);                   // and the last one walks off into the delay
}

void maschineBleeps(Ground& g, int lane) {
    static const int8_t kNotes[] = {0, 7, 12, 3, 7, 0, 12, 10, 7, 3};
    g.lanes[lane].root = 81;
    gate(g, lane, 6);
    rhythm(g, lane, "x.xxx.x.x.xxx.x.", kNotes);
    bool left = true;
    int k = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) {
        if (!stepOn(stepAt(g, lane, i))) continue;
        lock(g, lane, i, cat(PG_AMP, 1), 12);        // short, where the lead is long
        lock(g, lane, i, cat(PG_AMP, 2), 0);
        lock(g, lane, i, cat(PG_AMP, 3), 8);
        lock(g, lane, i, cat(PG_AMP, 6), left ? 28 : 100);   // left, right, left
        lock(g, lane, i, cat(PG_FLT1, 1), 62 + (k % 5) * 12);
        left = !left;
        ++k;
    }
}

void maschineConga(Ground& g, int lane) {
    rhythm(g, lane, "x.x.xx.xx.x.x.x.");
    static const struct { int step, pitch; } kTune[] = {{0, -5}, {2, -5}, {4, 0}, {5, 0}, {7, 3}, {8, 3}, {10, 7}, {12, 10}, {14, 12}};
    for (const auto& t : kTune) lock(g, lane, t.step, smp(PG_SMP, 4), t.pitch);   // a drum that plays the tune
}

void makeMaschine(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "MASCHINE");
    pj.bpm = 124;
    pj.swing = 0;

    Patch bass = synth(2);
    page(bass, PG_OSC1)[0] = 3;
    page(bass, PG_FLT1)[0] = 4;      // LADDER
    page(bass, PG_FLT1)[1] = 48;
    page(bass, PG_FLT1)[2] = 40;
    page(bass, PG_FLT1)[5] = 56;
    page(bass, PG_AMP)[0] = 0;
    page(bass, PG_AMP)[1] = 36;
    page(bass, PG_AMP)[2] = 30;
    page(bass, PG_AMP)[3] = 16;
    Patch lead = synth(1);
    page(lead, PG_OSC1)[0] = 3;
    page(lead, PG_OSC1)[1] = 64;
    page(lead, PG_FLT1)[1] = 84;
    page(lead, PG_FLT1)[2] = 14;
    page(lead, PG_FLT1)[5] = 16;
    page(lead, PG_AMP)[0] = 2;
    page(lead, PG_AMP)[1] = 56;
    page(lead, PG_AMP)[2] = 64;
    page(lead, PG_AMP)[3] = 30;
    lead.send[DELAY] = 44;
    lead.send[REVERB] = 18;
    put(pj, 0, bass, 1, -27);              // -2.7 dB
    put(pj, {3, 4, 5, 6}, lead, 1, -152);  // -15.2 dB: lane 4 the lead, lane 5 the bleeps, 6 and 7 silent copies
    put(pj, {1, 2, 7, 8, 9}, drums(), 2, kDb100);
    sampled(pj, 1, RIM, 74);
    sampled(pj, 2, CONGA, 96);
    sampled(pj, 7, KICK_808, 120);
    sampled(pj, 8, SNARE, 92);
    sampled(pj, 9, HAT_CLOSED, 84, true);
    pj.fx.delay[1] = 94;             // a dotted eighth
    pj.fx.delay[2] = 54;

    for (int i = 0; i < 4; ++i) {
        Ground& g = pj.grounds[i];
        const bool fill = i == 3;
        for (const int l : {1, 2, 7, 8, 9}) drumLane(g, l);
        rhythm(g, 7, fill ? "x.......x......." : "x.....x...x.....");
        rhythm(g, 8, "....x.......x...");
        lock(g, 8, 12, smp(PG_SMP, 4), -3);
        rhythm(g, 9, "x.o.x.o.x.o.x.o.");
        for (int k = 0; k < cap::kStepsPerBar / 2; ++k) lock(g, 9, k * 2, smp(PG_SAMP, 1), k % 2 ? 16 : 30);
        rhythm(g, 1, "...x..x....x..x.");
        for (const int k : {3, 11}) lock(g, 1, k, smp(PG_SMP, 4), k == 3 ? 0 : 5);
        send(g, 1, 14, DELAY, 80);
        if (fill) maschineConga(g, 2);

        maschineBass(g, 0, i > 1);
        if (i > 0) maschineBleeps(g, 4);
        if (i == 2 || i == 3) maschineLead(g, 3);
        fitBars(g);
    }
    refreshIdle(pj);
}

// ---- DEMO V0: A minor at 116, the performable demo set as far as the model before the cutover could play it (research/demo-plan.md section 3). Four
// two-bar Grounds: an opening, a build, a peak and a break with no kick, played OPEN 4, BUILD 4, PEAK 4, BREAK 2, PEAK 2 passes, so a scripted
// play-through (tests/demo/demo_v0.script) has an arc to judge. The hats and percussion are Euclid lanes, so FILL has something to lift. D02's set
// replaces it; until then it is the play-through's acceptance input. It is not on the PROJECT screen's factory list: the play-through and the
// board's session runner load it by makeDemoV0.
enum { OPEN, BUILD, PEAK, BREAK };

void demoBass(Ground& g, int lane, bool open) {      // i, i, VI, VII over the Ground's two bars
    static const int8_t kNotes[] = {0, 0, 12, 0, 0, 12, -4, -4, 8, -2, -2, 10};
    g.lanes[lane].root = 33;
    gate(g, lane, 12);
    rhythm(g, lane, "x..x..x.x..x..x.x..x..x.x..x..x.");
    int k = 0;
    for (int i = 0; i < g.lanes[lane].len; ++i) if (stepOn(stepAt(g, lane, i))) stepAt(g, lane, i).note = kNotes[(k++) % 12];
    for (int i = 0; i < g.lanes[lane].len; i += 4) lock(g, lane, i, cat(PG_FLT1, 1), (open ? 60 : 40) + (i % 16) * (open ? 3 : 1));
}

void demoStab(Ground& g, int lane, bool longTail) {
    g.lanes[lane].root = 57;
    gate(g, lane, longTail ? 90 : 10);
    rhythm(g, lane, longTail ? "x..............................." : "......x.........x.....x.........");
    for (int i = 0; i < g.lanes[lane].len; ++i) if (stepOn(stepAt(g, lane, i))) chord(g, lane, i, kChordMin);
    if (longTail) { send(g, lane, 0, REVERB, 100); return; }
    stepAt(g, lane, 16).note = -4;                   // the second bar's chord moves with the bass
    stepAt(g, lane, 22).note = -2;
    send(g, lane, 22, DELAY, 90);                    // the last one into the delay
}

void demoV0(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "DEMO V0");
    pj.bpm = 116;
    pj.swing = 0;

    Patch bass = synth(2);
    page(bass, PG_OSC1)[0] = 2;
    page(bass, PG_FLT1)[0] = 4;      // LADDER
    page(bass, PG_FLT1)[1] = 44;
    page(bass, PG_FLT1)[2] = 50;
    page(bass, PG_FLT1)[5] = 60;
    page(bass, PG_AMP)[0] = 0;
    page(bass, PG_AMP)[1] = 34;
    page(bass, PG_AMP)[2] = 20;
    page(bass, PG_AMP)[3] = 14;
    Patch stab = synth(1);
    page(stab, PG_OSC1)[0] = 2;
    page(stab, PG_OSC2)[0] = 2;
    page(stab, PG_OSC2)[6] = 96;
    page(stab, PG_FLT1)[1] = 72;
    page(stab, PG_FLT1)[2] = 30;
    page(stab, PG_AMP)[0] = 0;
    page(stab, PG_AMP)[1] = 30;
    page(stab, PG_AMP)[2] = 30;
    page(stab, PG_AMP)[3] = 40;
    stab.send[DELAY] = 30;
    stab.send[REVERB] = 40;
    Patch kit = drums();
    kit.send[REVERB] = 12;
    put(pj, 0, bass, 1, -26);              // -2.6 dB
    put(pj, {3, 5, 6}, stab, 1, -105);     // -10.5 dB: lane 4 plays it; 6 and 7 hold silent copies
    put(pj, {1, 2, 4, 7, 8, 9}, kit, 2, kDb100);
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
        if (i != BREAK) rhythm(g, 7, "x...x...x...x...");
        if (i == BUILD || i == PEAK) rhythm(g, 8, "....x.......x...");
        send(g, 8, 12, REVERB, 60);

        euclid(g, 9, 16, i == BREAK ? 3 : i == OPEN ? 4 : 6, 2);
        if (i == PEAK) for (const int k : {6, 14}) { lock(g, 9, k, smp(PG_SMP, 0), HAT_OPEN); lock(g, 9, k, smp(PG_SMP, 7), 84); }

        euclid(g, 1, 16, i == OPEN ? 0 : 5, 3);
        euclid(g, 2, 16, i == PEAK ? 7 : 0, 1);
        for (int k = 0; k < cap::kStepsPerBar; ++k) lock(g, 2, k, smp(PG_SMP, 4), (k * 5) % 12 - 5);   // a drum that plays the tune

        if (i == BREAK) rhythm(g, 4, "x...............");

        if (i != BREAK) demoBass(g, 0, i == PEAK);
        else g.lanes[0].len = 32;    // the Ground keeps its two bars with the bass out
        if (i != OPEN) demoStab(g, 3, i == BREAK);
        fitBars(g);
    }
    refreshIdle(pj);
}

const char* const kFactoryNames[kFactoryProjects] = {"DEMO", "TECHNO", "MASCHINE"};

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
        Patch s = synth(i == 0 ? 2 : 1);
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
        rhythm(g, i, "xxxxxxxxxxxxxxxx", kNotes);
        for (int k = 0; k < cap::kStepsPerBar; k += 2) lock(g, i, k, cat(PG_FLT1, 1), 40 + k * 5);   // half the steps: a locked cutoff, so a note-on builds its own patch
    }
    for (int j = 0; j < kStressDrums; ++j) {
        drumLane(g, 6 + j);
        rhythm(g, 6 + j, "xxxxxxxxxxxxxxxx");
        for (int k = 0; k < cap::kStepsPerBar; k += 2) lock(g, 6 + j, k, smp(PG_SAMP, 1), 20 + k * 4);
    }
    refreshIdle(pj);
}

// The board's voice-count stress (K6): the stress scene asking for more voices than the pool holds (cap::kVoices). The six synth lanes take 4 voices
// each and hold every note (gate 127), and lanes 1-3 play a minor triad on every step, so the pool fills and steals each 16th.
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

const char* factoryProjectName(int i) { return kFactoryNames[i]; }

void makeFactoryProject(int i, Project& pj) {
    switch (i) {
        case 1: makeTechno(pj); break;
        case 2: makeMaschine(pj); break;
        default: makeDefaultProject(pj); strcpy(pj.name, kFactoryNames[0]); break;
    }
}

void makeDemoV0(Project& pj) { demoV0(pj); }

// The cutover's exact scene (X04 #138): DEMO's sounds and rhythms on Ground 1, one lane per sound of the model before the cutover (lanes 8 to 10 empty
// and muted), every level at 0 dB, and a chord, a strum, a tap, dice, a cutoff lock, a send lock, a sample lock, sends, an amp, a chorus send and a
// sliced sampler lane (its slices: tests/audio, exact-v10). Its render did not move through the type flip, and its golden pins it since.
void makeExactScene(Project& pj) {
    makeDefaultProject(pj);
    Patch a = synth(2), b = synth(1), d = drums();
    applyPreset(pages(a.s), kBootSounds[0]);
    applyPreset(pages(b.s), kBootSounds[1]);
    page(b, PG_FLT1)[1] = 96;
    a.send[REVERB] = 60;                   // A to the reverb
    d.send[DELAY] = 50;                    // the drums to the delay
    Patch a2 = a, b2 = b;
    page(a2, PG_FLT1)[1] = 70;             // (so a copy does not sound like its source)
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
    stepAt(g, 0, 2).flags |= kStepOn;
    for (int j = 0; j < kOldSteps; ++j) {
        lock(g, 1, j, cat(PG_FLT1, 1), 20 + 5 * (j % 8));
        send(g, 3, j, REVERB, 110);
        if (j % 2) stepAt(g, 4, j).prob = 60;
        lock(g, 6, j, smp(PG_SLC, SLC_SLICE), j % 4);
    }
    lock(g, 2, 8, smp(PG_SMP, 0), 4);
    refreshIdle(pj);
}

}  // namespace app
