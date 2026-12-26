// Phrases on the sequencer (F02, #308; design 15): a SRC_PHRASE lane plays its phrase's steps (not its own), from ROTATE, at RATE, a new pick
// lands on the next bar line, a missing phrase is silence, only BREAK thins it (to the beats), a step before its line sounds there, and a chord
// phrase plays the lane's chord. Properties on the sequencer alone (no UI, no audio).
//   ctest --test-dir tests/build -R phrases
#include <stdio.h>
#include <string.h>

#include <vector>

#include "app/FactoryPhrases.h"
#include "app/Roles.h"
#include "app/Sequencer.h"
#include "app/Transport.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kStep = cap::kTicksPerStep, kBar = core::kTicksPerBar;
constexpr int kLane = 0, kOther = 1;
constexpr uint16_t kA = 101, kB = 102, kChordId = 103;

struct Note { uint32_t tick; int lane, pitch; uint64_t on, off; };
struct Sink : app::NoteSink {
    std::vector<Note> notes;
    uint64_t block = 0;   // the sample the block being rendered starts on
    int32_t noteOn(const app::NoteStart& s, int offset) override {
        notes.push_back({s.tick, s.lane, s.pitch, block + (uint64_t)offset, 0});
        return (int32_t)notes.size() - 1;
    }
    void noteOff(int, int32_t h, int offset) override { if (h >= 0 && h < (int32_t)notes.size()) notes[h].off = block + (uint64_t)offset; }
};

// Phrase A: 16 steps, on at 0 3 6 9 12 15 (notes 0..5); B: on at 1 and 9; the chord phrase: on at 0 and 8, kind CHORD.
app::Phrase phrase(uint16_t id, std::initializer_list<int> on, uint8_t kind = 0, int len = 16) {
    app::Phrase p;
    memset(&p, 0, sizeof(p));
    p.id = id;
    p.kind = kind;
    p.len = (uint8_t)len;
    strcpy(p.name, "TEST");
    int k = 0;
    for (int i : on) {
        app::StepCore& s = p.steps[i];
        app::setStepOn(s, true);
        app::setPhraseNotch(s, (int8_t)k++);
        s.vel = 100;
        s.gate = 16;
        s.prob = 100;
        s.energy = app::packEnergy(app::EN_BREAK, app::EN_PEAK, 1);
    }
    return p;
}

uint16_t g_factory = 0;   // a factory phrase's id to keep in the table too
struct Opts { uint16_t id = kA; uint8_t rotate = 0, rate = app::PR_NORMAL, rest = app::EN_PEAK, pitch = 0; int len = 16; int8_t micro = 0; };
Opts g;

void build(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& gr = pj.grounds[0];
    gr.bars = 4;
    gr.rest = g.rest;
    for (int l = 0; l < app::kLanes; ++l) {
        for (int i = 0; i < cap::kMaxSteps; ++i) app::setStepOn(app::stepAt(gr, l, i), false);
        gr.lanes[l].len = 16;
        if (pj.sounds[l].engine == core::unit::Sampler) pj.sounds[l].engine = core::unit::Fm;
    }
    app::Phrase a = phrase(kA, {0, 3, 6, 9, 12, 15});
    a.steps[6].micro = g.micro;
    app::keepPhrase(pj, a);
    app::keepPhrase(pj, phrase(kB, {1, 9}));
    app::keepPhrase(pj, phrase(kChordId, {0, 8}, (uint8_t)app::Role::Chord));
    for (int i = 0; g_factory && i < app::factoryPhraseCount(); ++i) {
        app::Phrase f;
        if (app::factoryPhrase(i, f) && f.id == g_factory) app::keepPhrase(pj, f);
    }
    app::LaneHead& h = gr.lanes[kLane];
    for (int i = 0; i < 16; ++i) app::setStepOn(app::stepAt(gr, kLane, i), true);   // the lane's own steps: never heard while it plays a phrase
    app::setSource(h, app::SRC_PHRASE);
    h.phrase = g.id;
    h.rotate = g.rotate;
    h.rates = g.rate;
    h.len = (uint8_t)g.len;
    h.root = 60;
    h.pitch = g.pitch;
}

struct Run {
    app::Project* pj = new app::Project;
    app::Transport tp;
    Sink sink;
    app::Sequencer* seq;
    Run() {
        build(*pj);
        seq = new app::Sequencer(*pj, tp, sink);
        seq->setSampleRate(kRate);
    }
    ~Run() { delete seq; delete pj; }
    template <class F> void play(int bars, F each) {
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
        const uint64_t frames = (uint64_t)bars * 16 * kRate * 60 / pj->bpm / 4;
        for (uint64_t f = 0; f < frames; f += 32) {
            each(*this);
            sink.block = f;
            seq->process(32, (uint32_t)(f * 1000 / kRate));
        }
    }
    void play(int bars) { play(bars, [](Run&) {}); }
    std::vector<uint32_t> ticks(int l, uint32_t below = 0xffffffff) const {
        std::vector<uint32_t> v;
        for (const Note& n : sink.notes) if (n.lane == l && n.tick < below) v.push_back(n.tick);
        return v;
    }
};

