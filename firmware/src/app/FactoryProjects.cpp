// The projects that come with the firmware. They are made here rather than kept on the card, so they are there on any card and nothing can overwrite them: loading
// one gives a project like any other, to change and save to a slot. Both new ones use only the built-in samples and show what a p-lock can do: read the locks below
// next to the same lanes without them, in the sound as well as here.
#include <string.h>

#include <initializer_list>

#include "app/Model.h"
#include "app/Params.h"
#include "app/Theory.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Registry.h"
#include "worlds/Sandpile.h"

namespace app {
namespace legacy {

void makeNewProject(Project& pj) {
    makeDefaultProject(pj);
    strcpy(pj.name, "NEW PROJECT");
    for (Pattern& p : pj.patterns)
        for (Lane& l : p.lanes) emptyLane(l);
    pj.songs[0].nRows = 0;
    refreshIdleParts(pj);
}

namespace {

enum Sample { KICK_808, KICK_PUNCH, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, CRASH, CONGA, TOM, BASS_STAB, SWEEP };
const int kChordMin = 2;

// A rhythm as it reads: x a hit, X an accent, o a quiet one, . nothing. Its length is the lane's.
void rhythm(Lane& l, const char* hits, const int8_t* notes = nullptr) {
    l.n = (uint8_t)strlen(hits);
    int next = 0;
    for (int i = 0; i < l.n; ++i) {
        if (hits[i] == '.') continue;
        l.st[i].ov = 1;
        l.st[i].vel = hits[i] == 'X' ? 127 : hits[i] == 'o' ? 64 : 100;
        if (notes) l.st[i].note = notes[next++];
    }
}
void lock(Lane& l, int step, int page, int param, int value) { l.st[step].setLock(lockKey(page, param), (int16_t)value); }

// Lanes on the sampler: a lane's own sample, played out to its end
void sampled(Lane& l, int sample, int level = 110) {
    l.part = 2;
    l.gate = 127;
    for (Step& s : l.st) s.gate = 127;
    l.smpParam(PG_SMP, 0) = (int16_t)sample;
    l.smpParam(PG_SMP, 7) = (int16_t)level;
}

void synthPart(Part& p, int voices) {
    defaultSynthPages(p.pages);
    p.voices = (uint8_t)voices;
    p.preset = -1;
}

void song(Project& pj, const SongRow* rows, int n) {
    for (int i = 0; i < n; ++i) pj.songs[0].rows[i] = rows[i];
    pj.songs[0].nRows = (uint8_t)n;
}

// ---- TECHNO: F minor at 132. One acid line, one chord stab, the rest drums, and all the movement in locks.
void technoAcid(Lane& l, int lowest, int highest) {
    static const int8_t kNotes[] = {0, 0, 12, 0, 3, 0, -2, 0, 12, 0, 7, 3};
    l.root = 41;
    l.gate = 14;
    for (Step& s : l.st) s.gate = 14;
    rhythm(l, "X.xxX.xxX.xxX.xx", kNotes);
    int k = 0;
    for (int i = 0; i < l.n; ++i) {                  // the filter opens over the bar, and shuts on the last hits
        if (!l.st[i].ov) continue;
        const int up = i < 12 ? i : 2 * (15 - i);
        lock(l, i, PG_FLT1, 1, lowest + (highest - lowest) * up / 12);
        if (++k % 4 == 0) lock(l, i, PG_FLT1, 2, 118);   // and every fourth hit screams
    }
    lock(l, 10, PG_FXSEND, 0, 90);                   // one note thrown into the delay
}

void technoStab(Lane& l, bool open) {
    l.root = 53;
    l.gate = 10;
    for (Step& s : l.st) s.gate = 10;
    rhythm(l, "x..x..x.........");
    for (const int i : {0, 3, 6}) l.st[i].chord = kChordMin;
    lock(l, 0, PG_FLT1, 1, open ? 74 : 58);
    lock(l, 3, PG_FLT1, 1, open ? 88 : 66);
    lock(l, 6, PG_FLT1, 1, open ? 104 : 76);
    lock(l, 6, PG_FXSEND, 1, 90);                    // the last one rings out
    lock(l, 6, PG_AMP, 1, 62);
}

void technoHats(Lane& l, bool open) {
    rhythm(l, "oxooXxoooxooXxoo");
    for (int i = 0; i < l.n; ++i) lock(l, i, PG_SAMP, 1, 18 + (i % 4) * 14);   // tight to loose over each beat
    if (!open) return;
    for (const int i : {6, 14}) {
        lock(l, i, PG_SMP, 0, HAT_OPEN);             // the closed hat's lane plays the open one here
        lock(l, i, PG_SMP, 7, 90);
    }
}

void technoRim(Lane& l) {
    rhythm(l, "..x..x....x..x.x");
    static const struct { int step, pitch; } kTune[] = {{2, 0}, {5, 3}, {10, -2}, {13, 7}, {15, 12}};
    for (const auto& t : kTune) lock(l, t.step, PG_SMP, 4, t.pitch);
    lock(l, 13, PG_FXSEND, 0, 100);
}

void makeTechno(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "TECHNO");
    pj.bpm = 132;
    pj.swing = 0;

