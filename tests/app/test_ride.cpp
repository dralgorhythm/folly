// RIDE (worlds/World.h `ride`): a lane reads its own steps in the order a world gives: a simple world first, then
// SWITCHYARD's doors held by hand.
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "ScreenStates.h"
#include "app/Cards.h"
#include "app/Deck.h"
#include "app/FactoryPhrases.h"
#include "app/PhraseBank.h"
#include "app/Print.h"
#include "app/Starters.h"
#include "worlds/Registry.h"

static int checks = 0, fails = 0;
#define CHECK(c, ...) \
    do { \
        ++checks; \
        if (!(c)) { \
            ++fails; \
            printf("FAIL "); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

namespace {
int gAsked = 0;
bool gPlain = false;
uint16_t gFlags = 0;
void reset(void*, uint32_t, const uint8_t*) {}
void tick(void*, const worlds::WorldIn&, worlds::WorldOut&) {}
uint16_t ride(const void*, const worlds::WorldIn& in) {
    ++gAsked;
    // the tests that turn the order play two bars from PLAY
    const int w = (int)(in.tick / cap::kTicksPerStep % worlds::kRideSteps);
    // how far round from the clock's step
    return (uint16_t)(gPlain ? 0 : (((worlds::kRideSteps - 1 - 2 * w) & worlds::kRideStep) | gFlags));
}
worlds::WorldDesc yard() {
    worlds::WorldDesc d = {997, "Yard", {{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}}, 0, {}, {}, 1, reset, tick, nullptr};
    d.ride = ride;
    return d;
}
const worlds::WorldDesc kYard = yard();

struct Heard {
    core::Tick tick;
    int lane, pitch;
};
struct Notes : NoteSink {
    std::vector<Heard> all;
    int32_t noteOn(const NoteStart& s, int) override {
        all.push_back({s.tick, s.lane, s.pitch});
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

// Lane 0 has every step on, lane 1 the even ones.
std::vector<Heard> play(int ride0, bool world, int len = 32, int micro = 0, int bars = 2, int phraseRateOf = -1) {
    static Project pj;
    makeNewProject(pj);
    Ground& g = pj.grounds[0];
    g.bars = (uint8_t)bars;
    for (int li = 0; li < 2; ++li) {
        setSource(g.lanes[li], SRC_STEPS);
        g.lanes[li].len = (uint8_t)len;
        for (int i = 0; i < len; ++i) {
            StepCore& sc = stepAt(g, li, i);
            freshStep(sc, 8);
            setStepNotch(pj, g, li, i, i - 16);
            setStepOn(sc, li == 0 || i % 2 == 0);
            sc.micro = (int8_t)(i % 3 ? micro : 0);
        }
    }
    for (int li = 2; li < kLanes; ++li) g.lanes[li].len = 0;
    if (phraseRateOf >= 0) {   // lane 0 plays a phrase that holds what its steps held
        Phrase& ph = pj.phrases[0];
        ph = Phrase{};
        ph.id = 7;
        ph.len = (uint8_t)len;
        // a phrase's step has no lane's marks
        for (int i = 0; i < len; ++i) {
            ph.steps[i] = stepAt(g, 0, i);
            setPhraseNotch(ph.steps[i], phraseNotch(ph.steps[i]));
        }
        setSource(g.lanes[0], SRC_PHRASE);
        g.lanes[0].phrase = 7;
        setPhraseRate(g.lanes[0], phraseRateOf);
    }
    setRide(g.lanes[0], ride0);
    if (world) {
        g.worlds[0].type = kYard.id;
        g.worlds[0].quantize = 0;
    }
    Notes out;
    const std::unique_ptr<Transport> tp(new Transport);
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    tp->pat = 0;
    tp->playing = 1;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < (bars == 2 ? 2 : 2 * bars) * cap::kStepsPerBar; ++b)
        seq->process(64, (uint32_t)b);
    return out.all;
}
std::vector<int> pitches(const std::vector<Heard>& h, int lane, int bars = 2) {
    std::vector<int> p;
    for (const Heard& x : h)
        if (x.lane == lane && x.tick < (core::Tick)(bars * cap::kStepsPerBar * cap::kTicksPerStep))
            p.push_back(x.pitch);
    return p;
}
std::vector<core::Tick> ticks(const std::vector<Heard>& h, int lane) {
    std::vector<core::Tick> p;
    for (const Heard& x : h)
        if (x.lane == lane && x.tick < (core::Tick)(2 * cap::kStepsPerBar * cap::kTicksPerStep)) p.push_back(x.tick);
    return p;
}

// ---- HANDS: SHUNT is off, so every tram is at home and door d plays steps 4d to 4d + 3
struct Press {
    double at;
    int key;
    bool up;
};   // `at` in steps; below 0: before PLAY
// when: the step each hit was heard at
struct Take {
    std::vector<Heard> all;
    std::vector<double> when;
    int root[2];
    PrintPlan printed;
};
Take press(const std::vector<Press>& keys, int cut, bool phrase = false, bool only10 = false,
           const std::vector<int>& early = {}) {
    static Project pj;
    makeNewProject(pj);
    Ground& g = pj.grounds[0];
    g.bars = 2;
    for (int li = 0; li < kLanes; ++li) g.lanes[li].len = 0;
    for (int li = 0; li < 2; ++li) {
        setSource(g.lanes[li], SRC_STEPS);
        g.lanes[li].len = 32;
        for (int i = 0; i < 32; ++i) {
            StepCore& sc = stepAt(g, li, i);
            freshStep(sc, 8);
            setStepNotch(pj, g, li, i, i - 16);
            setStepOn(sc, !only10 || i == 10);
            sc.micro = (int8_t)(std::find(early.begin(), early.end(), i) != early.end() ? -6 : 0);
        }
    }
    if (phrase) {
        Phrase& ph = pj.phrases[0];
        ph = Phrase{};
        ph.id = 7;
        ph.len = 32;
        for (int i = 0; i < 32; ++i) {
            ph.steps[i] = stepAt(g, 0, i);
            setPhraseNotch(ph.steps[i], phraseNotch(ph.steps[i]));
        }
        setSource(g.lanes[0], SRC_PHRASE);
        g.lanes[0].phrase = 7;
    }
    setRide(g.lanes[0], 1);
    g.worlds[0].type = core::unit::Switchyard;
    g.worlds[0].quantize = 0;
    const uint8_t knobs[] = {0, 0, (uint8_t)(cut * 32 + 16), 127};
    memcpy(g.worlds[0].knobs, knobs, sizeof knobs);
    Take out;
    Notes notes;
    const std::unique_ptr<Transport> tp(new Transport);
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, notes));
    static HitRing ring;
    seq->setHitRing(&ring);
    tp->pat = 0;
    const auto send = [&](const Press& p) {
        LiveHit h{LiveHit::kHands, 0, 0, 0, 0};
        h.key = (uint8_t)p.key;
        h.up = p.up;
        tp->live.push(h);
    };
    size_t next = 0;
    for (; next < keys.size() && keys[next].at < 0; ++next) {
        send(keys[next]);
        seq->process(64, 0);
    }
    tp->playing = 1;
    const double perStep = 44100.0 * 60.0 / pj.bpm / cap::kStepsPerBeat;
    for (int b = 0; b * 64 < 32 * perStep; ++b) {
        const double at = b * 64 / perStep;
        for (; next < keys.size() && keys[next].at <= at; ++next) send(keys[next]);
        seq->process(64, (uint32_t)b);
        while (out.when.size() < notes.all.size()) out.when.push_back(at);
    }
    out.all = notes.all;
    planPrint(ring, 0, 0, 32, 8, out.printed);
    for (int li = 0; li < 2; ++li) out.root[li] = g.lanes[li].root;
    return out;
}
std::string steps(const Take& t, int lane = 0, int from = 0, int to = 16) {   // a word a line; two on a line are joined
    std::vector<std::string> on((size_t)to);
    for (const Heard& h : t.all) {
        const int s = (int)(h.tick / cap::kTicksPerStep);
        if (h.lane == lane && s < to)
            on[(size_t)s] += (on[(size_t)s].empty() ? "" : "+") + std::to_string(h.pitch - t.root[lane] + 16);
    }
    std::string out;
    for (int s = from; s < to; ++s) out += (on[(size_t)s].empty() ? "." : on[(size_t)s]) + " ";
    return out;
}

void hands() {
    enum { kBeat1, k8th, k16th, k32nd };   // CUT's stops
    const auto is = [](const Take& t, const char* want, const char* what, int lane = 0) {
        const std::string got = steps(t, lane);
        CHECK(got == want, "%s:\n  plays %s\n  wants %s", what, got.c_str(), want);
    };
    for (bool phrase : {false, true}) {
        is(press({}, k16th, phrase), "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 ", "nothing held");
        const Take held = press({{4.7, 2, false}, {8.8, 2, true}}, k16th, phrase);
        is(held, "0 1 2 3 4 8 8 8 8 9 10 11 12 13 14 15 ",
           "door 3 held at 1/16, from the next line until its piece ends");
        is(held, "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 ", "... the lane beside it plays on", 1);
        is(press({{4.7, 2, false}, {7.2, 2, true}}, k8th, phrase), "0 1 2 3 4 8 9 8+7 8 9 10 11 12 13 14 15 ",
           "at 1/8, let go just after its piece ended");
        is(press({{4.7, 2, false}, {7.8, 2, true}}, k8th, phrase), "0 1 2 3 4 8 9 8 9 9 10 11 12 13 14 15 ",
           "... and in the next one: it ends");
        is(press({{4.7, 2, false}, {10.5, 2, true}}, kBeat1, phrase), "0 1 2 3 4 8 9 10 11 8 9 10 11 13 14 15 ",
           "a beat at a time");
        const Take late = press({{4.3, 2, false}, {6.8, 2, true}}, k16th, phrase);
        is(late, "0 1 2 3 4+8 8 8 7 8 9 10 11 12 13 14 15 ", "a little late, it plays on the line just gone");
        for (size_t i = 0; i < late.all.size(); ++i)
            if (late.all[i].lane == 0 && late.all[i].pitch == late.root[0] + 8 - 16) {
                CHECK(late.when[i] >= 4.25 && late.when[i] < 4.4, "... at once: at step %.2f", late.when[i]);
                break;
            }
        is(press({{4.7, 2, false}, {6.3, 2, true}}, k16th, phrase), "0 1 2 3 4 8 8+6 7 8 9 10 11 12 13 14 15 ",
           "let go a little late, that line is the clock's");
        is(press({{4.6, 2, false}, {4.8, 2, true}}, k16th, phrase), "0 1 2 3 4 8 6 7 8 9 10 11 12 13 14 15 ",
           "a tap between two lines plays once");
        is(press({{4.2, 2, false}, {4.3, 2, true}}, k16th, phrase), "0 1 2 3 4+8 5 6 7 8 9 10 11 12 13 14 15 ",
           "... and one just after a line too");
        is(press({{4.2, 1, false}, {5.8, 1, true}}, k16th, phrase), "0 1 2 3 4 4 6 7 8 9 10 11 12 13 14 15 ",
           "the step that sounds already is not struck twice");
        is(press({{4.7, 2, false}, {6.7, 5, false}, {10.7, 5, true}, {11.7, 2, true}}, k16th, phrase),
           "0 1 2 3 4 8 8 20 8 20 8 8 12 13 14 15 ", "two doors take turns, the newest first");
        is(press({{4.7, 2, false}, {6.6, 5, false}, {6.8, 5, true}, {8.8, 2, true}}, k16th, phrase),
           "0 1 2 3 4 8 8 8 8 9 10 11 12 13 14 15 ",
           "a second key that comes and goes between two lines leaves the first alone");
        is(press({{-1, 2, false}, {3.8, 2, true}}, k16th, phrase), "8 8 8 8 4 5 6 7 8 9 10 11 12 13 14 15 ",
           "down at PLAY, it plays from the first line");
        is(press({{-1, 2, false}, {-1, 2, true}}, k16th, phrase), "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 ",
           "... and not when it was up again");
        // a lane with nothing in the piece plays the first step it has in that beat; a whole beat plays as it is
        is(press({{4.7, 2, false}, {8.8, 2, true}}, k16th, phrase, true), ". . . . . 10 10 10 10 . 10 . . . . . ",
           "one hit in the beat, in pieces of 1/16");
        is(press({{4.7, 2, false}, {8.8, 2, true}}, k8th, phrase, true), ". . . . . 10 . 10 . . 10 . . . . . ",
           "... of 1/8");
        is(press({{4.7, 2, false}, {8.8, 2, true}}, kBeat1, phrase, true), ". . . . . . . 10 . . 10 . . . . . ",
           "... and whole");
        is(press({{4.7, 3, false}, {8.8, 3, true}}, k16th, phrase, true), ". . . . . . . . . . 10 . . . . . ",
           "nothing in the beat: silence");
    }
    // SWAP crosses the two doors held for as long as it is those two.
    is(press({{4.7, 2, false}, {4.8, 5, false}, {5.1, 8, false}, {5.15, 8, true}, {5.3, 5, true}, {12.8, 2, true}},
             k16th),
       "0 1 2 3 4 20 20 20 20 20 20 20 20 13 14 15 ",
       "SWAP, and one door up at once: the other has the tram that came to it");
    is(press({{4.7, 2, false}, {4.8, 5, false}, {5.1, 8, false}, {5.15, 8, true}, {5.3, 2, true}, {12.8, 5, true}},
             k16th),
       "0 1 2 3 4 20+8 8 8 8 8 8 8 8 13 14 15 ", "... whichever of them it is");
    is(press({{4.7, 2, false},
              {4.8, 5, false},
              {5.1, 8, false},
              {5.15, 8, true},
              {5.3, 1, false},
              {12.8, 1, true},
              {12.8, 2, true},
              {12.8, 5, true}},
             k16th),
       "0 1 2 3 4 20+4 8 20 4 8 20 4 8 13 14 15 ", "a third door that joins: each has its own");
    is(press({{4.7, 2, false}, {4.8, 5, false}, {12.8, 2, true}, {12.85, 5, true}}, k16th),
       "0 1 2 3 4 20 8 20 8 20 8 20 8 13 14 15 ", "two doors let go together: back in time at once");
    is(press({{4.7, 2, false}, {4.8, 5, false}, {12.1, 5, true}, {12.2, 2, true}}, k16th),
       "0 1 2 3 4 20 8 20 8 20 8 20 8+12 13 14 15 ", "... or a little after a line");
    is(press({{4.7, 2, false}, {4.8, 5, false}, {10.1, 5, true}, {10.2, 2, true}}, kBeat1),
       "0 1 2 3 4 20 21 22 23 8 9+8 10 11 13 14 15 ", "... in the middle of a piece, which goes on to its end");
    is(press({{4.7, 2, false}, {8.7, 5, false}, {8.8, 2, true}, {8.9, 5, true}}, k16th),
       "0 1 2 3 4 8 8 8 8 20 10 11 12 13 14 15 ", "a tap as the first door goes up is still one turn");
    const Take twice = press({{4.7, 2, false}, {6.8, 2, true}}, k32nd);
    is(twice, "0 1 2 3 4 8+8 8+8 7 8 9 10 11 12 13 14 15 ", "at 1/32 each step plays twice");
    is(press({{4.7, 2, false}, {8.8, 2, true}}, k16th, false, false, {9}), "0 1 2 3 4 8 8 8 8 9 10 11 12 13 14 15 ",
       "a step that starts early plays on its line when the clock's door goes on");
    is(press({{4.9, 2, false}, {8.8, 2, true}}, k16th, false, false, {5}), "0 1 2 3 4+5 8 8 8 8 9 10 11 12 13 14 15 ",
       "one that has sounded ahead of the line a hold begins on doesn't take the hold's first piece away");
    for (bool phrase : {false, true}) {
        const Take t = press({{4.3, 2, false}, {6.8, 2, true}}, k16th, phrase);
        std::string got;
        for (int i = 0; i < 10; ++i)
            got += (stepOn(t.printed.steps[i]) ? std::to_string(stepNote(t.printed.steps[i]) + 16) : std::string(".")) +
                " ";
        CHECK(got == "0 1 2 3 8 8 8 7 8 9 ", "printed: %s", got.c_str());
    }
}

// A key a little late plays the line again. For PRINT, a World that hears the lane, a step's condition and the bar's
// count it was played once.
int gBlock = 0;
std::vector<int> gTicked, gHeard;   // in blocks, and in ticks
void earTick(void*, const worlds::WorldIn& in, worlds::WorldOut&) {
    gTicked.push_back(gBlock);
    for (int i = 0; i < in.nHeard; ++i) gHeard.push_back((int)in.tick);
}
const worlds::WorldDesc kEar = {998,     "Ear",  {{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}}, 0, {}, {}, 1, reset,
                                earTick, nullptr};
struct Sounds : NoteSink {
    struct Note {
        int block, lane, pitch, end;
    };
    std::vector<Note> all;
    int32_t noteOn(const NoteStart& s, int) override {
        all.push_back({gBlock, s.lane, s.pitch, -1});
        return (int32_t)all.size();
    }
    void noteOff(int, int32_t handle, int) override {
        if (handle > 0 && all[(size_t)handle - 1].end < 0) all[(size_t)handle - 1].end = gBlock;
    }
};
void lateKey() {
    constexpr int kPad = 6, kWith = 7;   // one that rides, one that follows it
    worlds::lend(&kEar);
    // `later`: blocks, so that a World's tick falls due in one of them; `line`: 31 is the Ground's last
    for (bool phrase : {false, true})
        for (uint8_t cond : {(uint8_t)COND_ALWAYS, (uint8_t)COND_FIRST})
            for (int lead : {0, -6})
                for (int later : {0, 1, 2, 3})
                    for (int line : {4, 31}) {
                        static Project pj;
                        makeNewProject(pj);
                        Ground& g = pj.grounds[0];
                        g.bars = 2;
                        for (int li = 0; li < kLanes; ++li) g.lanes[li].len = 0;
                        LaneHead& h = g.lanes[kPad];
                        setSource(h, SRC_STEPS);
                        h.len = 32;
                        for (int i = 0; i < 32; ++i) {
                            StepCore& sc = stepAt(g, kPad, i);
                            freshStep(sc, 8);
                            setStepNotch(pj, g, kPad, i, i - 16);
                            setStepOn(sc, true);
                            sc.cond = cond;
                            sc.gate = 64;   // two steps: the first hit still sounds when the second comes
                            sc.micro = (int8_t)(i == (line + 1) % 32 ? lead : 0);
                        }
                        if (phrase) {
                            Phrase& ph = pj.phrases[0];
                            ph = Phrase{};
                            ph.id = 7;
                            ph.len = 32;
                            for (int i = 0; i < 32; ++i) {
                                ph.steps[i] = stepAt(g, kPad, i);
                                setPhraseNotch(ph.steps[i], phraseNotch(ph.steps[i]));
                            }
                            setSource(h, SRC_PHRASE);
                            h.phrase = 7;
                        }
                        setRide(h, 1);
                        setSource(g.lanes[kWith], SRC_FOLLOW);
                        g.lanes[kWith].follow = kPad;
                        g.lanes[kWith].len = 32;
                        g.worlds[0].type = core::unit::Switchyard;
                        g.worlds[1].type = kEar.id;
                        g.worlds[1].hear = kPad;
                        const uint8_t knobs[] = {0, 0, 80, 127};
                        memcpy(g.worlds[0].knobs, knobs, sizeof knobs);
                        Sounds out;
                        const std::unique_ptr<Transport> tp(new Transport);
                        const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
                        static HitRing ring;
                        seq->setHitRing(&ring);
                        tp->pat = 0;
                        tp->playing = 1;
                        gTicked.clear();
                        gHeard.clear();
                        const double perStep = 44100.0 * 60.0 / pj.bpm / cap::kStepsPerBeat;
                        std::vector<int> stepped;
                        int down = 0;
                        for (gBlock = 0; gBlock * 64 < (line + (line == 4 ? 4.5 : 0.95)) * perStep; ++gBlock) {
                            if (!down && (gBlock - later) * 64 >= (line + 0.3) * perStep) {
                                LiveHit k{LiveHit::kHands, 0, 0, 0, 0};
                                k.key = 2;
                                tp->live.push(k);
                                down = gBlock;
                            }
                            const int was = tp->gstep;
                            seq->process(64, (uint32_t)gBlock);
                            if (tp->gstep != was) stepped.push_back(gBlock);
                        }
                        const std::string which = std::string(phrase ? "a phrase" : "steps") +
                            (line == 4 ? "" : ", the last line") + (cond ? ", FIRST" : "") +
                            (lead ? ", the next one early" : "");
                        for (int li : {kPad, kWith}) {
                            const Sounds::Note *first = nullptr, *again = nullptr;
                            int starts = 0;
                            for (const Sounds::Note& n : out.all)
                                if (n.lane == li) {
                                    const double at = n.block * 64 / perStep;
                                    if (at < line - 0.1 || at > line + 0.8) continue;
                                    ++starts;
                                    (first ? again : first) = &n;
                                }
                            CHECK(starts == 2 && again && again->block <= down + 2,
                                  "%s, lane %d: the line's hit, then the hand's at once (%d starts)", which.c_str(), li,
                                  starts);
                            if (!again) continue;
                            CHECK(again->pitch - first->pitch == 8 - line || li == kWith,
                                  "%s: it is the door's first step (%d on)", which.c_str(),
                                  again->pitch - first->pitch);
                            CHECK(first->end >= 0 && first->end <= again->block,
                                  "%s, lane %d: the first is let go as the second starts (block %d, %d)", which.c_str(),
                                  li, first->end, again->block);
                            CHECK(std::find(stepped.begin(), stepped.end(), again->block) == stepped.end(),
                                  "%s: not in a step's block", which.c_str());
                            CHECK(std::find(gTicked.begin(), gTicked.end(), again->block) == gTicked.end(),
                                  "%s: not in the block of a World's tick", which.c_str());
                            int kept = 0, note = 0;
                            for (int k = 0; k < ring.count(li); ++k)
                                if (ringSlot(ring.at(li, k)) == line) {
                                    ++kept;
                                    note = ring.at(li, k).note;
                                }
                            CHECK(kept == 1 && (li == kWith || note == 8 - 16),
                                  "%s, lane %d: PRINT has one hit on the line, the hand's (%d, note %d)", which.c_str(),
                                  li, kept, note);
                        }
                        if (line == 4)
                            CHECK((int)gHeard.size() == (int)stepped.size(),
                                  "%s: a World that hears the lane hears each line once (%d in %d lines)",
                                  which.c_str(), (int)gHeard.size(), (int)stepped.size());
                    }
    worlds::lend(nullptr);
}

// Several fingers a moment after a line: the first of them plays it again, once.
struct Finger {
    double at;
    int door;
    bool up = false;
};
// {step heard at, the lane's step it is}
std::vector<std::pair<double, int>> attacks(const std::vector<Finger>& fingers, uint8_t cut, int lead) {
    static Project pj;
    makeNewProject(pj);
    Ground& g = pj.grounds[0];
    g.bars = 2;
    for (int li = 0; li < kLanes; ++li) g.lanes[li].len = 0;
    setSource(g.lanes[0], SRC_STEPS);
    g.lanes[0].len = 32;
    for (int i = 0; i < 32; ++i) {
        StepCore& sc = stepAt(g, 0, i);
        freshStep(sc, 8);
        setStepNotch(pj, g, 0, i, i - 16);
        setStepOn(sc, true);
        sc.micro = (int8_t)(i == 5 ? lead : 0);
    }
    setRide(g.lanes[0], 1);
    g.worlds[0].type = core::unit::Switchyard;
    const uint8_t knobs[] = {0, 0, cut, 127};
    memcpy(g.worlds[0].knobs, knobs, sizeof knobs);
    Sounds out;
    const std::unique_ptr<Transport> tp(new Transport);
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    static HitRing ring;
    seq->setHitRing(&ring);
    tp->pat = 0;
    tp->playing = 1;
    const double perStep = 44100.0 * 60.0 / pj.bpm / cap::kStepsPerBeat;
    size_t down = 0;
    int zero = 0;
    for (gBlock = 0; gBlock * 64 < 12.5 * perStep; ++gBlock) {
        for (; down < fingers.size() && gBlock * 64 >= fingers[down].at * perStep; ++down) {
            LiveHit k{LiveHit::kHands, 0, 0, 0, 0};
            k.key = (uint8_t)fingers[down].door;
            k.up = fingers[down].up;
            tp->live.push(k);
        }
        seq->process(64, (uint32_t)gBlock);
        if (!zero && !out.all.empty()) zero = out.all[0].pitch;
    }
    std::vector<std::pair<double, int>> said;
    for (const Sounds::Note& n : out.all) said.push_back({n.block * 64 / perStep, n.pitch - zero});
    int kept[13] = {};
    for (int k = 0; k < ring.count(0); ++k)
        if (ringSlot(ring.at(0, k)) < 13) ++kept[ringSlot(ring.at(0, k))];
    CHECK(kept[4] == 1 && kept[5] + (lead ? 1 : 0) >= 1, "PRINT has one hit on the line (%d, and %d on the next)",
          kept[4], kept[5]);
    return said;
}
void lateFingers() {
    constexpr uint8_t kBeatCut = 0, k16th = 80;
    const auto on = [](const std::vector<std::pair<double, int>>& a, double from, double to) {
        std::vector<int> s;
        for (const auto& x : a)
            if (x.first > from && x.first < to) s.push_back(x.second);
        return s;
    };
    for (const auto& f :
         {std::vector<Finger>{{4.10, 2}, {4.20, 5}}, std::vector<Finger>{{4.08, 2}, {4.18, 5}, {4.28, 6}}}) {
        const auto beat = attacks(f, kBeatCut, 0), piece = attacks(f, k16th, 0);
        CHECK((on(beat, 3.9, 4.9) == std::vector<int>{4, 8}), "%d fingers: the line's hit, then the hand's once (%d)",
              (int)f.size(), (int)on(beat, 3.9, 4.9).size());
        CHECK((on(beat, 4.9, 11.9) == std::vector<int>{9, 10, 11, 20, 21, 22, 23}),
              "... the first door's beat to its end, then the second's");
        CHECK((on(piece, 3.9, 4.9) == std::vector<int>{4, 8}) && on(piece, 4.9, 5.9) == std::vector<int>{20},
              "... and in pieces of a step the second door has the next");
    }
    const auto off = attacks({{4.08, 2}, {4.18, 5}, {4.28, 2, true}}, kBeatCut, 0);
    CHECK((on(off, 3.9, 5.9) == std::vector<int>{4, 8, 21}),
          "the first finger up again at once: that strikes nothing either, and the other's beat goes on (%d hits)",
          (int)on(off, 3.9, 5.9).size());
    for (int lead : {0, -6}) {
        const auto beat = attacks({{4.10, 1}}, kBeatCut, lead), piece = attacks({{4.10, 1}}, k16th, lead);
        CHECK((on(beat, 3.9, 6.9) == std::vector<int>{4, 5, 6}),
              "the door that plays, held: nothing is struck twice (%d hits, the next %s)",
              (int)on(beat, 3.9, 6.9).size(), lead ? "early" : "on its line");
        CHECK((on(piece, 3.9, 6.9) == std::vector<int>{4, 4, 4}),
              "... and in pieces of a step it comes again on each line (%d hits)", (int)on(piece, 3.9, 6.9).size());
    }
}
// A late key must draw the same luck as one in time.
void sameLuck() {
    constexpr int kPhraseLane = 6, kDoor = 5;
    int said = 0;
    for (int lead : {0, -6})
        for (int line = 4; line < 16; ++line) {
            std::vector<int> heard[2][2];   // [in time, late][lane]
            for (int late = 0; late < 2; ++late) {
                static Project pj;
                makeNewProject(pj);
                Ground& g = pj.grounds[0];
                g.bars = 2;
                Phrase& ph = pj.phrases[0];
                ph = Phrase{};
                ph.id = 7;
                ph.len = 32;
                for (int li = 0; li < kLanes; ++li) g.lanes[li].len = 0;
                for (int li : {0, kPhraseLane}) {
                    g.lanes[li].len = 32;
                    setSource(g.lanes[li], li ? SRC_PHRASE : SRC_STEPS);
                    g.lanes[li].phrase = 7;
                    setRide(g.lanes[li], 1);
                    for (int i = 0; i < 32; ++i) {
                        StepCore& sc = li ? ph.steps[i] : stepAt(g, li, i);
                        freshStep(sc, 8);
                        if (li) setPhraseNotch(sc, i - 16);
                        else setStepNotch(pj, g, li, i, i - 16);
                        setStepOn(sc, true);
                        sc.prob = 50;
                        sc.micro = (int8_t)(i % 4 ? lead : 0);
                    }
                }
                g.worlds[0].type = core::unit::Switchyard;
                const uint8_t knobs[] = {0, 0, 0, 127};
                memcpy(g.worlds[0].knobs, knobs, sizeof knobs);
                Sounds out;
                const std::unique_ptr<Transport> tp(new Transport);
                const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
                tp->pat = 0;
                tp->playing = 1;
                const double perStep = 44100.0 * 60.0 / pj.bpm / cap::kStepsPerBeat;
                bool down = false;
                for (gBlock = 0; gBlock * 64 < (line + 3.5) * perStep; ++gBlock) {
                    if (!down && gBlock * 64 >= (line + (late ? 0.2 : -0.4)) * perStep) {
                        LiveHit k{LiveHit::kHands, 0, 0, 0, 0};
                        k.key = kDoor;
                        tp->live.push(k);
                        down = true;
                    }
                    seq->process(64, (uint32_t)gBlock);
                }
                for (const Sounds::Note& n : out.all) {
                    const int step = n.pitch - g.lanes[n.lane].root + 16;
                    if (step / cap::kStepsPerBeat == kDoor) heard[late][n.lane != 0].push_back(step);
                }
            }
            for (int li = 0; li < 2; ++li) {
                CHECK(heard[0][li] == heard[1][li], "line %d, %s%s: %d hits in time, %d late", line,
                      li ? "a phrase" : "steps", lead ? ", early" : "", (int)heard[0][li].size(),
                      (int)heard[1][li].size());
                said += (int)heard[0][li].size();
            }
        }
    CHECK(said > 0 && said < 192, "... and it is luck: %d of 192 hits", said);
}
}   // namespace

int main() {
    hands();
    lateKey();
    lateFingers();
    sameLuck();
    worlds::lend(&kYard);
    const std::vector<Heard> plain = play(0, false);
    const std::vector<int> was = pitches(plain, 0);
    CHECK(was.size() == 32, "the lane as written plays its 32 steps: %d", (int)was.size());

    gPlain = false;
    gAsked = 0;
    const std::vector<Heard> ridden = play(1, true);
    const std::vector<int> now = pitches(ridden, 0);
    CHECK(gAsked > 0, "the world is asked");
    CHECK(now.size() == was.size(), "a ridden lane plays as many hits: %d, %d", (int)now.size(), (int)was.size());
    bool turned = now.size() == was.size();
    for (size_t i = 0; turned && i < now.size(); ++i) turned = now[i] == was[was.size() - 1 - i];
    CHECK(turned, "it reads its steps in the world's order, last to first (first note %d, want %d)",
          now.empty() ? 0 : now[0], was.empty() ? 0 : was.back());
    CHECK(ticks(ridden, 0) == ticks(plain, 0), "... and every hit keeps the clock's time");
    CHECK(pitches(ridden, 1) == pitches(plain, 1) && ticks(ridden, 1) == ticks(plain, 1),
          "a lane that does not ride plays as written beside it");

    gPlain = true;
    const std::vector<Heard> same = play(1, true);
    CHECK(pitches(same, 0) == was && ticks(same, 0) == ticks(plain, 0),
          "a world that answers the plain order changes nothing");

    const std::vector<Heard> none = play(1, false);
    CHECK(pitches(none, 0) == was, "a lane riding an empty slot plays as written");
    const std::vector<Heard> other = play(2, true);
    CHECK(pitches(other, 0) == was, "... and so does one riding the other slot");

    gPlain = false;
    const std::vector<int> written = pitches(play(0, false, 12), 0), shortLane = pitches(play(1, true, 12), 0);
    bool wraps = shortLane.size() == 32 && written.size() == 32;
    for (size_t i = 0; wraps && i < shortLane.size(); ++i) wraps = shortLane[i] == written[(31 - i) % 12];
    CHECK(wraps, "a 12-step lane reads the step named, wrapped at its length (%d hits)", (int)shortLane.size());

    const std::vector<Heard> earlyPlain = play(0, false, 32, -6), early = play(1, true, 32, -6);
    const std::vector<int> ew = pitches(earlyPlain, 0), en = pitches(early, 0);
    // the 33rd hit is the next round's first step, which is early and starts inside these two bars
    bool earlyOk = en.size() == 33 && ew.size() == 32 && en[32] == ew[31];
    for (size_t i = 0; earlyOk && i < 32; ++i) earlyOk = en[i] == ew[31 - i];
    CHECK(earlyOk, "early steps ride too: %d hits ridden, %d as written", (int)en.size(), (int)ew.size());
    int led = 0;
    for (const Heard& x : early)
        if (x.lane == 0 && x.tick % cap::kTicksPerStep) ++led;
    CHECK(led > 0, "... and they still start before their lines (%d do)", led);

    gPlain = true;
    for (int bars : {1, 3})
        for (int len : {12, 32, 48, 64}) {
            const std::vector<int> a = pitches(play(0, false, len, 0, bars), 0, 2 * bars),
                                   b = pitches(play(1, true, len, 0, bars), 0, 2 * bars);
            CHECK(!a.empty() && a == b, "all home in a Ground of %d bars, a lane of %d steps: as written (%d hits, %d)",
                  bars, len, (int)a.size(), (int)b.size());
        }
    gPlain = false;
    gFlags = worlds::kRideHeld | worlds::kRideBack;
    const std::vector<int> flagged = pitches(play(1, true), 0);
    CHECK(flagged == now, "an answer with its flags set still rides");
    // again half a step on
    gFlags = worlds::kRideTwice;
    for (int rate : {-1, (int)PR_NORMAL})
        for (int micro : {0, -6}) {
            const std::vector<Heard> twice = play(1, true, 32, micro, 2, rate);
            gFlags = 0;
            const std::vector<Heard> once = play(1, true, 32, micro, 2, rate);
            gFlags = worlds::kRideTwice;
            const std::vector<int> a = pitches(once, 0), b = pitches(twice, 0);
            // the last early hit is the next two bars': its second falls after these
            bool ok = !a.empty() && b.size() + (micro != 0) == 2 * a.size();
            for (size_t i = 0; ok && 2 * i + 1 < b.size(); ++i)
                ok = b[2 * i] == a[i] && b[2 * i + 1] == a[i] &&
                    ticks(twice, 0)[2 * i + 1] - ticks(twice, 0)[2 * i] == cap::kTicksPerStep / 2;
            CHECK(
                ok,
                "an answer that says twice plays each hit again, half a step on (%d hits, %d; phrase rate %d, %d ticks off)",
                (int)a.size(), (int)b.size(), rate, micro);
            CHECK(pitches(twice, 1) == pitches(once, 1), "... and only on the lane that rides");
        }
    gFlags = 0;

    {
        LaneHead h{};
        setRide(h, 2);
        setStepRate(h, PR_HALF);
        CHECK(rideOf(h) == 2 && stepRate(h) == PR_HALF, "SPEED keeps RIDE (%d) and RIDE keeps SPEED (%d)", rideOf(h),
              stepRate(h));
        setPhraseRate(h, PR_DOUBLE);
        CHECK(rideOf(h) == 2 && stepRate(h) == PR_HALF && phraseRate(h) == PR_DOUBLE,
              "... and a phrase's rate keeps both");
        static Project pj;
        makeNewProject(pj);
        setRide(pj.grounds[0].lanes[0], 1);
        static PrintPlan plan;
        plan = PrintPlan{};
        plan.len = 16;
        applyPrint(pj, pj.grounds[0], 0, plan, nullptr, 0);
        CHECK(rideOf(pj.grounds[0].lanes[0]) == 0, "a printed lane rides no more");
    }

    {
        static Project pj;
        makeNewProject(pj);
        dealStarter(pj, cardId("S08"), 0, true);
        static Phrase store[cap::kPhraseBank];
        static PhraseBank bank;
        bank.init(store, cap::kPhraseBank);
        addFactoryPhrases(bank);
        Ground& g = pj.grounds[0];
        uint16_t kept[cap::kLanes];
        uint32_t drums = 0;
        int n = 0;
        for (int l = 0; l < cap::kLanes; ++l) {
            if (!CardTable::drumLane(pj, g, 0, l)) continue;
            for (int i = 0; i < bank.count(); ++i) {   // as Ui::keepNewDrums
                if (!CardTable::drumsMayPlay(pj, l, bank.at(i)) || g.lanes[l].phrase == bank.at(i).id ||
                    keepPhrase(pj, bank.at(i), kept, n) < 0)
                    continue;
                kept[n++] = bank.at(i).id;
                drums |= 1u << l;
                break;
            }
            setStepRate(g.lanes[l], PR_HALF);
            setRide(g.lanes[l], 2);
        }
        static CardTable table;
        const CardCtx ctx{0, 0, nullptr};
        const Ground was = g;
        const bool landed = table.land(pj, cardId("M30"), ctx);
        bool dealt = false, rides = true, home = true;
        for (int l = 0; l < cap::kLanes; ++l)
            if (drums >> l & 1) {
                dealt |= g.lanes[l].phrase != was.lanes[l].phrase;
                rides &= rideOf(g.lanes[l]) == 2;
            }
        CHECK(landed && drums && dealt && rides, "new drums ride as the old did (landed %d, lanes %x, dealt %d)",
              landed, (unsigned)drums, dealt);
        for (CardSlot at : {CardSlot::When, CardSlot::What, CardSlot::Where})
            if (table.idAt(at)) table.lift(pj, at, ctx);
        for (int l = 0; l < cap::kLanes; ++l)
            home &= g.lanes[l].rates == was.lanes[l].rates && heardFrom(g.lanes[l]) == heardFrom(was.lanes[l]);
        CHECK(home, "... and SPEED and RIDE are the lane's own once the card has gone");
    }

    {
        gPlain = false;
        const std::vector<Heard> pw = play(0, false, 32, 0, 2, PR_NORMAL), pr = play(1, true, 32, 0, 2, PR_NORMAL);
        const std::vector<int> a = pitches(pw, 0), b = pitches(pr, 0);
        bool ok = a.size() == 32 && b.size() == 32;
        for (size_t i = 0; ok && i < 32; ++i) ok = b[i] == a[31 - i];
        CHECK(ok, "a phrase lane reads its phrase in the world's order (%d hits as written, %d ridden)", (int)a.size(),
              (int)b.size());
        CHECK(ticks(pr, 0) == ticks(pw, 0), "... at the clock's times");
        const std::vector<int> ea = pitches(play(0, false, 32, -6, 2, PR_NORMAL), 0),
                               eb = pitches(play(1, true, 32, -6, 2, PR_NORMAL), 0);
        bool early2 = ea.size() == 32 && eb.size() == 33 && eb[32] == ea[31];
        for (size_t i = 0; early2 && i < 32; ++i) early2 = eb[i] == ea[31 - i];
        CHECK(early2, "... and its early hits ride with it, none twice (%d as written, %d ridden)", (int)ea.size(),
              (int)eb.size());
        gPlain = true;
        CHECK(pitches(play(1, true, 32, 0, 2, PR_NORMAL), 0) == a, "all home, the phrase plays as written");
        gPlain = false;
        for (int rate : {(int)PR_HALF, (int)PR_DOUBLE})
            CHECK(pitches(play(1, true, 32, 0, 2, rate), 0) == pitches(play(0, false, 32, 0, 2, rate), 0),
                  "a phrase at another rate (%d) reads the plain order", rate);
    }

    worlds::lend(nullptr);
    printf("ride: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
