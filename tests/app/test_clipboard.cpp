// Clipboard on the host: empty at the start, one slot each for a lane and a Ground that do not touch each other, a copy being a copy
// (changing the source afterwards leaves the held one alone, and the other way round), a later copy replacing the earlier one, and a pasted
// lane bringing its locks (an engine lock only onto the engine it was copied from).
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "app/Clipboard.h"
#include "app/Model.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

static void emptyTests() {
    std::unique_ptr<Clipboard> c(new Clipboard);
    ok(!c->hasLane(), "nothing copied: no lane");
    ok(!c->hasPattern(), "nothing copied: no pattern");
}

static void laneTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Ground& g = pj->grounds[0];
    LaneHead& src = g.lanes[2];
    src.root = 40; src.len = 11; src.euK = 5; src.euR = 3; src.source = SRC_EUCLID;
    stepAt(g, 2, 4).flags = kStepOn;
    clearLaneLocks(g, 2);
    ok(setLock(g, stepPos(2, 4), 9, 77), "an engine lock on lane 3 step 5");
    ok(setLock(g, stepPos(2, 4), (uint8_t)(kLockColour + 4), -30), "a COLOUR lock on the same step");
    c->putLane(g, 2, core::unit::Cathode);
    ok(c->hasLane(), "a lane is held after the copy");
    ok(!c->hasPattern(), "copying a lane leaves the pattern empty");
    ok(memcmp(&c->lane().head, &src, sizeof(LaneHead)) == 0, "the held head is the one copied, byte for byte");
    ok(memcmp(c->lane().steps, &g.steps[stepPos(2, 0)], sizeof(c->lane().steps)) == 0, "the held steps are the lane's");
    ok(c->lane().nLocks == 2 && c->lane().locks[0].pos == 4, "the lane's locks are held, by step");

    src.root = 50; stepAt(g, 2, 4).flags = 0;
    ok(c->lane().head.root == 40 && stepOn(c->lane().steps[4]), "changing the source afterwards leaves the held lane alone");

    // pasting over a lane of another Ground: its old locks go, the clip's come in
    Ground& g2 = pj->grounds[1];
    clearLaneLocks(g2, 0);
    setLock(g2, stepPos(0, 7), 3, 11);
    ok(pasteLane(g2, 0, c->lane(), core::unit::Cathode), "the paste fits");
    const LaneHead& dst = g2.lanes[0];
    ok(dst.root == 40 && dst.len == 11 && dst.euK == 5 && dst.euR == 3 && stepOn(stepAt(g2, 0, 4)), "pasted lane carries what was copied");
    ok(lockValue(g2, stepPos(0, 7), 3, -1) == -1, "the lane's old lock is gone");
    ok(lockValue(g2, stepPos(0, 4), 9, -1) == 77 && lockValue(g2, stepPos(0, 4), (uint8_t)(kLockColour + 4), 0) == -30, "the clip's locks land on lane 1");

    // onto a lane whose sound plays another engine: the engine lock means nothing there, COLOUR's still does
    clearLaneLocks(g2, 1);
    pasteLane(g2, 1, c->lane(), core::unit::Sampler);
    ok(lockValue(g2, stepPos(1, 4), 9, -1) == -1, "an engine lock does not cross to another engine");
    ok(lockValue(g2, stepPos(1, 4), (uint8_t)(kLockColour + 4), 0) == -30, "a COLOUR lock does");

    // a second copy replaces the first
    c->putLane(g, 0, core::unit::Sampler);
    ok(memcmp(&c->lane().head, &g.lanes[0], sizeof(LaneHead)) == 0 && c->lane().engine == core::unit::Sampler, "a later copy replaces the earlier one");
}

static void patternTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Ground& src = pj->grounds[0];
    src.lanes[0].gate = 77;
    src.lanes[kLanes - 1].root = 33;
    c->putPattern(src);
    ok(c->hasPattern(), "a pattern is held after the copy");
    ok(!c->hasLane(), "copying a pattern leaves the lane empty");
    ok(memcmp(&c->pattern(), &src, sizeof(Ground)) == 0, "the held pattern is the one copied, byte for byte");

    src.lanes[0].gate = 5;
    ok(c->pattern().lanes[0].gate == 77, "changing the source afterwards leaves the held pattern alone");

    pj->grounds[3] = c->pattern();
    ok(pj->grounds[3].lanes[0].gate == 77 && pj->grounds[3].lanes[kLanes - 1].root == 33, "pasted pattern carries what was copied");

    c->putPattern(pj->grounds[5]);
    ok(memcmp(&c->pattern(), &pj->grounds[5], sizeof(Ground)) == 0, "a later copy replaces the earlier one");
}

static void independenceTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);
    c->putLane(pj->grounds[0], 1, core::unit::Cathode);
    c->putPattern(pj->grounds[2]);
    ok(c->hasLane() && c->hasPattern(), "a lane and a pattern can be held at once");
    ok(memcmp(&c->lane().head, &pj->grounds[0].lanes[1], sizeof(LaneHead)) == 0, "copying a pattern leaves the held lane as it was");
}

int main() {
    emptyTests();
    laneTests();
    patternTests();
    independenceTests();
    printf("clipboard: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