std::vector<uint32_t> expect(std::initializer_list<int> steps, int bars, int every = 16) {
    std::vector<uint32_t> v;
    for (int b = 0; b < bars * 16 / every; ++b)
        for (int s : steps) v.push_back((uint32_t)((b * every + s) * kStep));
    return v;
}
void show(const char* what, const std::vector<uint32_t>& v) {
    printf("  %s:", what);
    for (uint32_t t : v) printf(" %u", t);
    printf("\n");
}
bool same(const char* what, const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    if (got == want) return true;
    show("got", got);
    show("want", want);
    printf("  (%s)\n", what);
    return false;
}

void testPlays() {
    g = Opts{};
    Run r;
    r.play(2);
    CHECK(same("A", r.ticks(kLane, 2 * kBar), expect({0, 3, 6, 9, 12, 15}, 2)), "a phrase lane plays its phrase's steps, not its own");
    CHECK(r.ticks(kOther).empty(), "nothing else plays");
}
void testRotate() {
    g = Opts{};
    g.rotate = 2;   // lane step i plays phrase step i + 2: 1 4 7 10 13 (and 14 plays 0)
    Run r;
    r.play(1);
    CHECK(same("rotate", r.ticks(kLane, kBar), expect({1, 4, 7, 10, 13, 14}, 1)), "ROTATE 2");
}
void testLengthAndRate() {
    g = Opts{};
    g.len = 8;   // LENGTH 8: the phrase's first 8 steps, twice a bar
    Run a;
    a.play(1);
    CHECK(same("len 8", a.ticks(kLane, kBar), expect({0, 3, 6}, 1, 8)), "LENGTH 8");
    g = Opts{};
    g.rate = app::PR_HALF;   // HALF: phrase step k on lane step 2k
    Run h;
    h.play(2);
    CHECK(same("half", h.ticks(kLane, 2 * kBar), expect({0, 6, 12}, 2)), "RATE HALF");
    g = Opts{};
    g.rate = app::PR_DOUBLE;   // DOUBLE: phrase steps 2i and 2i+1 on lane step i, the second half a step on
    Run d;
    d.play(1);
    std::vector<uint32_t> want;
    for (int rep = 0; rep < 2; ++rep)
        for (int k : {0, 3, 6, 9, 12, 15}) want.push_back((uint32_t)(rep * 8 * kStep + k * kStep / 2));
    CHECK(same("double", d.ticks(kLane, kBar), want), "RATE DOUBLE");
}
void testLandsOnBar() {
    g = Opts{};
    Run r;
    r.play(3, [](Run& x) { if (x.tp.gstep == 4) x.pj->grounds[0].lanes[kLane].phrase = kB; });   // picked in bar 1: lands on bar 2
    std::vector<uint32_t> want = expect({0, 3, 6, 9, 12, 15}, 1);
    for (int b = 1; b < 3; ++b) for (int s : {1, 9}) want.push_back((uint32_t)(b * kBar + s * kStep));
    CHECK(same("B on the bar", r.ticks(kLane, 3 * kBar), want), "a new phrase lands on the next bar line");
}
void testLandsNow() {   // SHIFT: a PhraseNow landing on the Step grid takes the pick at the next step line, mid-bar (F03b)
    g = Opts{};
    Run r;
    bool posted = false;
    r.play(2, [&](Run& x) {
        if (!posted && x.tp.gstep == 4) {
            x.pj->grounds[0].lanes[kLane].phrase = kB;
            posted = x.tp.landings.push(core::Landing{core::LandKind::PhraseNow, core::LandGrid::Step, (uint8_t)kLane, 0, 0});
        }
    });
    CHECK(posted, "the landing was posted");
    // A until the landing's step line (0 3, and 6 from A unless B took it), then B: 9 in bar 0, 1 9 in bar 1
    std::vector<uint32_t> got = r.ticks(kLane, 2 * kBar);
    std::vector<uint32_t> want = {0, 3 * kStep, 9 * kStep, kBar + 1 * kStep, kBar + 9 * kStep};
    CHECK(same("B now", got, want), "SHIFT: the new phrase lands on the next step line, not the bar");
}
void testMissing() {
    g = Opts{};
    g.id = 999;
    Run r;
    r.play(1);
    CHECK(r.ticks(kLane).empty(), "a missing phrase is silence");
    g.id = 0;
    Run z;
    z.play(1);
    CHECK(z.ticks(kLane).empty(), "phrase 0 is silence");
}
void testEnergyThins() {
    g = Opts{};
    g.rest = app::EN_BREAK;   // only BREAK thins: ranks 0 and 1 sound, the bar line and the beats (0 and 12 of A)
    Run b;
    b.play(1);
    CHECK(same("break", b.ticks(kLane, kBar), expect({0, 12}, 1)), "Energy BREAK thins a phrase to its beats");
    g.rest = app::EN_GROUND;   // at rest a phrase plays as written
    Run r;
    r.play(1);
    g.rest = app::EN_PEAK;
    Run p;
    p.play(1);
    CHECK(r.ticks(kLane, kBar).size() > 2 && same("ground", r.ticks(kLane, kBar), p.ticks(kLane, kBar)), "at GROUND a phrase plays every hit it plays at PEAK");
    g.rest = app::EN_LIFT;
    Run l;
    l.play(1);
    CHECK(same("lift", l.ticks(kLane, kBar), p.ticks(kLane, kBar)), "and at LIFT");
}
void testEarly() {
    g = Opts{};
    g.micro = -6;   // step 6 a quarter step early: sounds before its line
    Run r;
    r.play(2);
    std::vector<uint32_t> want = expect({0, 3, 6, 9, 12, 15}, 2);
    for (uint32_t& t : want) if (t % kBar == 6 * kStep) t -= 6;
    CHECK(same("early", r.ticks(kLane, 2 * kBar), want), "a phrase step before its line sounds there");
}
void testChordPhrase() {
    g = Opts{};
    g.id = kChordId;
    g.pitch = (uint8_t)app::Follow::Chord;
    Run r;
    r.play(1);
    int at0 = 0, at8 = 0;
    for (const Note& n : r.sink.notes) { at0 += n.lane == kLane && n.tick == 0; at8 += n.lane == kLane && n.tick == 8 * kStep; }
    CHECK(at0 >= 3 && at8 >= 3, "a chord phrase on a CHORD lane plays the chord (%d and %d notes)", at0, at8);
}

