// Harmony on the sequencer (H03, #302; design 14.3 and feel test 7's three checks): the progression moves on bar lines (every RATE bars, or after a
// world hit), WANDER swaps a slot for its relative on the Ground's dice, a Ground that lands starts its progression, step notes on KEY and CHORD
// lanes resolve against the chord sounding at their line, chord lanes are led by step, STACK and SPREAD shape them, strays are marked, and
// the HARMONY page's chord fields on Transport follow it all. Properties on the sequencer alone (no UI, no audio).
//   ctest --test-dir tests/build -R harmony
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "WorldProjects.h"
#include "app/Clipboard.h"
#include "app/HitRing.h"
#include "app/LaneNotes.h"
#include "app/Print.h"
#include "app/Roles.h"
#include "app/Sequencer.h"
#include "app/Spelling.h"
#include "app/StepNote.h"
#include "app/Theory.h"
#include "app/Transport.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kBar = core::kTicksPerBar;
constexpr int kKeyA = 9, kMinor = 2;
constexpr int kBass = 0, kPad = 1, kLead = 2, kFree = 3;
constexpr int kBassRoot = 45, kPadRoot = 57, kLeadRoot = 69;   // A2, A3, A4
const uint8_t kLoop[4] = {0, 5, 2, 6};   // i VI III VII in A minor: Am F C G

struct Note { uint32_t tick; int lane, pitch; };
struct Sink : app::NoteSink {
    std::vector<Note> notes;
    std::vector<core::ProbeEvent> probes;
    int32_t n = 0;
    int32_t noteOn(const app::NoteStart& s, int) override { notes.push_back({s.tick, s.lane, s.pitch}); return n++; }
    void noteOff(int, int32_t, int) override {}
    static void probe(void* ctx, const core::ProbeEvent& e) { static_cast<Sink*>(ctx)->probes.push_back(e); }
};

struct Opts { int rate = 1, wander = 0, stack = 0, spread = 0, stray = 0, advance = app::ADV_BAR, borrow = -1; bool early = false; };
Opts g_opts;

void clearSteps(app::Ground& g) {
    for (int l = 0; l < app::kLanes; ++l)
        for (int i = 0; i < cap::kMaxSteps; ++i) app::setStepOn(app::stepAt(g, l, i), false);
}
// Step i of a lane plays position `note`, as the lane counts (app/Spelling.h): written after the lane's ROOT and PITCH and the Ground's chords are set
void on(const app::Project& pj, app::Ground& g, int lane, int i, int note = 0) { app::StepCore& s = app::stepAt(g, lane, i); app::setStepNotch(pj, g, lane, i, note); app::setStepOn(s, true); s.micro = 0; }

void makeBand(app::Project& pj) {
    app::makeNewProject(pj);
    pj.key = kKeyA;
    pj.scale = kMinor;
    app::Ground& g = pj.grounds[0];
    g.bars = 4;
    clearSteps(g);
    app::Progression& p = g.prog;
    for (int i = 0; i < 4; ++i) { p.slots[i].degree = kLoop[i]; p.slots[i].flags = i == g_opts.borrow ? app::kSlotBorrow : 0; }
    p.length = 4;
    p.rate = (uint8_t)g_opts.rate;
    p.wander = (uint8_t)g_opts.wander;
    p.stack = (uint8_t)g_opts.stack;
    p.spread = (uint8_t)g_opts.spread;
    p.advance = (uint8_t)g_opts.advance;
    const int roots[4] = {kBassRoot, kPadRoot, kLeadRoot, 60};
    const app::Follow f[4] = {app::Follow::Chord, app::Follow::Chord, app::Follow::Key, app::Follow::InKey};   // (the last: IN KEY, semitones over its root on the scale's nearest note)
    for (int l = 0; l < 4; ++l) {
        app::LaneHead& h = g.lanes[l];
        app::setSource(h, app::SRC_STEPS);
        h.len = (uint8_t)(g.bars * cap::kStepsPerBar);
        h.root = (uint8_t)roots[l];
        h.pitch = (uint8_t)f[l];
        h.base = 0;
        h.stray = l == kFree ? 0 : (uint8_t)g_opts.stray;
        h.arp.mode = 0;
        if (l != kFree && pj.sounds[l].engine == core::unit::Sampler) pj.sounds[l].engine = core::unit::Fm;   // (the sequencer asks only "a sampler?")
    }
    for (int i = 0; i < g.lanes[kBass].len; i += 4) on(pj, g, kBass, i);                                   // a root-follower on the beat
    for (int i = 0; i < g.lanes[kPad].len; i += 8) {                                                  // a chord on each half bar
        on(pj, g, kPad, i);
        app::setLock(g, app::stepPos(kPad, i), (uint8_t)(app::kLockStep + app::LS_CHORD), 1);
    }
    for (int i = 0; i < g.lanes[kLead].len; i += 2) on(pj, g, kLead, i, (i / 2) % 8);                     // a scale run
    for (int i = 0; i < g.lanes[kFree].len; i += 4) on(pj, g, kFree, i, 7);
    if (g_opts.early)   // the bass's bar-line notes pushed a little early: read in the step before, they must still play the new root
        for (int i = 0; i < g.lanes[kBass].len; i += cap::kStepsPerBar) app::stepAt(g, kBass, i).micro = -6;
}

struct Run {
    app::Project* pj = new app::Project;
    app::Transport tp;
    Sink sink;
    app::Sequencer* seq;
    std::vector<int> slotAtBar;   // Transport's chordSlot as each bar's first block ends
    explicit Run(void (*build)(app::Project&)) {
        build(*pj);
        seq = new app::Sequencer(*pj, tp, sink);
        seq->setSampleRate(kRate);
        seq->setProbe(Sink::probe, &sink);
    }
    ~Run() { delete seq; delete pj; }
    template <class F> void play(int bars, int block, F each) {
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
        const uint64_t frames = (uint64_t)bars * 16 * kRate * 60 / pj->bpm / 4;
        int lastBar = -1;
        for (uint64_t f = 0; f < frames; f += block) {
            each(*this);
            seq->process(block, (uint32_t)(f * 1000 / kRate));
            const int bar = tp.gstep >= 0 ? tp.gstep / cap::kStepsPerBar : -1;
            if (bar != lastBar && bar >= 0) { slotAtBar.push_back(tp.chordSlot); lastBar = bar; }
        }
    }
    void play(int bars, int block = 32) { play(bars, block, [](Run&) {}); }
    std::vector<Note> lane(int l) const {
        std::vector<Note> v;
        for (const Note& n : sink.notes) if (n.lane == l) v.push_back(n);
        return v;
    }
};

// The chord (pitch classes) a bar plays in this run: degree from the loop, the scale its quality comes from.
uint16_t chordPcs(int degree, int scale, int stack = app::kTriad) {
    int iv[app::kMaxChordNotes];
    const int n = app::diatonicChord(scale, degree, stack, iv);
    const int root = app::degreeNote(kKeyA, scale, degree);
    uint16_t m = 0;
    for (int i = 0; i < n; ++i) m |= (uint16_t)(1u << app::mod(root + iv[i], 12));
    return m;
}
int rootPc(int degree, int scale) { return app::mod(app::degreeNote(kKeyA, scale, degree), 12); }
bool inChord(int pitch, uint16_t pcs) { return (pcs >> app::mod(pitch, 12)) & 1; }
bool inKey(int pitch) { return app::scaleHas(kMinor, app::mod(pitch - kKeyA, 12)); }