    Part& acid = pj.parts[0];
    synthPart(acid, 1);
    acid.pages[PG_OSC1][0] = 2;
    acid.pages[PG_FLT1][0] = 5;      // ACID
    acid.pages[PG_FLT1][1] = 40;
    acid.pages[PG_FLT1][2] = 88;
    acid.pages[PG_FLT1][3] = 30;
    acid.pages[PG_FLT1][5] = 74;
    acid.pages[PG_AMP][0] = 0;
    acid.pages[PG_AMP][1] = 34;
    acid.pages[PG_AMP][2] = 0;
    acid.pages[PG_AMP][3] = 14;
    Part& stab = pj.parts[1];
    synthPart(stab, 3);
    stab.pages[PG_OSC1][0] = 2;
    stab.pages[PG_OSC2][0] = 2;
    stab.pages[PG_OSC2][6] = 96;
    stab.pages[PG_OSC2][4] = 0;
    stab.pages[PG_OSC2][5] = 9;
    stab.pages[PG_FLT1][1] = 70;
    stab.pages[PG_FLT1][2] = 36;
    stab.pages[PG_FLT1][5] = 30;
    stab.pages[PG_AMP][0] = 0;
    stab.pages[PG_AMP][1] = 30;
    stab.pages[PG_AMP][2] = 0;
    stab.pages[PG_AMP][3] = 26;
    acid.level = 127;
    acid.pages[PG_AMP][5] = 127;
    stab.level = 50;
    pj.parts[2].voices = 7;
    pj.fx.delay[1] = 92;             // a dotted eighth
    pj.fx.delay[2] = 62;
    pj.fx.send[0][0] = 18;
    pj.fx.send[1][0] = 52;
    pj.fx.send[1][1] = 34;
    pj.fx.send[2][1] = 10;

    for (int i = 0; i < 4; ++i) {
        Pattern& p = pj.patterns[i];
        const bool lastBars = i == 3;
        Lane& kick = p.lanes[7];
        sampled(kick, KICK_PUNCH, 120);
        rhythm(kick, lastBars ? "x...x...x...x.oo" : "x...x...x...x...");
        lock(kick, 12, PG_SMP, 4, lastBars ? -5 : 0);
        if (lastBars) { lock(kick, 14, PG_SMP, 4, 3); lock(kick, 15, PG_SMP, 4, 7); }

        Lane& clap = p.lanes[8];
        sampled(clap, CLAP, 96);
        rhythm(clap, "....x.......x...");
        lock(clap, 12, PG_FXSEND, 1, 70);

        sampled(p.lanes[9], HAT_CLOSED, 88);
        p.lanes[9].smpParam(PG_SAMP, 7) = 1;
        technoHats(p.lanes[9], i > 0);

        sampled(p.lanes[1], RIM, 78);
        if (i > 0) technoRim(p.lanes[1]);
        sampled(p.lanes[2], SWEEP, 70);
        if (lastBars) rhythm(p.lanes[2], "x...............");

        if (i > 0) technoAcid(p.lanes[0], i == 1 ? 28 : 34, i == 1 ? 58 : 96);
        if (i > 1) technoStab(p.lanes[3], i == 3);
    }
    const SongRow rows[] = {{0, 2}, {1, 4}, {2, 4}, {3, 1}, {1, 2}, {2, 4}, {3, 1}};
    song(pj, rows, sizeof rows / sizeof rows[0]);
    refreshIdleParts(pj);
}

// ---- MASCHINE: A minor at 124, straight as a ruler. A sequenced bass, a clean lead, bleeps and pitched percussion; the bleeps are the lead's own part, turned into
// something else by nothing but locks.
void maschineBass(Lane& l, bool open) {
    static const int8_t kNotes[] = {0, 0, 12, 0, -5, -2, 0, 3};
    l.root = 33;
    l.gate = 16;
    for (Step& s : l.st) s.gate = 16;
    rhythm(l, "x.x.x.x.x.x.x.x.", kNotes);
    for (int i = 0; i < 8; ++i) lock(l, i * 2, PG_FLT1, 1, (open ? 56 : 42) + (i % 4) * (open ? 12 : 6));   // stepping up, like a hand on a sequencer's knob
}

void maschineLead(Lane& l) {
    static const int8_t kNotes[] = {0, 3, 5, 7, 12, 10, 7, 5, 3, 5};
    l.root = 57;
    l.gate = 70;
    for (Step& s : l.st) s.gate = 70;
    rhythm(l, "x...x.x.x...x...x...x.x.x...x.x.", nullptr);
    int k = 0;
    for (int i = 0; i < l.n; ++i) if (l.st[i].ov) { l.st[i].note = kNotes[k < 10 ? k : 9]; ++k; }
    lock(l, 8, PG_OSC1, 2, 96);                      // the same oscillator, hollow
    lock(l, 16, PG_OSC1, 3, 1);                      // an octave up, for one note
    lock(l, 16, PG_AMP, 1, 90);
    lock(l, 24, PG_OSC1, 2, 96);
    lock(l, 30, PG_FXSEND, 0, 110);                  // and the last one walks off into the delay
}

void maschineBleeps(Lane& l) {
    static const int8_t kNotes[] = {0, 7, 12, 3, 7, 0, 12, 10, 7, 3};
    l.root = 81;
    l.gate = 6;
    for (Step& s : l.st) s.gate = 6;
    rhythm(l, "x.xxx.x.x.xxx.x.", kNotes);
    bool left = true;
    int k = 0;
    for (int i = 0; i < l.n; ++i) {
        if (!l.st[i].ov) continue;
        lock(l, i, PG_AMP, 1, 12);                   // short, where the lead is long
        lock(l, i, PG_AMP, 2, 0);
        lock(l, i, PG_AMP, 3, 8);
        lock(l, i, PG_AMP, 6, left ? 28 : 100);      // left, right, left
        lock(l, i, PG_FLT1, 1, 62 + (k % 5) * 12);
        left = !left;
        ++k;
    }
}

void maschineConga(Lane& l) {
    rhythm(l, "x.x.xx.xx.x.x.x.");
    static const struct { int step, pitch; } kTune[] = {{0, -5}, {2, -5}, {4, 0}, {5, 0}, {7, 3}, {8, 3}, {10, 7}, {12, 10}, {14, 12}};
    for (const auto& t : kTune) lock(l, t.step, PG_SMP, 4, t.pitch);   // a drum that plays the tune
}

void makeMaschine(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "MASCHINE");
    pj.bpm = 124;
    pj.swing = 0;