// Two of F04's factory phrases: LONG NOTE (lead, 32 steps, three hits held four steps at gate 120) and BURST ROLL (hat: a 4-hit ratchet on step 8)
uint16_t factoryId(const char* name) {
    for (int i = 0; i < app::factoryPhraseCount(); ++i) {
        app::Phrase f;
        if (app::factoryPhrase(i, f) && !strcmp(f.name, name)) return f.id;
    }
    return 0;
}
void testFactoryPhrases() {
    g = Opts{};
    g_factory = g.id = factoryId("LONG NOTE");
    g.len = 32;
    CHECK(g.id != 0, "LONG NOTE in the factory bank");
    Run l;
    l.play(2);
    const std::vector<uint32_t> want = {0, 16 * kStep, 24 * kStep};
    CHECK(same("long note", l.ticks(kLane, 2 * kBar), want), "LONG NOTE's hits");
    const double stepSamples = kRate * 60.0 / l.pj->bpm / 4;
    int held = 0;
    for (const Note& n : l.sink.notes) held += n.lane == kLane && n.off > n.on && (n.off - n.on) / stepSamples > 3.5;
    CHECK(held >= 3, "LONG NOTE's notes held past three and a half steps (%d)", held);
    g = Opts{};
    g_factory = g.id = factoryId("BURST ROLL");
    CHECK(g.id != 0, "BURST ROLL in the factory bank");
    Run b;
    b.play(1);
    int roll = 0;
    for (uint32_t t : b.ticks(kLane, kBar)) roll += t >= 8u * kStep && t < 9u * kStep;
    CHECK(roll == 4, "BURST ROLL: step 8 ratchets four times (%d)", roll);
    g_factory = 0;
}

void testUnmutedInTheBar() {   // muted over the bar line and let go inside the bar: it plays on at once, and what is picked by then is what plays
    g = Opts{};
    Run r;
    const auto mute = [](Run& x, int on) { x.tp.landings.push(core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)kLane, 0, (uint16_t)on}); };
    mute(r, 1);
    int last = -1;
    r.play(3, [&](Run& x) {
        if (x.tp.gstep == last) return;
        last = x.tp.gstep;
        if (last == 4) mute(r, 0);        // (lands on step 5)
        if (last == 20) mute(r, 1);
        if (last == 28) x.pj->grounds[0].lanes[kLane].phrase = kB;
        if (last == 36) mute(r, 0);
    });
    std::vector<uint32_t> want;
    for (int s : {6, 9, 12, 15, 16, 19, 41}) want.push_back((uint32_t)(s * kStep));
    CHECK(same("unmuted", r.ticks(kLane, 3 * kBar), want), "an unmuted phrase lane plays from the step it is let go on");
}
}   // namespace

int main() {
    testFactoryPhrases();
    testPlays();
    testRotate();
    testLengthAndRate();
    testLandsOnBar();
    testLandsNow();
    testUnmutedInTheBar();
    testMissing();
    testEnergyThins();
    testEarly();
    testChordPhrase();
    printf("phrases: %d failed\n", fails);
    return fails ? 1 : 0;
}
