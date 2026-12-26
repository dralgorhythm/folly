// THIN (issue 2018, app/Thin.h), on the sequencer alone: which hits of a lane rest, whatever plays it. What HOME says and what is heard are the same.
//   ctest --test-dir tests/build -R '^thin$'
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <set>
#include <vector>

#include "WorldProjects.h"
#include "app/Print.h"
#include "app/Sequencer.h"
#include "app/Thin.h"
#include "app/Transport.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr int kLane = 1;
constexpr uint32_t kRate = 44100;

struct Sink : app::NoteSink {
    std::vector<app::NoteStart> hits;
    int32_t noteOn(const app::NoteStart& s, int) override { hits.push_back(s); return (int32_t)hits.size(); }
    void noteOff(int, int32_t, int) override {}
};

// `bars` bars of a song, from PLAY: lane kLane's hits
std::vector<app::NoteStart> play(app::Project& pj, int bars) {
    app::Transport tp;
    Sink sink;
    const std::unique_ptr<app::Sequencer> seq(new app::Sequencer(pj, tp, sink));
    seq->setSampleRate(kRate);
    for (int b = 0; b < 2 * cap::kLanes; ++b) seq->process(32, 0);   // (stopped, as the panel is before PLAY)
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    const uint64_t frames = (uint64_t)bars * cap::kStepsPerBar * kRate * 60 / pj.bpm / 4;
    for (uint64_t f = 0; f + 32 < frames; f += 32) seq->process(32, (uint32_t)(f * 1000 / kRate));
    std::vector<app::NoteStart> v;
    for (const app::NoteStart& h : sink.hits) if (h.lane == kLane) v.push_back(h);
    return v;
}
std::set<int> places(const std::vector<app::NoteStart>& hits, int len) {
    std::set<int> v;
    for (const app::NoteStart& h : hits) v.insert((int)((h.tick + cap::kTicksPerStep / 2) / cap::kTicksPerStep) % len);
    return v;
}
std::set<int> left(const app::Ground& g) {
    std::set<int> v;
    const app::ThinCut cut = app::thinCut(g, kLane);
    for (int i = 0; i < g.lanes[kLane].len; ++i) if (app::stepPlays(g, kLane, i, false) && !cut.rests(app::stepAt(g, kLane, i), i)) v.insert(i);
    return v;
}

void bare(app::Project& pj) { play::makeWorldsFireflies(pj); app::LaneHead& h = pj.grounds[0].lanes[kLane]; h.over = 0; h.source = app::SRC_STEPS; h.len = cap::kStepsPerBar; h.lean = 0; }
void write(app::Ground& g, const char* hits) {   // x a hit, o a loud one, . a soft one
    for (int i = 0; hits[i]; ++i) {
        app::StepCore& s = app::stepAt(g, kLane, i);
        app::freshStep(s, 64);
        app::setStepOn(s, hits[i] != '-');
        s.vel = hits[i] == 'o' ? 120 : hits[i] == '.' ? 40 : 90;
    }
}

void testSteps() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    app::LaneHead& h = g.lanes[kLane];
    write(g, "xxxxxxxxxxxxxxxx");
    const std::vector<uint8_t> was((const uint8_t*)&g, (const uint8_t*)&g + sizeof g);
    size_t before = 17;
    std::set<int> had;
    for (int r = 0; r <= app::kThinAll; r += 4) {   // more THIN, never a hit that was gone before
        h.rests = (uint8_t)r;
        const std::set<int> seen = left(g), heard = places(play(*pj, 2), h.len);
        CHECK(seen == heard, "THIN %d: HOME shows %zu, %zu are heard", r, seen.size(), heard.size());
        CHECK(seen.size() <= before && (r == 0 || std::includes(had.begin(), had.end(), seen.begin(), seen.end())), "THIN %d brings one back", r);
        const app::ThinCut cut = app::thinCut(*pj, g, kLane);
        CHECK(cut.left == seen.size() && cut.of == 16, "HOME counts them");
        before = seen.size();
        had = seen;
        if (r == 24) CHECK(!seen.count(15) && seen.count(0) && seen.count(4) && seen.count(8), "the sixteenths go first");
        if (r == 72) CHECK(seen == (std::set<int>{0, 4, 8, 12}), "three quarters gone: the beats are left");
    }
    CHECK(had == std::set<int>{0}, "the strongest never rests");
    h.rests = 0;
    CHECK(!memcmp(was.data(), &g, sizeof g), "nothing written changes");
    CHECK(places(play(*pj, 1), 16).size() == 16, "and back at nothing they all play");

    write(g, "x---.---x---.-o-");   // its own: how loud they are, not a scale of ours
    h.rests = 40;
    CHECK(left(g) == (std::set<int>{0, 8, 14}), "the two soft ones rest");
    for (int i = 0; i < 16; ++i) app::stepAt(g, kLane, i).vel /= 3;
    CHECK(left(g).size() == 3 && left(g).count(0), "a quiet lane thins as a loud one does");
    write(g, "x---------------");
    h.rests = app::kThinAll;
    CHECK(places(play(*pj, 1), 16).size() == 1, "a lane of one hit keeps it");
}

