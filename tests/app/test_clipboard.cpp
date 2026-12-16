// Clipboard on the host: empty at the start, one slot each for lane / pattern / song that do not touch each other, a copy being a copy
// (changing the source afterwards leaves the held one alone, and the other way round), a later copy replacing the earlier one.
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
    ok(!c->hasSong(), "nothing copied: no song");
}

static void laneTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Lane& src = pj->patterns[0].lanes[2];
    src.root = 40; src.n = 11; src.k = 5; src.r = 3; src.level = 99; src.st[4].ov = 1;
    c->putLane(src);
    ok(c->hasLane(), "a lane is held after the copy");
    ok(!c->hasPattern() && !c->hasSong(), "copying a lane leaves the pattern and the song empty");
    ok(memcmp(&c->lane(), &src, sizeof(Lane)) == 0, "the held lane is the one copied, byte for byte");

    src.root = 50; src.st[4].ov = 0;
    ok(c->lane().root == 40 && c->lane().st[4].ov == 1, "changing the source afterwards leaves the held lane alone");

    // pasting: the copy goes over another lane, which can keep its part (Ui's job, here only that the copy can be read out whole)
    Lane& dst = pj->patterns[1].lanes[0];
    const uint8_t keep = dst.part;
    dst = c->lane();
    dst.part = keep;
    ok(dst.root == 40 && dst.n == 11 && dst.k == 5 && dst.r == 3 && dst.level == 99 && dst.st[4].ov == 1, "pasted lane carries what was copied");
    dst.level = 1;
    ok(c->lane().level == 99, "changing the pasted lane leaves the held one alone: it pastes again");

    // a second copy replaces the first
    c->putLane(pj->patterns[0].lanes[0]);
    ok(memcmp(&c->lane(), &pj->patterns[0].lanes[0], sizeof(Lane)) == 0, "a later copy replaces the earlier one");
}

static void patternTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Pattern& src = pj->patterns[0];
    src.lanes[0].level = 77;
    src.lanes[kLanes - 1].root = 33;
    c->putPattern(src);
    ok(c->hasPattern(), "a pattern is held after the copy");
    ok(!c->hasLane() && !c->hasSong(), "copying a pattern leaves the lane and the song empty");
    ok(memcmp(&c->pattern(), &src, sizeof(Pattern)) == 0, "the held pattern is the one copied, byte for byte");

    src.lanes[0].level = 5;
    ok(c->pattern().lanes[0].level == 77, "changing the source afterwards leaves the held pattern alone");

    pj->patterns[3] = c->pattern();
    ok(pj->patterns[3].lanes[0].level == 77 && pj->patterns[3].lanes[kLanes - 1].root == 33, "pasted pattern carries what was copied");

    c->putPattern(pj->patterns[5]);
    ok(memcmp(&c->pattern(), &pj->patterns[5], sizeof(Pattern)) == 0, "a later copy replaces the earlier one");
}

static void songTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Song& src = pj->songs[0];
    src.nRows = 3; src.loop = 0;
    c->putSong(src);
    ok(c->hasSong(), "a song is held after the copy");
    ok(!c->hasLane() && !c->hasPattern(), "copying a song leaves the lane and the pattern empty");
    ok(memcmp(&c->song(), &src, sizeof(Song)) == 0, "the held song is the one copied, byte for byte");

    src.nRows = 9; src.loop = 1;
    ok(c->song().nRows == 3 && c->song().loop == 0, "changing the source afterwards leaves the held song alone");

    pj->songs[2] = c->song();
    ok(pj->songs[2].nRows == 3 && pj->songs[2].loop == 0, "pasted song carries what was copied");

    c->putSong(pj->songs[1]);
    ok(memcmp(&c->song(), &pj->songs[1], sizeof(Song)) == 0, "a later copy replaces the earlier one");
}

static void independenceTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);
    pj->patterns[0].lanes[0].level = 11;
    c->putLane(pj->patterns[0].lanes[0]);
    c->putPattern(pj->patterns[1]);
    c->putSong(pj->songs[0]);
    ok(c->hasLane() && c->hasPattern() && c->hasSong(), "all three can be held at once");
    ok(c->lane().level == 11, "putting a pattern and a song leaves the lane held");
}

int main() {
    emptyTests();
    laneTests();
    patternTests();
    songTests();
    independenceTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