void testProgression() {
    g_opts = Opts{};
    Run r(makeBand);
    r.play(8);
    // feel test 7, check 2: the bass's first hit of every bar is the new root (and every bass note is the bar's root, a root-follower)
    int wrongRoot = 0, bassN = 0;
    for (const Note& n : r.lane(kBass)) { ++bassN; wrongRoot += app::mod(n.pitch, 12) != rootPc(kLoop[(n.tick / kBar) % 4], kMinor); }
    CHECK(bassN >= 32 && wrongRoot == 0, "bass: %d of %d notes off the bar's root", wrongRoot, bassN);
    // check 1: a CHORD lane's notes are tones of the chord sounding; a KEY lane's are in the scale
    int off = 0, padN = 0;
    for (const Note& n : r.lane(kPad)) { ++padN; off += !inChord(n.pitch, chordPcs(kLoop[(n.tick / kBar) % 4], kMinor)); }
    CHECK(padN >= 8 * 2 * 3 && off == 0, "pad: %d of %d notes off the chord", off, padN);
    off = 0;
    for (const Note& n : r.lane(kLead)) off += !inKey(n.pitch);
    CHECK(!r.lane(kLead).empty() && off == 0, "lead: %d notes out of key", off);
    CHECK(r.lane(kLead)[1].pitch == app::degreeNote(kLeadRoot, kMinor, 1), "the lead's note 1 is degree II (%d)", r.lane(kLead)[1].pitch);
    // check 3: the pad's top voice moves at most 2 semitones on a change (every chord here is major or minor)
    int leap = 0, last = -1;
    std::vector<Note> pad = r.lane(kPad);
    for (size_t k = 0; k + 2 < pad.size(); k += 3) {
        const int top = std::max(pad[k].pitch, std::max(pad[k + 1].pitch, pad[k + 2].pitch));
        if (last >= 0 && abs(top - last) > 2) ++leap;
        last = top;
    }
    CHECK(leap == 0, "pad top line leapt %d times", leap);
    // FREE stays as it was: the root plus its note in the project scale
    for (const Note& n : r.lane(kFree)) off += n.pitch != app::scaleNote(60 + 7, kKeyA, kMinor);
    CHECK(off == 0, "FREE lane moved");
    // Transport's slot follows the bars
    bool slots = r.slotAtBar.size() >= 8;
    for (size_t b = 0; b < r.slotAtBar.size(); ++b) slots = slots && r.slotAtBar[b] == (int)(b % 4);
    CHECK(slots, "Transport chordSlot follows the bars");
    CHECK(r.tp.queuedSlot == (r.tp.chordSlot + 1) % 4 || r.tp.queuedSlot == r.tp.chordSlot, "a queued slot is shown");

    Run live(makeBand);   // a lane key played on the bass in bar 2 plays BASE in that bar's chord: F, the VI
    size_t before = 0;
    live.play(2, 32, [&](Run& x) {
        if (x.tp.gstep == cap::kStepsPerBar + 2 && !before) { before = x.sink.notes.size() + 1; x.tp.live.push(app::LiveHit{kBass, 100, 0, 0, 0}); }
    });
    int livePitch = -1;
    for (const Note& n : live.lane(kBass)) if (n.tick == (uint32_t)(cap::kStepsPerBar + 2) * cap::kTicksPerStep) livePitch = n.pitch;
    CHECK(app::mod(livePitch, 12) == rootPc(kLoop[1], kMinor), "a live hit on the bass plays the chord's root (%d)", livePitch);

    g_opts.rate = 2;   // RATE 2: a chord every two bars
    Run two(makeBand);
    two.play(8);
    wrongRoot = 0;
    for (const Note& n : two.lane(kBass)) wrongRoot += app::mod(n.pitch, 12) != rootPc(kLoop[(n.tick / kBar / 2) % 4], kMinor);
    CHECK(wrongRoot == 0, "RATE 2: %d bass notes off", wrongRoot);

    g_opts = Opts{};
    g_opts.early = true;   // a step pushed ahead of a bar line hears the chord of the bar it belongs to
    Run early(makeBand);
    early.play(8);
    wrongRoot = 0;
    for (const Note& n : early.lane(kBass)) wrongRoot += app::mod(n.pitch, 12) != rootPc(kLoop[((n.tick + 6) / kBar) % 4], kMinor);
    CHECK(wrongRoot == 0, "early bass: %d notes off the root of their bar", wrongRoot);
}

void testStackSpreadBorrow() {
    g_opts = Opts{};
    g_opts.stack = 1;   // sevenths: four notes, all tones of the bar's seventh chord
    Run s(makeBand);
    s.play(4);
    int off = 0;
    for (const Note& n : s.lane(kPad)) off += !inChord(n.pitch, chordPcs(kLoop[(n.tick / kBar) % 4], kMinor, app::kSeventh));
    CHECK(s.lane(kPad).size() % 4 == 0 && s.lane(kPad).size() >= 4u * 2 * 4 && off == 0, "STACK seventh: %zu notes, %d off", s.lane(kPad).size(), off);

    g_opts = Opts{};
    g_opts.spread = 2;   // wide: the same pitch classes, over more than an octave and a half
    Run w(makeBand);
    w.play(4);
    off = 0;
    int span = 0;
    std::vector<Note> pad = w.lane(kPad);
    for (const Note& n : pad) off += !inChord(n.pitch, chordPcs(kLoop[(n.tick / kBar) % 4], kMinor));
    for (size_t k = 0; k + 2 < pad.size(); k += 3) {
        const int lo = std::min(pad[k].pitch, std::min(pad[k + 1].pitch, pad[k + 2].pitch));
        const int hi = std::max(pad[k].pitch, std::max(pad[k + 1].pitch, pad[k + 2].pitch));
        span = std::max(span, hi - lo);
    }
    CHECK(off == 0 && span > 19, "SPREAD wide: %d off, widest %d", off, span);

    g_opts = Opts{};
    g_opts.borrow = 1;   // VI borrowed from A major: F# minor (F# A C#) where F major was
    Run b(makeBand);
    b.play(4);
    off = 0;
    for (const Note& n : b.lane(kPad)) {
        const int slot = (n.tick / kBar) % 4;
        off += !inChord(n.pitch, slot == 1 ? chordPcs(5, app::parallelScale(kMinor)) : chordPcs(kLoop[slot], kMinor));
    }
    CHECK(off == 0, "borrowed VI: %d off", off);
}

void testWander() {
    g_opts = Opts{};
    g_opts.wander = 100;   // every slot plays its relative, a third down (i -> VI, VI -> iv, III -> i, VII -> v)
    Run r(makeBand);
    r.play(8);
    int wrong = 0;
    for (const Note& n : r.lane(kBass)) wrong += app::mod(n.pitch, 12) != rootPc(app::wanderDegree(kLoop[(n.tick / kBar) % 4]), kMinor);
    CHECK(wrong == 0 && (r.tp.chordFlags & app::kChordWandered), "WANDER 100: %d bass notes off the relative", wrong);
    g_opts.wander = 40;   // some slots swap, and the same ones on every block size
    Run a(makeBand), c(makeBand);
    a.play(8, 32);
    c.play(8, 128);
    int swapped = 0;
    for (const Note& n : a.lane(kBass)) swapped += app::mod(n.pitch, 12) != rootPc(kLoop[(n.tick / kBar) % 4], kMinor);
    bool same = a.lane(kBass).size() == c.lane(kBass).size();
    for (size_t k = 0; same && k < a.lane(kBass).size(); ++k) same = a.lane(kBass)[k].pitch == c.lane(kBass)[k].pitch;
    CHECK(swapped > 0 && swapped < 32 && same, "WANDER 40: %d swapped, block sizes agree %d", swapped, same);
    int changesInSlot = 0;   // a swap holds for its whole slot (RATE 2: both bars of a slot agree)
    g_opts.rate = 2;
    Run d(makeBand);
    d.play(8);
    std::vector<Note> bass = d.lane(kBass);
    for (size_t k = 1; k < bass.size(); ++k)
        if (bass[k].tick / (2 * kBar) == bass[k - 1].tick / (2 * kBar) && bass[k].pitch != bass[k - 1].pitch) ++changesInSlot;
    CHECK(changesInSlot == 0, "WANDER changed %d times inside a slot", changesInSlot);
}

void testStray() {
    g_opts = Opts{};
    g_opts.stray = 100;   // every note strays one notch, marked, never further
    Run r(makeBand);
    r.play(4);
    int marks = 0, bad = 0;
    for (const core::ProbeEvent& e : r.sink.probes) {
        if (e.kind != core::ProbeKind::Stray) continue;
        ++marks;
        const int moved = (int8_t)e.b;
        if (e.a == kLead) bad += abs(moved) != 1 || !inKey(e.c);
        else bad += moved == 0 || abs(moved) > 2 || !inChord(e.c, chordPcs(kLoop[(e.tick / kBar) % 4], kMinor)) || !inKey(e.c + moved);
    }
    const size_t pitched = r.lane(kBass).size() + r.lane(kPad).size() + r.lane(kLead).size();
    CHECK(marks == (int)pitched && bad == 0, "stray marks %d for %zu notes, %d wrong", marks, pitched, bad);
}