    Part& bass = pj.parts[0];
    synthPart(bass, 1);
    bass.pages[PG_OSC1][0] = 3;
    bass.pages[PG_FLT1][0] = 4;      // LADDER
    bass.pages[PG_FLT1][1] = 48;
    bass.pages[PG_FLT1][2] = 40;
    bass.pages[PG_FLT1][5] = 56;
    bass.pages[PG_AMP][0] = 0;
    bass.pages[PG_AMP][1] = 36;
    bass.pages[PG_AMP][2] = 30;
    bass.pages[PG_AMP][3] = 16;
    Part& lead = pj.parts[1];
    synthPart(lead, 3);
    lead.pages[PG_OSC1][0] = 3;
    lead.pages[PG_OSC1][1] = 64;
    lead.pages[PG_FLT1][1] = 84;
    lead.pages[PG_FLT1][2] = 14;
    lead.pages[PG_FLT1][5] = 16;
    lead.pages[PG_AMP][0] = 2;
    lead.pages[PG_AMP][1] = 56;
    lead.pages[PG_AMP][2] = 64;
    lead.pages[PG_AMP][3] = 30;
    bass.level = 118;
    lead.level = 28;
    pj.parts[2].voices = 6;
    pj.fx.delay[1] = 94;             // a dotted eighth
    pj.fx.delay[2] = 54;
    pj.fx.send[1][0] = 44;
    pj.fx.send[1][1] = 18;