void testEuclidReadAheadAndSpeed() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    app::LaneHead& h = g.lanes[kLane];
    write(g, "xxxxxxxxxxxxxxxx");
    h.rests = 50;
    for (int i = 0; i < 16; ++i) app::stepAt(g, kLane, i).micro = (int8_t)(i % 3 == 0 ? -5 : 0);   // read a step ahead of its line
    CHECK(places(play(*pj, 2), 16) == left(g), "a hit read ahead rests too");
    for (int i = 0; i < 16; ++i) app::stepAt(g, kLane, i).micro = 0;
    app::setStepRate(h, app::PR_HALF);
    CHECK(play(*pj, 2).size() == left(g).size(), "at half SPEED the same ones rest, once in two bars");
    app::setStepRate(h, app::PR_NORMAL);
    app::spreadHits(g, kLane, 8);
    CHECK(left(g).size() == 4 && places(play(*pj, 2), 16) == left(g), "EUCLID's hits thin: %zu left", left(g).size());
}

// What the Ground gets to and what plays every time round: only those are counted, and only those keep the others quiet
void testOnlyWhatIsHeardCounts() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    app::LaneHead& h = g.lanes[kLane];
    h.len = 32;
    g.bars = 1;
    write(g, "x---x---.---.---o---o---o---o---");   // a lane longer than its Ground: the second bar is never reached
    h.rests = app::kThinAll;
    int n = app::thinCut(*pj, g, kLane).of;
    CHECK(app::thinCut(*pj, g, kLane).left == 1 && n == 4 && places(play(*pj, 2), 16) == std::set<int>{0}, "the strongest of the bar that plays is left: of %d", n);
    h.len = 16;
    write(g, "o---x---x---x---");
    app::stepAt(g, kLane, 0).cond = app::condAofB(4, 4);   // the loudest, one pass in four
    n = app::thinCut(*pj, g, kLane).of;
    CHECK(app::thinCut(*pj, g, kLane).left == 1 && n == 3 && play(*pj, 3).size() >= 3, "one that waits for its pass doesn't keep the others quiet");
}

// A phrase is right from its first bar, and HOME counts it
void testPhraseFromTheStart() {
    for (const int rate : {(int)app::PR_HALF, (int)app::PR_NORMAL, (int)app::PR_DOUBLE}) {
        const std::unique_ptr<app::Project> pj(new app::Project);
        bare(*pj);
        app::Ground& g = pj->grounds[0];
        app::LaneHead& h = g.lanes[kLane];
        write(g, "oxxxx.x.oxxxxxx.");
        app::Phrase& p = pj->phrases[0];
        p = app::Phrase();
        p.id = 7;
        p.len = 16;
        for (int i = 0; i < 16; ++i) p.steps[i] = app::stepAt(g, kLane, i);
        h.phrase = p.id;
        app::lanePlays(h, app::SRC_PHRASE);
        app::setPhraseRate(h, rate);
        h.rests = 50;
        g.bars = 1;
        const int n = app::thinCut(*pj, g, kLane).of, left = app::thinCut(*pj, g, kLane).left;
        const auto hits = play(*pj, 4);
        std::vector<int> bar(4);
        for (const app::NoteStart& x : hits) ++bar[(x.tick + 1) / (cap::kTicksPerStep * cap::kStepsPerBar) % 4];
        CHECK(n == (rate == app::PR_HALF ? 8 : rate == app::PR_DOUBLE ? 32 : 16) && left < n, "hits counted: %d of %d", left, n);
        CHECK(bar[0] == left && bar[1] == left && bar[2] == left, "rate %d: every bar the same, as HOME says: %d %d %d, %d", rate, bar[0], bar[1], bar[2], left);
    }
}