// Ground 1 lands after Ground 0's first pass: its own progression starts there, on its slot 0.
void makeTwoGrounds(app::Project& pj) {
    makeBand(pj);
    app::Ground& h = pj.grounds[1];
    h = pj.grounds[0];
    h.prog.slots[0].degree = 3;   // iv, then v
    h.prog.slots[1].degree = 4;
    h.prog.length = 2;
}
void testGroundLanding() {
    g_opts = Opts{};
    Run r(makeTwoGrounds);
    r.play(8, 32, [](Run& x) { if (x.tp.gstep == 20) x.tp.nextPat = 1; });
    int wrong = 0;
    for (const Note& n : r.lane(kBass)) {
        const int bar = n.tick / kBar;
        const int deg = bar < 4 ? kLoop[bar] : (bar - 4) % 2 ? 4 : 3;
        wrong += app::mod(n.pitch, 12) != rootPc(deg, kMinor);
    }
    CHECK(wrong == 0 && r.tp.pat == 1, "Ground landing: %d bass notes off", wrong);
}

// ADVANCE WORLD: Sandpile on A, the progression moves on the bar line after a hit on its channel 1 (a sparse one), never between bar lines. Lane 4
// taps the same channel, so its notes show when the hits fell.
constexpr int kTap = 4;
void makeWorldAdvance(app::Project& pj) {
    makeBand(pj);
    app::Ground& g = pj.grounds[0];
    play::setWorld(g, 0, core::unit::Sandpile);
    g.prog.advance = app::ADV_WORLD;
    g.prog.world = 0;
    g.prog.channel = 1;
    play::tap(g, kTap, 0, 1);
}
void testWorldAdvance() {
    g_opts = Opts{};
    Run r(makeWorldAdvance);
    r.play(16);
    std::vector<Note> bass = r.lane(kBass), taps = r.lane(kTap);
    int midBar = 0, changes = 0, unearned = 0;
    uint32_t since = 0;
    for (size_t k = 1; k < bass.size(); ++k) {
        if (bass[k].pitch == bass[k - 1].pitch) continue;
        ++changes;
        midBar += bass[k].tick % kBar != 0;
        bool hit = false;   // a hit since the last change, at least a step before this bar line (a hit in a bar's last step changes the bar after)
        for (const Note& t : taps) hit |= t.tick + cap::kTicksPerStep > since && t.tick + cap::kTicksPerStep <= bass[k].tick;
        unearned += !hit;
        since = bass[k].tick;
    }
    CHECK(changes > 0 && changes <= (int)taps.size() && midBar == 0 && unearned == 0, "ADVANCE WORLD: %d changes for %zu hits, %d off a bar line, %d with no hit",
          changes, taps.size(), midBar, unearned);
}

// TURNAROUND (design 14.5): FILL pressed `from` and let go `to` (steps since PLAY), a loop of Am F C G a bar each. The bass's root by step.
std::vector<int> turnBass(int on, int from, int to, int scale = kMinor, int from2 = -1, int to2 = -1) {
    g_opts = Opts{};
    Run r([](app::Project& pj) { makeBand(pj); for (int i = 0; i < pj.grounds[0].lanes[kBass].len; ++i) ::on(pj, pj.grounds[0], kBass, i); pj.grounds[0].lanes[kBass].energy = app::ER_OFF; });
    r.pj->grounds[0].prog.turnaround = (uint8_t)on;
    r.pj->scale = (uint8_t)scale;
    int hold = 0;
    r.play(6, 32, [&](Run& x) {
        const int g = x.tp.gstep, want = (g >= from - 1 && g < to - 1) || (g >= from2 - 1 && g < to2 - 1 && from2 >= 0);
        if (want == hold) return;
        hold = want;
        x.tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, (uint8_t)(want ? app::FH_FILL : app::FH_NONE), 0, 0});
    });
    std::vector<int> pcs(6 * cap::kStepsPerBar, -1);
    for (const Note& n : r.lane(kBass)) { const size_t s = n.tick / cap::kTicksPerStep; if (s < pcs.size()) pcs[s] = app::mod(n.pitch, 12); }
    return pcs;
}
void testTurnaround() {
    constexpr int A = 9, E = 4, F = 5, C = 0, G = 7, S = cap::kStepsPerBar;
    const std::vector<int> off = turnBass(0, 4, S);
    CHECK(off[0] == A && off[S - 1] == A && off[S] == F && off[2 * S] == C && off[3 * S] == G, "off: FILL never touches the chords");
    std::vector<int> p = turnBass(1, 6, S);   // pressed between beats: the V from the next one, the I on the line, then where the loop would be
    CHECK(p[7] == A && p[8] == E && p[S - 1] == E, "the V from the next beat to the line: %d %d %d", p[7], p[8], p[S - 1]);
    CHECK(p[S] == A && p[2 * S - 1] == A && p[2 * S] == C && p[3 * S] == G, "the line resolves on the I, then the loop goes on: %d %d %d", p[S], p[2 * S], p[3 * S]);
    p = turnBass(1, 4, 9);
    CHECK(p[4] == E && p[11] == E && p[12] == A && p[S] == F, "let go early: the chord is back on the next beat and the line is the loop's: %d %d %d", p[11], p[12], p[S]);
    p = turnBass(1, 4, 2 * S + 6);   // held past the line, a plateau: the V again only in the bar it is let go in
    CHECK(p[S] == A && p[2 * S] == C && p[2 * S + 7] == C && p[2 * S + 8] == E && p[3 * S] == A && p[4 * S] == A && p[5 * S] == F,
          "a plateau: %d %d %d %d %d", p[2 * S], p[2 * S + 7], p[2 * S + 8], p[3 * S], p[5 * S]);
    p = turnBass(1, S - 2, S + 1);
    CHECK(p[S - 1] == A && p[S] == F, "pressed after the last beat: too late for a V, so none and no I: %d %d", p[S - 1], p[S]);
}

// A tapped chord. The bass plays roots on every step; the pc of each bar's first and last step, with chord `v` (degree IV) tapped at step `at`.
std::vector<int> tapBass(int rate, int at, core::LandGrid grid, uint16_t v, bool fill = false) {
    g_opts = Opts{};
    g_opts.rate = rate;
    Run r([](app::Project& pj) { makeBand(pj); for (int i = 0; i < pj.grounds[0].lanes[kBass].len; ++i) ::on(pj, pj.grounds[0], kBass, i); pj.grounds[0].lanes[kBass].energy = app::ER_OFF; });
    r.pj->grounds[0].prog.turnaround = (uint8_t)fill;
    int done = 0;
    r.play(9, 32, [&](Run& x) {
        if (!done && x.tp.gstep >= at) { done = 1; x.tp.landings.push(core::Landing{core::LandKind::Chord, grid, 3, 0, v}); }
        if (fill && done == 1) { done = 2; x.tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, (uint8_t)app::FH_FILL, 0, 0}); }
        if (done == 2 && x.tp.gstep >= 2 * cap::kStepsPerBar) { done = 3; x.tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, (uint8_t)app::FH_NONE, 0, 0}); }
    });
    std::vector<int> pcs(9 * 2, -1);
    for (const Note& n : r.lane(kBass)) {
        const int s = (int)(n.tick / cap::kTicksPerStep), bar = s / cap::kStepsPerBar, p = s % cap::kStepsPerBar;
        if (bar < 9 && (p == 0 || p == cap::kStepsPerBar - 1)) pcs[bar * 2 + (p != 0)] = app::mod(n.pitch, 12);
    }
    return pcs;
}
void testTap() {
    constexpr int A = 9, D = 2, F = 5, S = cap::kStepsPerBar;
    constexpr uint16_t kStays = core::kChordStays;
    using V = std::vector<int>;
    const auto bars = [](const V& p, int from, const V& want) { return V(p.begin() + from * 2, p.begin() + from * 2 + (long)want.size()) == want; };
    CHECK(bars(tapBass(4, 2, core::LandGrid::Bar, kStays), 0, {A, A, D, D, D, D, D, D, F, F}), "RATE 4: the IV from the bar line until the chord the Ground has next");
    CHECK(bars(tapBass(4, 2, core::LandGrid::Step, kStays), 0, {A, D, D, D, D, D, D, D, F, F}), "with SHIFT, from where it landed");
    CHECK(bars(tapBass(4, S - 2, core::LandGrid::Step, kStays), 0, {A, D, D, D, D, D, D, D, F, F}), "and in a bar's last step, when the next bar's chord is dealt already");
    CHECK(bars(tapBass(4, 2, core::LandGrid::Bar, 0), 0, {A, A, D, D, A, A, A, A, F, F}), "a chord that does not stay (a held key's, an older song's) is a bar long");
    CHECK(bars(tapBass(4, 3 * S + 2, core::LandGrid::Bar, kStays), 3, {A, A, D, D, D, D, D, D, D, D}), "on the line of a change it is the new slot's");
    const V one = tapBass(1, 2, core::LandGrid::Bar, kStays);
    CHECK(one[2] == D && one[4] != D, "RATE 1: a bar, as the Ground's own chords");
    const V turn = tapBass(4, 2, core::LandGrid::Step, kStays, true);
    CHECK(turn[2 * 4] == F, "and TURNAROUND over it leaves the progression where it was: %d", turn[2 * 4]);
}