    for (int i = 0; i < 4; ++i) {
        Pattern& p = pj.patterns[i];
        const bool fill = i == 3;
        Lane& kick = p.lanes[7];
        sampled(kick, KICK_808, 120);
        rhythm(kick, fill ? "x.......x......." : "x.....x...x.....");
        Lane& snare = p.lanes[8];
        sampled(snare, SNARE, 92);
        rhythm(snare, "....x.......x...");
        lock(snare, 12, PG_SMP, 4, -3);
        Lane& hat = p.lanes[9];
        sampled(hat, HAT_CLOSED, 84);
        hat.smpParam(PG_SAMP, 7) = 1;
        rhythm(hat, "x.o.x.o.x.o.x.o.");
        for (int k = 0; k < 8; ++k) lock(hat, k * 2, PG_SAMP, 1, k % 2 ? 16 : 30);
        Lane& rim = p.lanes[1];
        sampled(rim, RIM, 74);
        rhythm(rim, "...x..x....x..x.");
        for (const int k : {3, 11}) lock(rim, k, PG_SMP, 4, k == 3 ? 0 : 5);
        lock(rim, 14, PG_FXSEND, 0, 80);
        sampled(p.lanes[2], CONGA, 96);
        if (fill) maschineConga(p.lanes[2]);

        maschineBass(p.lanes[0], i > 1);
        if (i > 0) maschineBleeps(p.lanes[4]);
        if (i == 2 || i == 3) maschineLead(p.lanes[3]);
    }
    const SongRow rows[] = {{0, 2}, {1, 2}, {2, 4}, {3, 1}, {1, 2}, {2, 4}, {3, 1}};
    song(pj, rows, sizeof rows / sizeof rows[0]);
    refreshIdleParts(pj);
}

// ---- DEMO V0: A minor at 116, the performable demo set as far as today's model can play it (research/demo-plan.md section 3). Thirty-two bars:
// an opening, a build, a peak, a break with no kick and a return, so a scripted play-through (tests/demo/demo_v0.script) has an arc to judge. The
// hats and percussion are Euclid lanes, so FILL (today: hits doubled while held) has something to lift. The redesign's demo replaces this one at the
// cutover; until then it is the play-through's acceptance input. It is not on the PROJECT screen's factory list: the play-through and the board's
// session runner load it by makeDemoV0.
void demoBass(Lane& l, bool open) {                  // i, i, VI, VII over the pattern's two bars
    static const int8_t kNotes[] = {0, 0, 12, 0, 0, 12, -4, -4, 8, -2, -2, 10};
    l.part = 0;
    l.root = 33;
    l.gate = 12;
    for (Step& s : l.st) s.gate = 12;
    rhythm(l, "x..x..x.x..x..x.x..x..x.x..x..x.", nullptr);
    int k = 0;
    for (int i = 0; i < l.n; ++i) if (l.st[i].ov) l.st[i].note = kNotes[(k++) % 12];
    for (int i = 0; i < l.n; i += 4) lock(l, i, PG_FLT1, 1, (open ? 60 : 40) + (i % 16) * (open ? 3 : 1));
}

void demoStab(Lane& l, bool longTail) {
    l.part = 1;
    l.root = 57;
    l.gate = longTail ? 90 : 10;
    for (Step& s : l.st) s.gate = l.gate;
    rhythm(l, longTail ? "x..............................." : "......x.........x.....x.........");
    for (int i = 0; i < l.n; ++i) if (l.st[i].ov) l.st[i].chord = kChordMin;
    if (longTail) { lock(l, 0, PG_FXSEND, 1, 100); return; }
    l.st[16].note = -4;                              // the second bar's chord moves with the bass
    l.st[22].note = -2;
    lock(l, 22, PG_FXSEND, 0, 90);                   // the last one into the delay
}

void demoEuclid(Lane& l, int sample, int level, int hits, int rotate) {
    sampled(l, sample, level);
    l.n = 16;
    l.k = (uint8_t)hits;
    l.r = (uint8_t)rotate;
    l.eu = 1;
}

void demoV0(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "DEMO V0");
    pj.bpm = 116;
    pj.swing = 0;

    Part& bass = pj.parts[0];
    synthPart(bass, 1);
    bass.pages[PG_OSC1][0] = 2;
    bass.pages[PG_FLT1][0] = 4;      // LADDER
    bass.pages[PG_FLT1][1] = 44;
    bass.pages[PG_FLT1][2] = 50;
    bass.pages[PG_FLT1][5] = 60;
    bass.pages[PG_AMP][0] = 0;
    bass.pages[PG_AMP][1] = 34;
    bass.pages[PG_AMP][2] = 20;
    bass.pages[PG_AMP][3] = 14;
    Part& stab = pj.parts[1];
    synthPart(stab, 3);
    stab.pages[PG_OSC1][0] = 2;
    stab.pages[PG_OSC2][0] = 2;
    stab.pages[PG_OSC2][6] = 96;
    stab.pages[PG_FLT1][1] = 72;
    stab.pages[PG_FLT1][2] = 30;
    stab.pages[PG_AMP][0] = 0;
    stab.pages[PG_AMP][1] = 30;
    stab.pages[PG_AMP][2] = 30;
    stab.pages[PG_AMP][3] = 40;
    bass.level = 120;
    stab.level = 48;
    pj.parts[2].voices = 7;
    pj.fx.delay[1] = 92;             // a dotted eighth
    pj.fx.delay[2] = 58;
    pj.fx.send[1][0] = 30;
    pj.fx.send[1][1] = 40;
    pj.fx.send[2][1] = 12;

