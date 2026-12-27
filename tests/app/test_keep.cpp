// KEEP THAT (issue 1482, RowMode::keepThat): what every lane of a Ground just played becomes the next empty Ground. Each Starter plays, is kept, and what was
// kept is played beside what was heard: the same hits, at the same ticks, as hard. Then what it says when it can't, and its one UNDO.
#include <algorithm>

#include "TakeRig.h"
#include "app/Performers.h"
#include "app/Slides.h"
#include "app/Starters.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

using namespace takerig;

namespace {

constexpr int kTicksPerBar = cap::kStepsPerBar * cap::kTicksPerStep;

// One time round of `bars` bars that ends with step `last` of the run, as heard, each hit at its place in the Ground.
std::vector<Heard::Hit> pass(const Rig& r, int last, int bars) {
    std::vector<Heard::Hit> v;
    const long round = (long)bars * kTicksPerBar;
    for (Heard::Hit h : r.sink.hits) {
        const int step = (int)((h.tick + cap::kTicksPerStep / 2) / cap::kTicksPerStep);
        if (step > last || step <= last - bars * cap::kStepsPerBar) continue;
        h.tick = (h.tick + cap::kTicksPerStep / 2) % round;
        v.push_back(h);
    }
    std::sort(v.begin(), v.end());
    return v;
}
std::string text(const std::vector<Heard::Hit>& v, int from) {
    std::string s;
    for (size_t i = from; i < v.size() && i < (size_t)from + 6; ++i)
        s += std::to_string(v[i].tick) + "/" + std::to_string(v[i].lane + 1) + "/" + std::to_string(v[i].pitch) + "/" + std::to_string(v[i].vel) + " ";
    return s;
}
void starter(Rig& r, int s) {
    makeFactoryProject(kNewRow - kDemoRow + s, *r.pj);
    r.ui->undoing().start();
    r.seq->setHitRing(&r.ring);
    r.sv.ring = &r.ring;
}

// Plays `r`'s Ground twice round and a step, keeps it on the SONG page, and plays what was kept from its own PLAY to the same step.
struct Kept {
    std::vector<Heard::Hit> heard, kept;
    std::string said;
    int to = -1;   // the Ground it went to
};
Kept keep(Rig& r, const Project& was) {
    Kept v;
    const int from = r.tp.pat, bars = r.pj->grounds[from].bars, round = bars * cap::kStepsPerBar;
    r.to(2 * round + 1);
    r.songPage();
    r.key(Key::Add);
    v.said = r.toast();
    const int last = r.ring.lastStep() - 1;
    v.heard = pass(r, last, bars);
    for (int g = 0; g < cap::kGrounds; ++g) if (memcmp(&was.grounds[g], &r.pj->grounds[g], sizeof(Ground))) v.to = g;
    if (v.to < 0) return v;
    Rig k;
    starter(k, 0);
    *k.pj = *r.pj;
    k.pj->grounds[from] = r.pj->grounds[v.to];   // (from where it was: the slots stay out of it)
    k.home();
    k.key(Key::Play);
    k.to(last + 2);   // (the same step: a chord is voiced from the one before it, so passes may differ by an inversion)
    v.kept = pass(k, last, bars);
    return v;
}
bool isIn(const std::vector<Heard::Hit>& v, const Heard::Hit& h) {
    for (const Heard::Hit& g : v) if (!(h < g) && !(g < h)) return true;
    return false;
}
int number(const std::string& said) {   // the first number it says
    const size_t at = said.find_first_of("0123456789");
    return at == std::string::npos ? 0 : atoi(said.c_str() + at);
}

void testStarters(bool peak) {
    int cut = 0, all = 0;
    for (int s = 0; s < kStarterCount; ++s) {
        Rig r;
        starter(r, s);
        r.home();
        if (peak) { r.ui->keyDown(Key::Fill); r.rest(20); }
        r.key(Key::Play);
        const std::unique_ptr<Project> was(new Project(*r.pj));
        const Kept k = keep(r, *was);
        if (peak) r.ui->keyUp(Key::Fill);
        const std::string in = std::string(peak ? "FILL held, " : "") + "Starter " + std::to_string(s + 1) + ": ";
        ok(has(k.said, "KEPT") && k.to >= 0, in + k.said);
        ok(r.pj->rowLen == (was->rowLen ? was->rowLen : 1) + 1 && r.pj->row[r.ui->rowCursor()].ground == k.to, in + "a slot of its own, and the picked one: " + slots(*r.pj));
        std::vector<Heard::Hit> gone;
        for (const Heard::Hit& h : k.heard) if (!isIn(k.kept, h)) gone.push_back(h);
        int more = 0;
        for (const Heard::Hit& h : k.kept) more += !isIn(k.heard, h);
        const int told = has(k.said, "DOUBLES MERGED") ? number(k.said) : 0;
        ok(!more, in + std::to_string(more) + " hits that nobody heard: " + text(k.kept, 0));
        int apart = 0;   // ... and at another tick than the hit that stands
        for (const Heard::Hit& h : gone) {
            bool there = false;
            for (const Heard::Hit& g : k.kept) there = there || (g.lane == h.lane && g.tick == h.tick);
            apart += !there;
        }
        ok(!apart == !told, in + std::to_string(gone.size()) + " hits gone, and it said: " + k.said + ": " + text(gone, 0));
        for (const Heard::Hit& h : gone) {   // each fell into a step of its lane that holds another
            bool shared = false;
            for (const Heard::Hit& g : k.kept) shared = shared || (g.lane == h.lane && labs(g.tick / cap::kTicksPerStep - h.tick / cap::kTicksPerStep) <= 1);
            ok(shared, in + "a lost hit shared its step: " + std::to_string(h.tick) + " on lane " + std::to_string(h.lane + 1));
        }
        all += (int)k.heard.size();
        cut += (int)gone.size();
        const int locks = was->grounds[r.tp.pat].nLocks;
        ok(!has(k.said, "LOCKS"), in + "all of its " + std::to_string(locks) + " locks came along");
        r.key(Key::SongK);
        ok(!memcmp(was->grounds, r.pj->grounds, sizeof was->grounds) && slots(*r.pj) == slots(*was), in + "one UNDO takes the Ground and its slot back");
        r.stop();
    }
    ok(cut * 20 < all, "of " + std::to_string(all) + " hits " + std::to_string(cut) + " had no step of their own");
    printf("keep that%s: %d hits heard, %d without a step of their own\n", peak ? ", FILL held" : "", all, cut);
}

// PRINT of one lane that a World plays, pressed as a step begins: that step's hit is still to come, so it is kept from the time round before.
void testOneLane() {
    int lanes = 0, on = 0;
    for (int s = 0; s < kStarterCount; ++s) for (int l = 0; l < cap::kLanes; ++l) {
        Rig r;
        starter(r, s);
        const Ground& g = r.pj->grounds[r.tp.pat];
        if (heardFrom(g.lanes[l]) != SRC_WORLD) continue;
        const int bars = g.bars;
        r.home();
        r.ui->keyDown(Key::Shift); r.tap(l); r.ui->keyUp(Key::Shift);
        r.key(Key::Play);
        r.to(2 * bars * cap::kStepsPerBar + 1);
        const int last = r.ring.lastStep() - 1;
        std::vector<Heard::Hit> heard, kept;
        for (const Heard::Hit& h : pass(r, last, bars)) if (h.lane == l) heard.push_back(h);
        r.key(Key::Add);
        if (heard.empty()) continue;
        ++lanes;
        const std::string in = "Starter " + std::to_string(s + 1) + " lane " + std::to_string(l + 1) + ": ";
        ok(has(r.toast(), "PRINTED") && heardFrom(g.lanes[l]) == SRC_STEPS, in + r.toast());
        for (int j = 0; j < bars * cap::kStepsPerBar; ++j) {
            int n = 0;
            for (const Heard::Hit& h : heard) n += h.tick / cap::kTicksPerStep == j;
            if (n && j && stepOn(stepAt(g, l, j - 1)) && ratchet(stepAt(g, l, j - 1)) > 1) continue;   // (the end of a roll)
            if (stepOn(stepAt(g, l, j)) != (n != 0)) ok(false, in + "step " + std::to_string(j + 1) + (n ? " was heard and is not there" : " is there and was not heard"));
        }
        for (const Heard::Hit& h : heard) on += h.tick / cap::kTicksPerStep == 0;
        ok(g.lanes[l].combine == COMB_WORLD, in + "given back to its World, the lane rests the steps that hold what the World played");
        r.stop();
    }
    ok(lanes >= 10 && on, std::to_string(lanes) + " lanes that a World plays, " + std::to_string(on) + " hits on the step it was pressed on");
}

// SLIDE: a line that glides from note to note glides at the same notes in the Ground that was kept, a step's own SLIDE too
void testSlides() {
    Rig r;
    starter(r, 0);
    Ground& g = r.pj->grounds[r.tp.pat];
    constexpr int kLane = 0, kLen = cap::kStepsPerBar;
    makeSound(r.pj->sounds[kLane], core::unit::Prism, engines::paramsOf);
    r.pj->sounds[kLane].colour[engines::colour::SLIDE] = 60;
    LaneHead& h = g.lanes[kLane];
    setSource(h, SRC_STEPS);
    h.len = kLen;
    for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, kLane, i) = StepCore(), setStepOn(stepAt(g, kLane, i), false);
    const struct { int at, note; float gate; } line[] = {{0, 0, 1}, {1, 7, 1}, {2, 3, 0.5f}, {4, 5, 3}, {6, 2, 2}, {8, 2, 2}, {10, 9, 4}, {14, 4, 1}};
    for (const auto& n : line) { StepCore& s = stepAt(g, kLane, n.at); s = playedStep(RingHit{0, (int8_t)n.note, 100, gateOf((int)(n.gate * kGatePerStep)), kNoStep}); }
    setLock(g, stepPos(kLane, 14), (uint8_t)(kLockColour + engines::colour::SLIDE), 0);
    r.home();
    r.key(Key::Play);
    const std::unique_ptr<Project> was(new Project(*r.pj));
    const Kept k = keep(r, *was);
    ok(k.to >= 0, "a sliding line is kept: " + k.said);
    if (k.to < 0) return;
    NoteSlide had[kLen][kMaxChordNotes], has_[kLen][kMaxChordNotes];
    slidesOf(*was, was->grounds[r.tp.pat], *r.lib, kLane, ChordPlace(), false, EN_GROUND, 0, kLen, had);
    slidesOf(*r.pj, r.pj->grounds[k.to], *r.lib, kLane, ChordPlace(), false, EN_GROUND, 0, kLen, has_);
    std::string a, b;
    for (int i = 0; i < kLen; ++i) { a += had[i][0].on ? 'g' : '.'; b += has_[i][0].on ? 'g' : '.'; }
    ok(a == b && std::count(a.begin(), a.end(), 'g') >= 3, "it glides where it did: " + a + " and " + b);
    r.stop();
}