// C11b: a sampler lane on KEY or CHORD plays the same harmony as a synth lane would, as semitones over the lane's tonic (the instrument tunes a
// sample tagged with a root to the key, so degree 0 sounds the key); a FREE sampler lane still reads its note as plain semitones.
void makeSamplerBand(app::Project& pj) {
    makeBand(pj);
    for (int l : {kBass, kPad, kLead, kFree}) pj.sounds[l].engine = core::unit::Sampler;
}
void testSamplerFollows() {
    g_opts = Opts{};
    Run synth(makeBand), smp(makeSamplerBand);
    synth.play(8);
    smp.play(8);
    for (int l : {kBass, kPad, kLead}) {
        const std::vector<Note> a = synth.lane(l), b = smp.lane(l);
        const int tonic = app::laneTonic(smp.pj->grounds[0].lanes[l].root, kKeyA);
        int off = 0;
        for (size_t k = 0; k < a.size() && k < b.size(); ++k) off += b[k].tick != a[k].tick || b[k].pitch != a[k].pitch - tonic;
        CHECK(a.size() == b.size() && !a.empty() && off == 0, "sampler lane %d: %zu notes vs %zu, %d not the synth's less the tonic %d", l, b.size(), a.size(), off, tonic);
    }
    int notSeven = 0;
    const std::vector<Note> f = smp.lane(kFree);
    for (const Note& n : f) notSeven += n.pitch != 7;
    CHECK(!f.empty() && notSeven == 0, "FREE sampler lane: %d of %zu notes not +7 semitones", notSeven, f.size());
}

// PITCH AUTO (design 14.2): each lane AUTO, its sound's role says what it follows (BASS and PAD: CHORD, LEAD: KEY, KICK: FREE). It plays
// exactly what the explicit band plays. A sound with no role on AUTO plays FREE.
void makeAutoBand(app::Project& pj) {
    makeBand(pj);
    const app::Role roles[4] = {app::Role::Bass, app::Role::Pad, app::Role::Lead, app::Role::Kick};
    for (int l = 0; l < 4; ++l) {
        pj.grounds[0].lanes[l].pitch = (uint8_t)app::Follow::Auto;
        pj.sounds[l].role = (uint8_t)roles[l];
    }
}
void makeNoRoleBand(app::Project& pj) {
    makeBand(pj);
    for (int l = 0; l < 4; ++l) pj.sounds[l].role = (uint8_t)app::Role::None;
    app::Ground& g = pj.grounds[0];
    g.lanes[kBass].pitch = (uint8_t)app::Follow::Auto;
    for (int i = 0; i < g.lanes[kBass].len; i += 4) on(pj, g, kBass, i);   // (written again on the lens it has now: a note stays where it was written when PITCH turns)
}
void testAutoByRole() {
    g_opts = Opts{};
    Run expl(makeBand), autoBand(makeAutoBand);
    expl.play(8);
    autoBand.play(8);
    for (int l : {kBass, kPad, kLead, kFree}) {
        const std::vector<Note> a = expl.lane(l), b = autoBand.lane(l);
        int off = 0;
        for (size_t k = 0; k < a.size() && k < b.size(); ++k) off += b[k].tick != a[k].tick || b[k].pitch != a[k].pitch;
        CHECK(a.size() == b.size() && !a.empty() && off == 0, "AUTO lane %d by its role: %zu notes vs %zu, %d differ", l, b.size(), a.size(), off);
    }
    Run none(makeNoRoleBand);
    none.play(8);
    int notRoot = 0;
    const std::vector<Note> bass = none.lane(kBass);
    for (const Note& n : bass) notRoot += n.pitch != kBassRoot;
    CHECK(!bass.empty() && notRoot == 0, "AUTO with no role plays FREE (its root as is): %d of %zu notes moved", notRoot, bass.size());
}

}   // namespace


// A chord's own length, push, stack, voicing and bass (#1923): Am and F half a bar each, C a bar, G a bar and pushed an eighth early.
void ownChords(app::Project& pj) {
    g_opts = Opts{};
    makeBand(pj);
    app::Ground& g = pj.grounds[0];
    app::Progression& p = g.prog;
    p.own[0].beats = 2;
    p.own[1].beats = 2;
    p.own[3].push = 2;
    p.own[0].stack = app::CK_SUS2 + 1;
    p.own[1].voice = app::ownVoice(1 + 1, 0, 0);   // first inversion, pinned
    p.own[1].bass = 1;                             // F over A
    p.own[2].bass = app::kBassHold;                // C over the A before it
    p.own[2].voice = app::ownVoice(0, 0, 1);       // an octave up
    pj.sounds[kBass].role = (uint8_t)app::Role::Bass;
    for (int i = 0; i < g.lanes[kBass].len; i += 2) on(pj, g, kBass, i);   // the bass on every eighth: it finds a pushed change
    for (int i = 0; i < g.lanes[kPad].len; i += 4) {                   // the pad on every beat
        on(pj, g, kPad, i);
        app::setLock(g, app::stepPos(kPad, i), (uint8_t)(app::kLockStep + app::LS_CHORD), 1);
    }
}
void testOwn() {
    {   // the line of chords by itself
        app::Project* pj = new app::Project;
        ownChords(*pj);
        const app::Progression& p = pj->grounds[0].prog;
        CHECK(app::progSteps(p) == 8 + 8 + 16 + 16, "half a bar, half a bar, a bar, a bar: %d steps", app::progSteps(p));
        const int want[] = {0, 0, 1, 1, 2, 2, 2, 3 /* step 28: before the push */, 3, 3, 3, 3};
        const int step[] = {0, 7, 8, 15, 16, 24, 29, 30, 32, 47, 48 + 30, 48 + 47};
        int wrong = 0;
        for (int i = 0; i < 12; ++i) wrong += app::chordSpot(p, (uint32_t)step[i]).slot != want[i];
        CHECK(wrong == 0, "%d steps of the line name the wrong chord", wrong);
        const app::ChordSpot a = app::chordSpot(p, 20), b = app::chordSpot(p, 31);
        CHECK(a.slot == 2 && a.into == 4 && a.left == 10, "C, four steps in, ten before G's early change: %d %d %d", a.slot, a.into, a.left);
        CHECK(b.slot == 3 && b.into == 1 && b.left == 17, "G, a step after its change: %d %d %d", b.slot, b.into, b.left);
        delete pj;
    }
    Run r(ownChords);
    r.play(6);
    const app::Progression& p = r.pj->grounds[0].prog;
    const auto slotAt = [&](uint32_t tick) { return (int)app::chordSpot(p, tick / (uint32_t)cap::kTicksPerStep).slot; };
    // the bass: the root, but A under F (its third) and still A under C (HOLD)
    int wrong = 0, bassN = 0, early = 0;
    for (const Note& n : r.lane(kBass)) {
        const int s = slotAt(n.tick), want = s == 1 || s == 2 ? kKeyA : rootPc(kLoop[s], kMinor);
        ++bassN;
        wrong += app::mod(n.pitch, 12) != want;
        early += s == 3 && (n.tick / (uint32_t)cap::kTicksPerStep) % 48 == 30;
    }
    CHECK(bassN >= 6 * 8 && wrong == 0, "bass: %d of %d notes not the chord's bass note", wrong, bassN);
    CHECK(early >= 2, "the pushed G is under the bass an eighth before its bar line (%d times)", early);
    // the pad: sus2 on Am, F with A at the bottom, C an octave up, changing with the chords
    int off = 0, padN = 0, sus = 0, low = 127, cLow = 127, gLow = 127;
    for (const Note& n : r.lane(kPad)) {
        const int s = slotAt(n.tick), root = rootPc(kLoop[s], kMinor), pc = app::mod(n.pitch - root, 12);
        ++padN;
        if (s == 0) { off += pc != 0 && pc != 2 && pc != 7; sus += pc == 2; }
        else off += !inChord(n.pitch, chordPcs(kLoop[s], kMinor));
        if (s == 1 && n.pitch < low) low = n.pitch;
        if (s == 2 && n.pitch < cLow) cLow = n.pitch;
        if (s == 3 && n.pitch < gLow) gLow = n.pitch;
    }
    CHECK(padN >= 6 * 4 * 3 && off == 0, "pad: %d of %d notes off its chord", off, padN);
    CHECK(sus >= 4, "the first chord is a sus2 (%d seconds)", sus);
    CHECK(app::mod(low, 12) == kKeyA, "F in its first inversion has A at the bottom (%d)", low);
    CHECK(cLow >= kPadRoot + 12 && gLow < kPadRoot + 12, "C is an octave up (%d), G is not (%d)", cLow, gLow);
    // a song from before: no chord has anything of its own, and nothing above changes it
    Run old(makeBand);
    bool plain = true;
    for (const app::ChordOwn& o : old.pj->grounds[0].prog.own) plain = plain && !o.beats && !o.push && !o.stack && !o.voice && !o.bass;
    CHECK(plain, "a new Ground's chords have nothing of their own");
}