    enum { OPEN, BUILD, PEAK, BREAK };
    for (int i = OPEN; i <= BREAK; ++i) {
        Pattern& p = pj.patterns[i];
        Lane& kick = p.lanes[7];
        sampled(kick, KICK_PUNCH, 120);
        if (i != BREAK) rhythm(kick, "x...x...x...x...");

        Lane& clap = p.lanes[8];
        sampled(clap, CLAP, 96);
        if (i == BUILD || i == PEAK) rhythm(clap, "....x.......x...");
        lock(clap, 12, PG_FXSEND, 1, 60);

        demoEuclid(p.lanes[9], HAT_CLOSED, 86, i == BREAK ? 3 : i == OPEN ? 4 : 6, 2);
        p.lanes[9].smpParam(PG_SAMP, 7) = 1;
        if (i == PEAK) for (const int k : {6, 14}) { lock(p.lanes[9], k, PG_SMP, 0, HAT_OPEN); lock(p.lanes[9], k, PG_SMP, 7, 84); }

        demoEuclid(p.lanes[1], RIM, 76, i == OPEN ? 0 : 5, 3);
        demoEuclid(p.lanes[2], CONGA, 92, i == PEAK ? 7 : 0, 1);
        for (int k = 0; k < 16; ++k) lock(p.lanes[2], k, PG_SMP, 4, (k * 5) % 12 - 5);   // a drum that plays the tune

        sampled(p.lanes[4], SWEEP, 64);
        if (i == BREAK) rhythm(p.lanes[4], "x...............");

        if (i != BREAK) demoBass(p.lanes[0], i == PEAK);
        else { p.lanes[0].part = 0; p.lanes[0].n = 32; }   // the pattern keeps its two bars with the bass out
        if (i != OPEN) demoStab(p.lanes[3], i == BREAK);
        else p.lanes[3].part = 1;
    }
    const SongRow rows[] = {{OPEN, 4}, {BUILD, 4}, {PEAK, 4}, {BREAK, 2}, {PEAK, 2}};   // two bars a pass: 8 + 8 + 8 + 4 + 4
    song(pj, rows, sizeof rows / sizeof rows[0]);
    pj.songs[0].loop = 0;            // the set ends
    refreshIdleParts(pj);
}

const char* const kFactoryNames[kFactoryProjects] = {"DEMO", "TECHNO", "MASCHINE"};

}  // namespace

// The CPU stress scene of instrument-design.md §8.1 (a board session's run, board/Session.h): six synth lanes on A, B, D-G at one voice and
// four sample lanes on C, every 16th at 140 BPM, half the steps locked, delay and reverb on every part. Not on the factory list.
void makeStressProject(Project& pj) {
    makeNewProject(pj);
    strcpy(pj.name, "STRESS");
    pj.bpm = 140;
    pj.swing = 0;
    static const int kSynth[6] = {0, 1, 3, 4, 5, 6};
    static const int8_t kNotes[16] = {0, 3, 7, 10, 12, 10, 7, 3, 0, 5, 7, 12, 15, 12, 7, 5};
    for (const int part : kSynth) synthPart(pj.parts[part], 1);
    pj.parts[2].voices = 4;
    Pattern& p = pj.patterns[0];
    for (int i = 0; i < 6; ++i) {
        Lane& l = p.lanes[i];
        l.part = (uint8_t)kSynth[i];
        l.root = (uint8_t)(36 + i * 7);
        l.gate = 12;
        for (Step& st : l.st) st.gate = 12;
        rhythm(l, "xxxxxxxxxxxxxxxx", kNotes);
        for (int k = 0; k < 16; k += 2) lock(l, k, PG_FLT1, 1, 40 + k * 5);   // half the steps: a locked cutoff, so a note-on builds its own patch
    }
    static const int kDrums[4] = {KICK_808, SNARE, HAT_CLOSED, CONGA};
    for (int j = 0; j < 4; ++j) {
        Lane& l = p.lanes[6 + j];
        sampled(l, kDrums[j], 100);
        rhythm(l, "xxxxxxxxxxxxxxxx");
        for (int k = 0; k < 16; k += 2) lock(l, k, PG_SAMP, 1, 20 + k * 4);
    }
    for (int part = 0; part < kSounds; ++part) {
        pj.fx.send[part][0] = 40;   // delay
        pj.fx.send[part][1] = 40;   // reverb
    }
    refreshIdleParts(pj);
}

const char* factoryProjectName(int i) { return kFactoryNames[i]; }

void makeDemoV0(Project& pj) { demoV0(pj); }