// Eight that are alike in every bar: one rests a click, four bars long too, and a step written while it plays is heard as HOME shows it
void testOneAClick() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    app::LaneHead& h = g.lanes[kLane];
    h.len = 64;
    g.bars = 4;
    write(g, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-");
    for (int held = 0; held < 32; ++held) {
        h.rests = (uint8_t)(held ? (held - 1) * 100 / 32 + 1 : 0);
        CHECK(app::thinCut(*pj, g, kLane).left == 32 - held, "%d rest: %d left", held, app::thinCut(*pj, g, kLane).left);
    }
    h.rests = 50;
    CHECK(places(play(*pj, 4), 64) == left(g), "and those are heard");
}

// A step that seldom comes weighs less than one that always does, and a phrase counts only what a Ground at BREAK lets it play
void testChanceAndBreak() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    write(g, "o---x---x---x---");
    app::stepAt(g, kLane, 0).prob = 10;
    g.lanes[kLane].rests = 100;
    CHECK(left(g) == std::set<int>{8}, "a sure hit is the one that is left, not a loud one that comes one time in ten");
    for (int i = 0; i < 16; ++i) app::stepAt(g, kLane, i).prob = 10;
    CHECK(left(g) == std::set<int>{0}, "a lane of chances keeps its strongest");

    bare(*pj);
    write(g, "-x-o-x---x---x--");
    app::Phrase& p = pj->phrases[0];
    p = app::Phrase();
    p.id = 7;
    p.len = 16;
    for (int i = 0; i < 16; ++i) p.steps[i] = app::stepAt(g, kLane, i);
    app::setStepOn(p.steps[4], true);
    p.steps[4].vel = 60;
    app::LaneHead& h = g.lanes[kLane];
    h.phrase = p.id;
    app::lanePlays(h, app::SRC_PHRASE);
    h.len = 16;
    h.rests = 100;
    g.rest = app::EN_BREAK;
    CHECK(app::thinCut(*pj, g, kLane).of == 1 && places(play(*pj, 2), 16) == std::set<int>{4}, "at BREAK the phrase's one beat plays: of %d", app::thinCut(*pj, g, kLane).of);
}

// A step written while it plays: soon what sounds is what HOME counts again
void testWrittenMeanwhile() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    write(g, "x---x---x---x---");
    g.lanes[kLane].rests = 50;
    app::Transport tp;
    Sink sink;
    const std::unique_ptr<app::Sequencer> seq(new app::Sequencer(*pj, tp, sink));
    seq->setSampleRate(kRate);
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    const auto bars = [&](int n) { for (uint64_t f = 0; f < (uint64_t)n * 16 * kRate * 60 / pj->bpm / 4; f += 32) seq->process(32, 0); };
    bars(2);
    const std::set<int> was = left(g);
    for (const int i : {4, 12}) app::stepAt(g, kLane, i).vel = 24;
    for (const int i : {0, 8}) app::stepAt(g, kLane, i).vel = 10;
    bars(1);
    sink.hits.clear();
    bars(2);
    std::vector<app::NoteStart> v;
    for (const app::NoteStart& h : sink.hits) if (h.lane == kLane) v.push_back(h);
    CHECK(left(g) != was && places(v, 16) == left(g), "what sounds is what is left of the new steps");
}