// ---- a step stores its pitch, and the lane's PITCH is a lens (issue 1935, app/Spelling.h)

// The fourth lane with a note on every semitone of an octave, an eighth apart, on PITCH `f`
void semitones(app::Project& pj, app::Follow f) {
    makeBand(pj);
    app::Ground& g = pj.grounds[0];
    app::LaneHead& h = g.lanes[kFree];
    h.pitch = (uint8_t)f;
    for (int i = 0; i < h.len; ++i) app::freshStep(app::stepAt(g, kFree, i), h.gate);
    for (int i = 0; i < 12; ++i) on(pj, g, kFree, 2 * i, i);
}
// The bass with no step written, as a new lane has them
app::Ground& bareBass(app::Project& pj) {
    makeBand(pj);
    app::Ground& g = pj.grounds[0];
    for (int i = 0; i < g.lanes[kBass].len; ++i) app::freshStep(app::stepAt(g, kBass, i), g.lanes[kBass].gate);
    return g;
}
int offRoot(const std::vector<Note>& bass) {
    int wrong = 0;
    for (const Note& n : bass) wrong += app::mod(n.pitch, 12) != rootPc(kLoop[(n.tick / kBar) % 4], kMinor);
    return wrong;
}
void testStoredNotes() {
    g_opts = Opts{};
    {   // OWN NOTES plays each note as it is written; IN KEY plays it on the scale's nearest note
        Run own([](app::Project& pj) { semitones(pj, app::Follow::Free); }), in([](app::Project& pj) { semitones(pj, app::Follow::InKey); });
        own.play(4);
        in.play(4);
        const std::vector<Note> a = own.lane(kFree), b = in.lane(kFree);
        int moved = 0, unfitted = 0, differ = 0;
        const uint32_t pass = (uint32_t)own.pj->grounds[0].lanes[kFree].len * cap::kTicksPerStep;   // (the run ends on the next pass's first step)
        int played = 0, fitted = 0;
        for (const Note& n : a) {
            if (n.tick >= pass) continue;
            ++played;
            moved += n.pitch != 60 + (int)n.tick / (2 * cap::kTicksPerStep);
        }
        for (const Note& n : b) {
            if (n.tick >= pass) continue;
            const int semi = (int)n.tick / (2 * cap::kTicksPerStep);
            ++fitted;
            unfitted += n.pitch != app::scaleNote(60 + semi, kKeyA, kMinor);
            differ += n.pitch != 60 + semi;
        }
        CHECK(played == 12 && moved == 0, "OWN NOTES: %d of %d notes not the semitone that was written", moved, played);
        CHECK(fitted == 12 && unfitted == 0 && differ == 5, "IN KEY: %d of %d notes off the scale's nearest, %d moved (A minor has seven of the twelve)", unfitted, fitted, differ);
    }
    {   // a step turned on by hand on a CHORD lane rests on the chord's root, under whichever chord its bar has
        Run r([](app::Project& pj) {
            app::Ground& g = bareBass(pj);
            for (int i = 0; i < g.lanes[kBass].len; i += 4) app::placeStep(pj, g, kBass, i);
        });
        r.play(8);
        const std::vector<Note> bass = r.lane(kBass);
        CHECK(bass.size() >= 32 && offRoot(bass) == 0, "steps a hand turned on: %d of %zu bass notes off their bar's root", offRoot(bass), bass.size());
        app::Ground& g = r.pj->grounds[0];
        on(*r.pj, g, kBass, 4, 2);
        app::flipStep(*r.pj, g, kBass, 4);
        const bool off = !app::stepOn(app::stepAt(g, kBass, 4));
        app::flipStep(*r.pj, g, kBass, 4);
        CHECK(off && app::stepOn(app::stepAt(g, kBass, 4)) && app::stepNotch(*r.pj, g, kBass, app::stepAt(g, kBass, 4)) == 2, "a written step turned off and on keeps its note (%d)",
              app::stepNotch(*r.pj, g, kBass, app::stepAt(g, kBass, 4)));
    }
    {   // a note turned off keeps its place while KEY, SCALE or ROOT moves and another note is written: a lane that holds a written step keeps its home
        Run r([](app::Project& pj) { bareBass(pj); });
        app::Project& pj = *r.pj;
        app::Ground& g = pj.grounds[0];
        for (int i = 0; i < g.lanes[kLead].len; ++i) app::freshStep(app::stepAt(g, kLead, i), g.lanes[kLead].gate);
        const auto notch = [&](int i) { return app::stepNotch(pj, g, kLead, app::stepAt(g, kLead, i)); };
        const auto sounds = [&](int i) { return app::stepSounds(pj, g, kLead, i, app::stepAt(g, kLead, i), nullptr); };
        on(pj, g, kLead, 1, 2);
        on(pj, g, kLead, 5, 4);
        const uint8_t home = g.lanes[kLead].home;
        app::flipStep(pj, g, kLead, 1);
        app::flipStep(pj, g, kLead, 5);
        pj.key = kKeyA + 2;
        app::flipStep(pj, g, kLead, 3);   // another step turned on, in the new key
        app::flipStep(pj, g, kLead, 1);
        app::flipStep(pj, g, kLead, 5);
        const int tonic = app::laneTonic(kLeadRoot, pj.key);
        CHECK(g.lanes[kLead].home == home && notch(1) == 2 && notch(5) == 4, "notes turned off and on again after KEY moved sit where they did (%d, %d)", notch(1), notch(5));
        CHECK(sounds(1) == app::degreeNote(tonic, kMinor, 2) && sounds(5) == app::degreeNote(tonic, kMinor, 4) && sounds(3) == tonic, "... and play the new key's third and fifth (%d, %d), the new step its key note (%d)", sounds(1), sounds(5), sounds(3));
        app::flipStep(pj, g, kLead, 1);
        app::flipStep(pj, g, kLead, 3);
        app::flipStep(pj, g, kLead, 5);
        pj.scale = 1;   // MAJOR
        g.lanes[kLead].root = kLeadRoot + 7;   // (and ROOT by other than an octave, with every step off)
        app::flipStep(pj, g, kLead, 9);
        app::flipStep(pj, g, kLead, 1);
        CHECK(g.lanes[kLead].home == home && notch(1) == 2 && sounds(1) == app::degreeNote(app::laneTonic(kLeadRoot + 7, pj.key), 1, 2), "... after SCALE and ROOT moved too: the third, now major (%d, %d)", notch(1), sounds(1));
        app::StepCore fresh;
        app::freshStep(fresh, g.lanes[kLead].gate);
        for (int i = 0; i < g.lanes[kLead].len; ++i) app::stepAt(g, kLead, i) = fresh;   // every step wiped: the next note is the lane's first again
        on(pj, g, kLead, 2, 1);
        CHECK(g.lanes[kLead].home == app::homeNow(pj, g, kLead) && g.lanes[kLead].home != home, "a lane wiped of every written step is homed where it stands by its next note");
    }
    {   // a rhythm plays steps no hand wrote: nothing writes them, the lens reads each as the lane's resting note, and it follows the chords
        Run r([](app::Project& pj) {
            app::Ground& g = bareBass(pj);
            app::LaneHead& h = g.lanes[kBass];
            app::setSource(h, app::SRC_EUCLID);
            h.euK = 16;
            h.euR = 0;
        });
        r.play(8);
        const std::vector<Note> bass = r.lane(kBass);
        CHECK(bass.size() >= 32 && offRoot(bass) == 0, "a rhythm on a CHORD lane: %d of %zu notes off their bar's root", offRoot(bass), bass.size());
    }
    {   // a note written a semitone over or under a position (a Starter's "3#", "0b"): a lane that follows carries the semitone with it
        static int above, keyBy, scaleNow;
        const auto run = [](int ab, int key, int scale) {
            above = ab; keyBy = key; scaleNow = scale;
            Run* r = new Run([](app::Project& pj) {
                app::Ground& g = bareBass(pj);
                for (int i = 0; i < g.lanes[kLead].len; ++i) app::freshStep(app::stepAt(g, kLead, i), g.lanes[kLead].gate);
                for (int bar = 0; bar < 4; ++bar) {
                    app::setStepNotch(pj, g, kBass, bar * cap::kStepsPerBar, 0, -above);      // under each bar's chord root
                    app::setStepOn(app::stepAt(g, kBass, bar * cap::kStepsPerBar), true);
                    app::setStepNotch(pj, g, kLead, bar * cap::kStepsPerBar, 2 + bar, above);   // over a degree of the scale
                    app::setStepOn(app::stepAt(g, kLead, bar * cap::kStepsPerBar), true);
                }
                pj.key = (uint8_t)(pj.key + keyBy);
                pj.scale = (uint8_t)scaleNow;
            });
            r->play(4);
            return r;
        };
        const struct { int key, scale; const char* what; } kMoves[] = {{0, kMinor, "at home"}, {2, kMinor, "KEY up two"}, {0, 3, "SCALE to DORIAN"}};
        for (const auto& m : kMoves) {
            Run *plain = run(0, m.key, m.scale), *bent = run(1, m.key, m.scale);
            const std::vector<Note> pb = plain->lane(kBass), bb = bent->lane(kBass), pl = plain->lane(kLead), bl = bent->lane(kLead);
            // (in another scale a note keeps its semitone where it lay between two notes of the scale it was written in: the first two bars' C# and
            // D# in A minor. One that was a note of that scale, E + 1 = F, is that degree of the new one; and a chord's tones are the new scale's.)
            const bool moved = m.scale != kMinor;
            int bass = 0, lead = 0;
            for (size_t k = 0; !moved && k < pb.size() && k < bb.size(); ++k) bass += bb[k].pitch != pb[k].pitch - 1;
            for (size_t k = 0; k < pl.size() && k < bl.size(); ++k) lead += (!moved || pl[k].tick / kBar % 4 < 2) && bl[k].pitch != pl[k].pitch + 1;
            CHECK(pb.size() >= 4 && pb.size() == bb.size() && bass == 0, "a semitone under the chord's root, %s: %d of %zu bass notes are not", m.what, bass, pb.size());
            CHECK(pl.size() >= 4 && pl.size() == bl.size() && lead == 0, "a semitone over its degree, %s: %d of %zu lead notes are not", m.what, lead, pl.size());
            delete plain;
            delete bent;
        }
    }
    {   // a rhythm on a FOLLOWS KEY lane with BASE up an octave of its scale, one hit pressed off and on again (so a hand wrote that step, on
        // position 0): the pressed step and the untouched hits are one note, and stay one when SCALE goes to a scale of another size
        static int scaleNow;
        const auto pitches = [](int scale) {
            scaleNow = scale;
            Run r([](app::Project& pj) {
                makeBand(pj);
                pj.scale = 1;   // MAJOR, where the step is pressed
                app::Ground& g = pj.grounds[0];
                app::LaneHead& h = g.lanes[kLead];
                for (int i = 0; i < h.len; ++i) app::freshStep(app::stepAt(g, kLead, i), h.gate);
                app::setSource(h, app::SRC_EUCLID);
                h.euK = h.len / 2;
                h.euR = 0;
                h.base = 7;
                app::flipStep(pj, g, kLead, 0);
                app::flipStep(pj, g, kLead, 0);
                pj.scale = (uint8_t)scaleNow;
            });
            r.play(4);
            std::vector<int> v;
            for (const Note& n : r.lane(kLead)) v.push_back(n.pitch);
            return v;
        };
        for (int scale : {1, 2, 10, 11, 12}) {   // MAJOR, MINOR, MAJ PENT, MIN PENT, BLUES
            const std::vector<int> v = pitches(scale);
            int apart = 0;
            for (int x : v) apart += x != v[0];
            CHECK(v.size() >= 16 && apart == 0, "a rhythm's pressed step and its untouched hits, SCALE %s: %d of %zu on another note", app::kScales[scale].name, apart, v.size());
        }
    }
    {   // PITCH turned from FOLLOWS KEY to OWN NOTES rewrites nothing: the scale run is the notes it was
        Run key(makeBand), own([](app::Project& pj) { makeBand(pj); pj.grounds[0].lanes[kLead].pitch = (uint8_t)app::Follow::Free; });
        key.play(4);
        own.play(4);
        const std::vector<Note> a = key.lane(kLead), b = own.lane(kLead);
        int differ = 0;
        for (size_t k = 0; k < a.size() && k < b.size(); ++k) differ += a[k].tick != b[k].tick || a[k].pitch != b[k].pitch;
        CHECK(a.size() == b.size() && a.size() >= 32 && differ == 0, "a KEY lane turned to OWN NOTES: %d of %zu notes moved", differ, a.size());
        CHECK(!memcmp(key.pj->grounds[0].steps, own.pj->grounds[0].steps, sizeof key.pj->grounds[0].steps), "and no step was written");
    }
    {   // a lane kept as a Phrase is its positions, with no marks; a step pasted on a lane that counts another way lands on its position there
        static app::Project pj;
        makeBand(pj);
        app::Ground& g = pj.grounds[0];
        static app::Phrase ph;
        int lost = 0, wrong = 0;
        g.lanes[kLead].len = 32;
        app::stepsToPhrase(pj, g, kLead, (uint8_t)app::Role::Lead, false, ph, lost);
        for (int i = 0; i < 32; i += 2) wrong += !app::stepOn(ph.steps[i]) || app::phraseNotch(ph.steps[i]) != (i / 2) % 8 || app::stepMarks(ph.steps[i]);
        CHECK(ph.len == 32 && wrong == 0, "a KEY lane as a Phrase: %d of 16 notes not the degree the lane had", wrong);
        static app::Clipboard clip;
        clip.putStep(pj, 0, kLead, 6);   // degree 3 of the lead
        app::pasteStep(pj, g, app::stepPos(kBass, 20), clip.step(), pj.sounds[kBass]);   // onto the bass, a CHORD lane, in the second bar
        app::pasteStep(pj, g, app::stepPos(kFree, 20), clip.step(), pj.sounds[kFree]);   // and onto the lane that counts semitones
        CHECK(clip.step().notch == 3 && app::stepNotch(pj, g, kBass, app::stepAt(g, kBass, 20)) == 3 && app::stepNotch(pj, g, kFree, app::stepAt(g, kFree, 20)) == 3,
              "a pasted step is on its position: %d on the CHORD lane, %d on the IN KEY lane", app::stepNotch(pj, g, kBass, app::stepAt(g, kBass, 20)), app::stepNotch(pj, g, kFree, app::stepAt(g, kFree, 20)));
    }
    {   // a World's hit on a KEY lane is kept as the position it played: PRINTed, each step plays the note that was heard there. (ROOT a C in A
        // minor: a position read as a stored note would sound a third up.)
        static app::HitRing ring;
        Run r([](app::Project& pj) {
            play::makeWorldsFireflies(pj);
            pj.key = kKeyA;
            pj.scale = kMinor;
            for (int l = 0; l < 4; ++l) {
                app::LaneHead& h = pj.grounds[0].lanes[l];
                h.pitch = (uint8_t)app::Follow::Key;
                h.root = 60;
                h.base = 0;
                h.range = 4;
                h.stray = 0;
                if (pj.sounds[l].engine == core::unit::Sampler) pj.sounds[l].engine = core::unit::Fm;
            }
        });
        r.seq->setHitRing(&ring);
        r.play(6);
        app::Ground& g = r.pj->grounds[0];
        const int W = g.bars * cap::kStepsPerBar, T = cap::kTicksPerStep;
        const int32_t last = ring.lastStep();
        std::vector<std::vector<int>> heard((size_t)(4 * W));   // by lane, and the step of the Ground the hit fell nearest
        int kinds[128] = {}, distinct = 0, hits = 0;
        for (const Note& n : r.sink.notes) {
            const int32_t slot = (int32_t)((n.tick + T / 2) / T);
            if (n.lane >= 4 || slot <= last - W || slot > last) continue;
            heard[(size_t)(n.lane * W + slot % W)].push_back(n.pitch);
            if (!kinds[n.pitch]++) ++distinct;
        }
        static app::PrintPlan plan;
        for (int l = 0; l < 4; ++l) {
            app::planPrint(ring, 0, l, W, 16, plan);
            app::applyPrint(*r.pj, g, l, plan, nullptr, 0);
            hits += plan.hits;
        }
        const size_t before = r.sink.notes.size();
        r.play(2);
        int printed = 0, wrong = 0;
        for (size_t k = before; k < r.sink.notes.size(); ++k) {
            const Note& n = r.sink.notes[k];
            if (n.lane >= 4) continue;
            const std::vector<int>& was = heard[(size_t)(n.lane * W) + ((n.tick + T / 2) / T) % (uint32_t)W];
            ++printed;
            wrong += std::find(was.begin(), was.end(), n.pitch) == was.end();
        }
        CHECK(app::heardFrom(g.lanes[0]) == app::SRC_STEPS && hits >= 8 && distinct >= 2, "four lanes a World plays, printed: %d hits on %d notes", hits, distinct);
        CHECK(printed >= 8 && wrong == 0, "PRINT of a World's KEY lanes: %d of %d steps play another note than was heard there", wrong, printed);
    }
    {   // A Phrase's note is a position and the semitone beside it (app/Model.h phraseAbove). A lead with notes outside its scale and a bass with
        // notes a semitone under a chord tone, kept as Phrases, play from them; printed back to steps, from the Phrase and from what was heard
        // (the hit ring), the same again; and with KEY moved every note of the lead moves as one. The lead plays every note its steps played.
        // On the bass (it counts chord tones) a note outside the scale is kept; a note of the scale beside a chord tone goes to the tone under
        // it, where it stays in the scale under every chord. A chord, and an arpeggio, is the harmony at its position: no semitone moves it.
        static const int kBeside[16] = {0, 0, 1, 0, -1, 1, 0, -1, 1, 0, 0, 1, 0, 0, 1, 0};   // A B C# D D# F# G G#, A# B C D# E F G# A
        static int g_as = 0, g_key = kKeyA, g_arp = 0;   // 0 steps, 1 Phrases, 2 Phrases printed to steps; 3 and 4: the lead's Phrase on the bass, as it is and with its semitones off
        static app::HitRing ring;
        const auto build = [](app::Project& pj) {
            makeBand(pj);
            pj.key = (uint8_t)g_key;
            app::Ground& g = pj.grounds[0];
            g.lanes[kLead].len = 32;
            g.lanes[kBass].arp.mode = (uint8_t)g_arp;
            for (int i = 0; i < 32; i += 2) app::setStepNotch(pj, g, kLead, i, (i / 2) % 8, kBeside[i / 2]);
            for (int i = 2; i < g.lanes[kBass].len; i += cap::kStepsPerBar) {
                on(pj, g, kBass, i); app::setStepNotch(pj, g, kBass, i, 3, -1);           // a semitone under the chord's root, an octave up: G# E B F# over Am F C G
                on(pj, g, kBass, i + 4); app::setStepNotch(pj, g, kBass, i + 4, 1, -1);   // ... and one under its third: B G# D# A#
            }
            app::setStepNotch(pj, g, kPad, 0, 1, -1);   // the pad's first chord, written on B over A minor
            for (int k = 0; g_as && k < (g_as >= 3 ? 1 : 3); ++k) {
                static const int kLanes[3] = {kLead, kBass, kPad};
                static const app::Role kRoles[3] = {app::Role::Lead, app::Role::Bass, app::Role::Chord};
                const int l = kLanes[k];
                static app::Phrase ph;
                static app::PrintPlan plan;
                int lost = 0;
                app::stepsToPhrase(pj, g, l, (uint8_t)kRoles[k], false, ph, lost);
                ph.id = (uint16_t)(app::kOwnPhraseId0 + k);
                strcpy(ph.name, "MINE");
                int beside = 0;
                for (int i = 0; i < ph.len; ++i) beside += app::stepOn(ph.steps[i]) && app::phraseAbove(ph.steps[i]);
                // the lead: its seven sharps a pass; the bass: the five outside the scale (not E and B under F and C, not B under A minor); none on an arpeggio or a chord
                CHECK(beside == (l == kLead ? 7 : l == kBass && !g_arp ? 5 : 0), "lane %d as a Phrase%s: %d notes with a semitone beside their position", l, g_arp ? ", an arpeggio" : "", beside);
                if (l == kLead) CHECK(app::phraseNotch(ph.steps[8]) == 3 && app::phraseAbove(ph.steps[8]) == 1, "D sharp is D and one over");
                if (l == kBass && !g_arp) CHECK(app::phraseNotch(ph.steps[2]) == 3 && app::phraseAbove(ph.steps[2]) == -1 && app::phraseNotch(ph.steps[6]) == 0 && !app::phraseAbove(ph.steps[6]),
                                                "G sharp is one under the root; B over A minor is the root (%d, %d)", app::phraseNotch(ph.steps[6]), app::phraseAbove(ph.steps[6]));
                if (l == kPad) CHECK(ph.kind == (uint8_t)app::Role::Chord && app::phraseNotch(ph.steps[0]) == 0, "the pad's chord on B is at the root's position: %d", app::phraseNotch(ph.steps[0]));
                for (int i = 0; g_as == 4 && i < ph.len; ++i) app::setPhraseNotch(ph.steps[i], app::phraseNotch(ph.steps[i]));
                app::keepPhrase(pj, ph);
                app::LaneHead& h = g.lanes[g_as >= 3 ? kBass : l];
                if (g_as >= 3) h.len = ph.len;
                app::setSource(h, app::SRC_PHRASE);
                h.phrase = ph.id;
                h.rotate = 0;
                if (g_as == 2 && l != kPad) { app::planPhrasePrint(ph, h, plan); app::applyPrint(pj, g, l, plan, nullptr, 0); }   // (a chord Phrase's print is the page's: it writes the chord too)
            }
        };
        typedef std::map<int, std::multiset<int>> Heard;   // by lane and place in the Ground: the pitches there
        const int W = 4 * cap::kStepsPerBar * cap::kTicksPerStep;
        enum { kOnce, kPrinted, kTwice };   // the Ground once; once, what was heard printed, and once more; twice, nothing printed (the last two: the second pass)
        const auto pitches = [&](int as, int key, int arp, int how) {
            g_as = as;
            g_key = key;
            g_arp = arp;
            Run r(build);
            if (how == kPrinted) r.seq->setHitRing(&ring);
            r.play(4);
            if (how == kPrinted) {
                static app::PrintPlan plan;
                app::Ground& g = r.pj->grounds[0];
                for (int l : {kLead, kBass}) { app::planPrint(ring, 0, l, g.bars * cap::kStepsPerBar, 16, plan); app::applyPrint(*r.pj, g, l, plan, nullptr, 0); }
            }
            if (how != kOnce) r.play(4);
            Heard v;
            const uint32_t first = how == kOnce ? 0 : (uint32_t)W + (uint32_t)cap::kTicksPerStep;   // (the first play ends a step into the next pass)
            for (const Note& n : r.sink.notes)
                if ((n.lane == kLead || n.lane == kBass || n.lane == kPad) && n.tick >= first && n.tick < first + (uint32_t)W) v[n.lane * W + (int)(n.tick % (uint32_t)W)].insert(n.pitch);
            return v;
        };
        const auto inScale = [](int pitch) { return app::scaleHas(kMinor, app::mod(pitch - kKeyA, 12)); };
        for (int arp = 0; arp < 2; ++arp) {
            const Heard steps = pitches(0, kKeyA, arp, kOnce), phrases = pitches(1, kKeyA, arp, kOnce);
            int outside = 0, differ = 0, toTone = 0;
            for (const auto& x : steps) {
                for (int pitch : x.second) outside += x.first / W == kLead && !inScale(pitch);
                if (phrases.count(x.first) && phrases.at(x.first) == x.second) continue;
                // the one difference there may be: the bass's single note of the scale, played as the chord tone under it
                const int was = *x.second.begin(), is = phrases.count(x.first) ? *phrases.at(x.first).begin() : -1;
                if (!arp && x.first / W == kBass && x.second.size() == 1 && inScale(was) && is >= was - 4 && is < was) ++toTone;
                else ++differ;
            }
            CHECK(outside == 14 && steps.size() >= 60, "the lead's steps: %d notes outside the scale, %zu places", outside, steps.size());
            CHECK(phrases.size() == steps.size() && differ == 0 && toTone == (arp ? 0 : 3),
                  "a lead, a bass%s and a pad as Phrases: %d places are not the steps', %d scale notes of the bass on the chord tone under them", arp ? " that arpeggiates" : "", differ, toTone);
            static const struct { const char* what; int as, how, ref; } kWays[] = {{"printed to steps", 2, kOnce, kOnce}, {"heard, and that printed", 1, kPrinted, kTwice}};
            for (const auto& w : kWays) {
                const Heard v = pitches(w.as, kKeyA, arp, w.how), ref = w.ref == kOnce ? phrases : pitches(1, kKeyA, arp, w.ref);
                int apart = 0;
                for (const auto& x : v) apart += !ref.count(x.first) || ref.at(x.first) != x.second;
                CHECK(v.size() == ref.size() && v.size() >= 60 && apart == 0, "the Phrases %s%s: %d of %zu places are not the Phrases' (%zu)", w.what, arp ? ", the bass an arpeggio" : "", apart, v.size(), ref.size());
            }
            const Heard up = pitches(1, kKeyA + 2, arp, kOnce);
            int lead = 0, apart = 0;
            for (const auto& x : up) {
                if (x.first / W != kLead) continue;
                ++lead;
                apart += !steps.count(x.first) || app::mod(*x.second.begin() - *steps.at(x.first).begin(), 12) != 2;
            }
            CHECK(lead == 32 && apart == 0, "the lead's Phrase with KEY up two: %d of %d notes not two semitones up", apart, lead);
            // the sequencer's own rule, with a Phrase no lane made: the lead's, sharps and all, on the bass. A single note takes its semitone; an arpeggio does not
            const Heard with = pitches(3, kKeyA, arp, kOnce), without = pitches(4, kKeyA, arp, kOnce);
            int moved = 0;
            for (const auto& x : with) moved += x.first / W == kBass && (!without.count(x.first) || without.at(x.first) != x.second);
            CHECK(arp ? moved == 0 : moved == 14, "the lead's Phrase on the bass%s: %d places move with its semitones", arp ? ", an arpeggio" : "", moved);
        }
        g_as = g_arp = 0;
        g_key = kKeyA;
    }
}