// The cutover's exact scene (X04 #138): DEMO's sounds and rhythms on pattern 0 with one lane per part (lane i plays part i; lanes 8 to 10
// empty and muted), every level at 127, and a chord, a strum, a tap, dice, a cutoff lock, a send lock, a sample lock, sends, an amp, a
// chorus send and a sliced sampler lane (its slices: tests/audio, exact-v10). It renders bit-identically before and after the type flip.
void makeExactScene(Project& pj) {
    makeDefaultProject(pj);
    pj.parts[3] = pj.parts[0];
    pj.parts[4] = pj.parts[1];
    pj.parts[5] = pj.parts[2];
    pj.parts[6] = pj.parts[2];
    pj.parts[3].pages[PG_FLT1][1] = 70;   // (so a copy does not sound like its source)
    for (Part& p : pj.parts) p.level = 127;
    const Pattern demo = pj.patterns[0];
    Pattern& pt = pj.patterns[0];
    static const int8_t kFrom[kLanes] = {0, 3, 7, 1, 4, 8, 9, -1, -1, -1};   // DEMO's lane each lane takes
    for (int i = 0; i < kLanes; ++i) {
        Lane& l = pt.lanes[i];
        l = demo.lanes[kFrom[i] < 0 ? 0 : kFrom[i]];
        if (kFrom[i] < 0) { emptyLane(l); l.mute = 1; l.part = 0; }
        else l.part = (uint8_t)i;
        l.level = 127;
    }
    pt.lanes[0].st[0].chord = 3;
    pt.lanes[0].st[0].inv = 1;
    pt.lanes[0].st[4].chord = 2;
    pt.lanes[0].st[4].strum = 30;
    pt.lanes[0].st[4].vel = 70;
    pt.lanes[0].st[2].ov = 1;
    for (int j = 0; j < kMaxSteps; ++j) {
        pt.lanes[1].st[j].setLock(lockKey(PG_FLT1, 1), (int16_t)(20 + 5 * (j % 8)));
        pt.lanes[3].st[j].setLock(lockKey(PG_FXSEND, 1), 110);
        if (j % 2) pt.lanes[4].st[j].prob = 60;
        pt.lanes[6].st[j].setLock(lockKey(PG_SLC, SLC_SLICE), (int16_t)(j % 4));
    }
    pt.lanes[2].st[8].setLock(lockKey(PG_SMP, 0), 4);
    pt.lanes[6].smpParam(PG_SLC, SLC_MODE) = SLICE_STEP;
    pj.fx.send[0][1] = 60;   // part A to the reverb
    pj.fx.send[2][0] = 50;   // the drums to the delay
    pj.fx.send[4][2] = 40;   // part E to the chorus
    pj.fx.amp[1][0] = 2;     // part B through an amp
    pj.fx.amp[1][1] = 90;
    refreshIdleParts(pj);
}

void makeFactoryProject(int i, Project& pj) {
    switch (i) {
        case 1: makeTechno(pj); break;
        case 2: makeMaschine(pj); break;
        default: makeDefaultProject(pj); strcpy(pj.name, kFactoryNames[0]); break;
    }
}

}  // namespace legacy

// The builders on the v10 model: today's, through the cutover's bridge (v10::fromLegacy) until X06 regenerates the content. The legacy project
// is on the heap for the moment it takes (the SDRAM heap on the board; never from the audio interrupt).
namespace {
template <class Build> void throughLegacy(Project& pj, Build build) {
    legacy::Project* old = new legacy::Project;
    build(*old);
    v10::fromLegacy(*old, pj, engines::paramsOf);
    delete old;
}
}  // namespace

const char* factoryProjectName(int i) { return legacy::factoryProjectName(i); }
void makeFactoryProject(int i, Project& pj) { throughLegacy(pj, [i](legacy::Project& o) { legacy::makeFactoryProject(i, o); }); }
void makeDefaultProject(Project& pj) { throughLegacy(pj, [](legacy::Project& o) { legacy::makeDefaultProject(o); }); }
void makeNewProject(Project& pj) { throughLegacy(pj, [](legacy::Project& o) { legacy::makeNewProject(o); }); }
void makeDemoV0(Project& pj) { throughLegacy(pj, [](legacy::Project& o) { legacy::makeDemoV0(o); }); }
void makeStressProject(Project& pj) { throughLegacy(pj, [](legacy::Project& o) { legacy::makeStressProject(o); }); }
void makeExactScene(Project& pj) { throughLegacy(pj, [](legacy::Project& o) { legacy::makeExactScene(o); }); }