void testLimits() {
    Rig r;
    starter(r, 0);
    r.home();
    const std::unique_ptr<Project> was(new Project(*r.pj));
    const auto same = [&] { return !memcmp(was->grounds, r.pj->grounds, sizeof was->grounds) && slots(*r.pj) == slots(*was); };
    r.songPage();
    r.key(Key::Add);
    ok(has(r.toast(), "PLAY GROUND 1 ONCE") && same(), "nothing has played: " + r.toast());
    r.home();
    r.key(Key::Play);
    r.to(r.pj->grounds[0].bars * cap::kStepsPerBar - 2);
    r.songPage();
    r.key(Key::Add);
    ok(has(r.toast(), "PLAY GROUND 1 ONCE") && same(), "not a whole pass yet: " + r.toast());

    r.with(Key::Mute, 1, true);   // lane 2 muted: it was not heard, and stays as it is
    r.to(3 * r.pj->grounds[0].bars * cap::kStepsPerBar + 1);
    r.key(Key::Add);
    ok(has(r.toast(), "KEPT"), r.toast());
    const int to = r.pj->row[r.ui->rowCursor()].ground;
    const Ground &a = r.pj->grounds[0], &b = r.pj->grounds[to];
    ok(to != 0 && !memcmp(&a.lanes[1], &b.lanes[1], sizeof a.lanes[1]), "a muted lane keeps its own steps");
    ok(b.bars == a.bars && heardFrom(b.lanes[0]) == SRC_STEPS && b.lanes[0].len == a.bars * cap::kStepsPerBar, "the others are steps, as long as the Ground");
    r.key(Key::SongK);

    for (const uint8_t rate : {(uint8_t)PR_HALF, (uint8_t)PR_DOUBLE}) {   // rolls on a lane at another SPEED: every hit of them on its tick
        Rig l;
        starter(l, 4);
        Ground& g = l.pj->grounds[0];
        setStepRate(g.lanes[0], rate);
        for (int j = 0; j < g.lanes[0].len; j += 4) {
            StepCore& s = stepAt(g, 0, j);
            s = playedStep(RingHit{0, 0, 100, 16, kNoStep});
            s.energy = packEnergy(0, cap::kRanks - 1, 2);
        }
        l.home();
        l.key(Key::Play);
        const std::unique_ptr<Project> before(new Project(*l.pj));
        const Kept k = keep(l, *before);
        const std::string in = rate == PR_HALF ? "HALF: " : "DOUBLE: ";
        int kicks = 0, there = 0;
        for (const Heard::Hit& h : k.heard) if (!h.lane) { ++kicks; there += isIn(k.kept, h); }
        ok(kicks >= 8 && (rate == PR_HALF ? there == kicks : 2 * there >= kicks), in + std::to_string(there) + " of " + std::to_string(kicks) + " hits of its rolls");   // (DOUBLE: two hits a step, and it says so)
        ok(rate == PR_HALF ? !has(k.said, "MERGED") : has(k.said, "MERGED"), in + k.said);
        l.stop();
    }
    {   // longer than a lane's steps: the first four bars, and it says that the rest is cut
        Rig l;
        starter(l, 0);
        l.pj->grounds[0].bars = cap::kGroundBars;
        l.home();
        l.key(Key::Play);
        l.to(cap::kGroundBars * cap::kStepsPerBar + 2);
        l.songPage();
        l.key(Key::Add);
        const Ground& long_ = l.pj->grounds[l.pj->row[l.ui->rowCursor()].ground];
        ok(has(l.toast(), "HITS CUT") && long_.bars == cap::kGroundBars && long_.lanes[0].len == cap::kMaxSteps, "a Ground longer than a lane: " + l.toast());
        l.stop();
    }

    for (int g = 0; g < cap::kGrounds; ++g) if (groundEmpty(*r.pj, r.pj->grounds[g])) r.pj->grounds[g] = r.pj->grounds[0];
    *was = *r.pj;
    r.to(5 * r.pj->grounds[0].bars * cap::kStepsPerBar + 1);
    r.key(Key::Add);
    ok(has(r.toast(), "GROUND") && !has(r.toast(), "KEPT") && same(), "no empty Ground: it says so and changes nothing: " + r.toast());
    r.stop();
}

}  // namespace

void takerig::testKeep() {
    testStarters(false);
    testStarters(true);
    testOneLane();
    testSlides();
    testLimits();
}