// The page and the sound are one maths (issue 1935): a lane on each lens that moves a note, its steps written in one scale on positions -7 to 14
// (single notes, chord steps, and steps turned on that no hand wrote), then played in another scale and on another BASE. What the sequencer
// starts on every step is what the pages' reader (app/LaneNotes.h: the pictures, the glides, the step page's note name) gives for it.
int g_written = kMinor, g_played = kMinor, g_based = 0;
constexpr int kPosLo = -7, kPosHi = 14;
const app::Follow kLensOf[4] = {app::Follow::Chord, app::Follow::ToChord, app::Follow::Key, app::Follow::InKey};
void lensBand(app::Project& pj) {
    makeBand(pj);
    pj.scale = (uint8_t)g_written;
    app::Ground& g = pj.grounds[0];
    static const uint8_t kKinds[] = {1, 8, 11, 10};   // MAJ, MIN7, 5TH, MIN9: a triad, a seventh, two notes, a ninth
    for (int l = 0; l < 4; ++l) {
        app::LaneHead& h = g.lanes[l];
        h.pitch = (uint8_t)kLensOf[l];
        app::clearLaneLocks(g, l);
        for (int i = 0; i < cap::kMaxSteps; ++i) app::freshStep(app::stepAt(g, l, i), h.gate);
        for (int i = 0; i < h.len; ++i) {
            if (i % 8 == 7) { app::setStepOn(app::stepAt(g, l, i), true); continue; }   // on, and no hand wrote it: the lane's resting position
            on(pj, g, l, i, kPosLo + (i * 5) % (kPosHi - kPosLo + 1));
            if (i % 8 == 3 && l != kBass) app::setLock(g, app::stepPos(l, i), (uint8_t)(app::kLockStep + app::LS_CHORD), kKinds[(i / 8) % 4]);   // (a CHORD lane's chord is led from the one before: testStackSpreadBorrow)
        }
    }
    pj.scale = (uint8_t)g_played;
    for (int l = 0; l < 4; ++l) g.lanes[l].base = (int8_t)g_based;
}
void testPageAndSound() {
    g_opts = Opts{};
    long steps = 0, apart[4] = {}, drawn = 0, named = 0;
    for (g_written = 0; g_written < app::kScaleCount; ++g_written)
        for (g_played = 0; g_played < app::kScaleCount; ++g_played)
            for (g_based = -3; g_based <= 2; g_based += (g_written + g_played) % 3 == 0 ? 1 : 5) {   // (every pair on BASE -3 and 2, a third of them on every BASE between)
                Run r(lensBand);
                r.play(4);
                const app::Project& pj = *r.pj;
                const app::Ground& g = pj.grounds[0];
                for (int l = 0; l < 4; ++l) {
                    const app::LaneHead& h = g.lanes[l];
                    const app::ChordPlace written;
                    app::LaneNotes page(pj, g, h, written);
                    const std::vector<Note> heard = r.lane(l);
                    for (int i = 0; i < h.len; ++i) {
                        const app::StepCore& st = app::stepAt(g, l, i);
                        const int chord = app::lockValue(g, app::stepPos(l, i), (uint8_t)(app::kLockStep + app::LS_CHORD), 0);
                        int see[app::kMaxChordNotes], draw[app::kMaxChordNotes];
                        const app::LaneNote own = app::ownNote(g, l, st);
                        const int n = page.at(app::laneLens(pj, h, l), i, own.sp, chord, 0, 0, see);
                        std::vector<int> a, b;
                        for (int k = 0; k < n; ++k) a.push_back(app::clampi(see[k], 0, 127));
                        for (const Note& x : heard) if (x.tick == (uint32_t)(i * cap::kTicksPerStep)) b.push_back(x.pitch);
                        std::sort(a.begin(), a.end());
                        std::sort(b.begin(), b.end());
                        ++steps;
                        if (a != b && !apart[l]++) printf("  lane %d step %d (written in scale %d, played in %d, BASE %d): the page %d note(s) from %d, the sound %zu from %d\n", l, i, g_written, g_played, g_based, n, a.empty() ? -1 : a[0], b.size(), b.empty() ? -1 : b[0]);
                        if (kLensOf[l] != app::Follow::Key && kLensOf[l] != app::Follow::InKey) continue;   // (the pictures hold a chord's lane on the Ground's first chord)
                        const int d = app::drawnNotes(pj, g, l, own, chord, 0, 0, draw);
                        std::vector<int> c(draw, draw + d);
                        std::sort(c.begin(), c.end());
                        drawn += c != b;
                        named += !chord && app::stepPitch(pj, g, l, own) != (b.empty() ? -1 : b[0]);
                    }
                }
            }
    printf("  page and sound: %ld steps laid side by side\n", steps);
    CHECK(steps > 100000, "the page and the sound were laid side by side on %ld steps", steps);
    CHECK(apart[kBass] == 0, "FOLLOWS CHORD: the page and the sound part on %ld steps", apart[kBass]);
    CHECK(apart[kPad] == 0, "TO CHORD: the page and the sound part on %ld steps", apart[kPad]);
    CHECK(apart[kLead] == 0, "FOLLOWS KEY: the page and the sound part on %ld steps", apart[kLead]);
    CHECK(apart[kFree] == 0, "IN KEY: the page and the sound part on %ld steps", apart[kFree]);
    CHECK(drawn == 0 && named == 0, "the pictures' notes and the step page's note name are the sound's on the key's lanes: %ld and %ld are not", drawn, named);
}

int main() {
    testSamplerFollows();
    testAutoByRole();
    testProgression();
    testStackSpreadBorrow();
    testWander();
    testStray();
    testGroundLanding();
    testWorldAdvance();
    testTurnaround();
    testTap();
    testOwn();
    testStoredNotes();
    testPageAndSound();
    printf("harmony: %d failed\n", fails);
    return fails ? 1 : 0;
}