// ---- THE DEMO SET (D02 #177): the performable set's skeleton on the v10 model (research/demo-plan.md section 1; the demo deputy writes it).
// Ten lanes, one sound each: 1 KICK, 2 CLAP (Drum); 3 HAT, 4 RIDE (Metal); 5 PERC (sampler); 6 TOM (Modal); 7 BASS, 8 STAB (Cathode);
// 9 BELL (FM); 10 AIR (sampler). Four 4-bar Grounds: 1 "loose" 100 swung, 1b "build" 116, 2 "break" (no kick, the relative major's chords),
// 3 "tight" 124 straight. World A is Fireflies (HAT both ways, RIDE, BELL), world B Sandpile (PERC the trickle, TOM the avalanches); a lane
// on a world plays nothing until worlds are wired into lanes (W00), and HAT plays its steps meanwhile. The lanes the set brings in later
// start muted. Cathode and sampler sounds come from DEMO V0 (lanes 1, 2, 4, 5 there) until those engines are registry rows (X04 phase 2).
// Boot loads it when there is no project (L17). D03 and D04 grow it; the script is tests/play/scripts/demo.play.
namespace {
enum DemoLane { D_KICK, D_CLAP, D_HAT, D_RIDE, D_PERC, D_TOM, D_BASS, D_STAB, D_BELL, D_AIR, kDemoLanes };
static_assert(kDemoLanes == cap::kLanes, "the set has a sound on every lane");
enum DemoGround { G_LOOSE, G_BUILD, G_BREAK, G_TIGHT, kDemoGrounds };
constexpr int kDemoBars = 4;                 // PRINT needs a phrase: 64-step lanes
constexpr int kDemoSteps = kDemoBars * cap::kStepsPerBar;
constexpr uint32_t kFirefliesSeed = 0x0F12E5;   // D04 picks it for the seeded Mischief in bar 22
// Sandpile's seed: with "Fill writer" from PLAY, the 16 phrases of a 64-bar run release (cells) 12 11 11 2 10 2 19 9 21 16 3 2 3 1 7 78. The
// first avalanche the set lets you hear (bars 25 to 28) is a real one, the break loads quietly, and the phrase ending bar 64 is the set's
// biggest by 3.7 times (a scan of seeds 1 to 20,000 with the demo deputy's bounds, 2026-12-20). Holds while the world runs on from PLAY.
constexpr uint32_t kSandpileSeed = 4865;
constexpr int kSwing58 = 16, kSwing54 = 8;   // TickClock: an odd 16th starts late by this % of a step (58% and 54% in MPC terms)

template <class P> void engineSound(Sound& s, UnitId engine, const P* presets, int count, const char* name) {
    makeSound(s, engine, engines::paramsOf);
    for (int i = 0; i < count; ++i)
        if (strcmp(presets[i].name, name) == 0) {
            s.preset = (int16_t)i;
            memcpy(s.params, presets[i].v, sizeof presets[i].v);
        }
}

// A rhythm as it reads, repeated over the lane: x a hit, X an accent, o a quiet one, . nothing.
void steps(Ground& g, int lane, const char* hits, int len = kDemoSteps) {
    LaneHead& h = g.lanes[lane];
    h.len = (uint8_t)len;
    const int n = (int)strlen(hits);
    for (int i = 0; i < len; ++i) {
        const char c = hits[i % n];
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        st.flags |= kStepOn;
        st.vel = c == 'X' ? 124 : c == 'o' ? 64 : 100;
    }
}

void onWorld(Ground& g, int lane, int slot, int channel, uint8_t combine = COMB_WORLD) {
    LaneHead& h = g.lanes[lane];
    h.source = SRC_WORLD;
    h.world = (uint8_t)slot;
    h.channel = (uint8_t)channel;
    h.combine = combine;
    h.len = kDemoSteps;
}

// Bass and chords: one root a bar (semitones from the lane's root, inside the project's scale), the hits on `hits`.
void harmony(Ground& g, int lane, const char* hits, const int8_t* roots, bool chords) {
    steps(g, lane, hits);
    for (int i = 0; i < kDemoSteps; ++i) {
        StepCore& st = stepAt(g, lane, i);
        if (!stepOn(st)) continue;
        st.note = roots[i / cap::kStepsPerBar];
        st.gate = g.lanes[lane].gate;
        if (chords) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), (int16_t)legacy::kChordMin);
    }
}