// Another World, or the same one on another Ground, is weighed against its own hits
void testRingStartsAfresh() {
    app::ThinRing r;
    for (int i = 0; i < 16; ++i) r.heard(kLane, 112, (uint32_t)i, 1);
    int soft = 0;
    for (int i = 0; i < 16; ++i) { r.heard(kLane, 64, (uint32_t)i, 2); soft += !r.rests(kLane, 75, 64, (uint32_t)i); }
    CHECK(soft > 0, "a soft line after a loud one is not silent");
    for (int i = 0; i < 100; ++i) r.heard(kLane, 64, (uint32_t)i % 64, 2);   // (round and round)
    soft = 0;
    for (int i = 0; i < 16; ++i) { r.heard(kLane, 64, (uint32_t)(100 + i) % 64, 2); soft += !r.rests(kLane, 75, 64, (uint32_t)(100 + i) % 64); }
    CHECK(soft == 4, "a quarter of a bar of equal hits is left: %d", soft);
}

void testWorldAndPhrase() {
    for (const bool phrase : {false, true}) {
        size_t last = ~(size_t)0;
        std::vector<app::NoteStart> all;
        for (const int r : {0, 30, 60, 100}) {
            const std::unique_ptr<app::Project> pj(new app::Project);
            play::makeWorldsFireflies(*pj);
            app::LaneHead& h = pj->grounds[0].lanes[kLane];
            if (phrase) {
                bare(*pj);
                write(pj->grounds[0], "o.x.x.x.o.x.x.x.");
                app::Phrase& p = pj->phrases[0];
                p = app::Phrase();
                p.id = 7;
                p.len = 16;
                for (int i = 0; i < 16; ++i) p.steps[i] = app::stepAt(pj->grounds[0], kLane, i);
                h.phrase = p.id;
                app::lanePlays(h, app::SRC_PHRASE);
                h.len = 16;
            }
            h.rests = (uint8_t)r;
            const auto hits = play(*pj, 24);   // (long enough for a World that starts softly to be as loud as it gets)
            CHECK(!hits.empty() && hits.size() < last, "%s, THIN %d: %zu hits, %zu before", phrase ? "phrase" : "World", r, hits.size(), last);
            if (!r) all = hits;
            for (const app::NoteStart& x : hits)
                CHECK(std::any_of(all.begin(), all.end(), [&](const app::NoteStart& a) { return a.tick == x.tick && a.vel01 == x.vel01; }), "THIN plays only what was there");
            if (r) CHECK(hits.size() * 100 > all.size() * (size_t)(100 - r) * 6 / 10, "THIN %d takes about that much: %zu of %zu", r, hits.size(), all.size());
            last = hits.size();
        }
    }
}

void testFollowerAndPrint() {
    const std::unique_ptr<app::Project> pj(new app::Project);
    bare(*pj);
    app::Ground& g = pj->grounds[0];
    write(g, "xxxxxxxxxxxxxxxx");
    g.lanes[kLane].rests = 50;
    app::LaneHead& f = g.lanes[kLane + 1];
    f.over = 0; f.source = app::SRC_FOLLOW; f.follow = kLane; f.rests = 0; f.lean = 0;
    app::Transport tp;
    Sink sink;
    const std::unique_ptr<app::Sequencer> seq(new app::Sequencer(*pj, tp, sink));
    seq->setSampleRate(kRate);
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    for (int k = 0; k < 4000; ++k) seq->process(32, (uint32_t)k);
    int own = 0, echo = 0;
    for (const app::NoteStart& h : sink.hits) { own += h.lane == kLane; echo += h.lane == kLane + 1; }
    CHECK(own > 0 && own - echo <= 1 && echo <= own, "who follows plays what is left: %d and %d", own, echo);
}

}  // namespace

int main() {
    testSteps();
    testEuclidReadAheadAndSpeed();
    testOnlyWhatIsHeardCounts();
    testPhraseFromTheStart();
    testRingStartsAfresh();
    testChanceAndBreak();
    testWrittenMeanwhile();
    testOneAClick();
    testWorldAndPhrase();
    testFollowerAndPrint();
    printf("thin: %d failed\n", fails);
    return fails != 0;
}