void demoGround(Ground& g, int which) {
    makeGround(g);
    g.bars = kDemoBars;
    g.bpm = which == G_LOOSE ? kFollowBpm : which == G_TIGHT ? 124 : 116;   // Ground 1 follows the project (100, 58%)
    g.swing = which == G_LOOSE ? kFollowSwing : which == G_TIGHT ? 0 : kSwing54;
    WorldSetup& a = g.worlds[0];
    a.type = core::unit::Fireflies;
    static const uint8_t kScattered[] = {64, 44, 0, 127};     // Fireflies' "Scattered" (worlds/Fireflies.cpp; the model links no world code)
    static_assert(sizeof kScattered == sizeof a.knobs, "a world's knobs");
    memcpy(a.knobs, kScattered, sizeof a.knobs);
    a.seed = kFirefliesSeed;
    WorldSetup& b = g.worlds[1];
    b.type = core::unit::Sandpile;
    static const uint8_t kFillWriter[] = {40, 96, 127, 80};   // Sandpile's "Fill writer" (worlds/Sandpile.cpp)
    memcpy(b.knobs, kFillWriter, sizeof b.knobs);
    b.seed = kSandpileSeed;

    static const int8_t kMinor[kDemoBars] = {0, 0, -4, -2};    // i, i, VI, VII
    static const int8_t kMajor[kDemoBars] = {3, -2, 0, -4};    // the relative major: I, V, vi, IV
    const int8_t* roots = which == G_BREAK ? kMajor : kMinor;
    if (which != G_BREAK) steps(g, D_KICK, "X...x...x...x...");
    if (which == G_BUILD || which == G_TIGHT) steps(g, D_CLAP, "....x.......x...");   // Ground 1's are played by hand, then recorded
    steps(g, D_HAT, which == G_LOOSE ? "..x...x...x...x." : which == G_BREAK ? "..o...o...o...x." : "o.x.o.x.o.x.o.xo");
    onWorld(g, D_HAT, 0, 0, COMB_BOTH);
    onWorld(g, D_RIDE, 0, 1);
    onWorld(g, D_PERC, 1, worlds::sandpile::kGrain);
    onWorld(g, D_TOM, 1, worlds::sandpile::kSlip);
    onWorld(g, D_BELL, 0, 2);
    g.lanes[D_BASS].root = 33;   // A1
    g.lanes[D_BASS].gate = 12;
    harmony(g, D_BASS, which == G_BREAK ? "x.......x......." : "x..x..x.x..x..x.", roots, false);
    g.lanes[D_STAB].root = 57;   // A3
    g.lanes[D_STAB].gate = which == G_BREAK ? 90 : 10;
    if (which == G_BUILD) harmony(g, D_STAB, "......x.........", roots, true);
    if (which == G_BREAK) harmony(g, D_STAB, "x...............", roots, true);
    if (which == G_TIGHT) harmony(g, D_STAB, "..x...x...x..x..", roots, true);
    steps(g, D_AIR, "x...............................................................");
}
}  // namespace

void makeDemo(Project& pj) {
    makeDemoV0(pj);   // the Cathode and sampler sounds and the effects; everything else is rebuilt here
    const Sound v0[cap::kLanes] = {pj.sounds[0], pj.sounds[1], pj.sounds[2], pj.sounds[3], pj.sounds[4], pj.sounds[5], pj.sounds[6],
                                   pj.sounds[7], pj.sounds[8], pj.sounds[9]};
    const FxSettings fx = pj.fx;
    struct From { int lane, v0; };   // the sounds that come from DEMO V0, and the lane each was on there
    static const From kFrom[] = {{D_PERC, 1}, {D_BASS, 0}, {D_STAB, 3}, {D_AIR, 4}};
    for (const From& f : kFrom) {
        pj.sounds[f.lane] = v0[f.v0];
        memcpy(pj.fx.amp[f.lane], fx.amp[f.v0], sizeof fx.amp[0]);
        memcpy(pj.fx.send[f.lane], fx.send[f.v0], sizeof fx.send[0]);
    }
    FxSettings fresh;
    defaultFx(fresh);
    using namespace engines;
    engineSound(pj.sounds[D_KICK], core::unit::Drum, drum::kPresets, drum::kPresetCount, "KICK");
    engineSound(pj.sounds[D_CLAP], core::unit::Drum, drum::kPresets, drum::kPresetCount, "CLAP");
    engineSound(pj.sounds[D_HAT], core::unit::Metal, metal::kPresets, metal::kPresetCount, "CLOSED HAT");
    engineSound(pj.sounds[D_RIDE], core::unit::Metal, metal::kPresets, metal::kPresetCount, "CYMBAL");
    engineSound(pj.sounds[D_TOM], core::unit::Modal, modal::kPresets, modal::kPresetCount, "TOM");
    engineSound(pj.sounds[D_BELL], core::unit::Fm, fm::kPresets, fm::kPresetCount, "BELL");
    for (const int l : {(int)D_KICK, (int)D_CLAP, (int)D_HAT, (int)D_RIDE, (int)D_TOM, (int)D_BELL}) {
        pj.sounds[l].midiCh = v0[l].midiCh;
        pj.sounds[l].midiNote = v0[l].midiNote;
        memcpy(pj.fx.amp[l], fresh.amp[l], sizeof fx.amp[0]);
        memcpy(pj.fx.send[l], fresh.send[l], sizeof fx.send[0]);
    }
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = 0;
    for (const int l : {(int)D_RIDE, (int)D_PERC, (int)D_TOM, (int)D_BELL}) pj.sounds[l].mute = 1;   // the set brings them in (bars 9, 25)
    pj.sounds[D_STAB].voices = 3;   // chords
    strcpy(pj.name, "DEMO");
    pj.bpm = 100;
    pj.swing = kSwing58;
    pj.key = 9;     // A
    pj.scale = 2;   // MINOR
    for (Ground& g : pj.grounds) makeGround(g);
    for (int i = 0; i < kDemoGrounds; ++i) demoGround(pj.grounds[i], i);
    refreshIdle(pj);
}

}  // namespace app
