// A lane and a Ground have a slot each, a copy stays when its source changes, and a paste brings its locks: an engine
// lock only onto the engine it was copied from.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "app/Clipboard.h"
#include "app/KitSwap.h"
#include "app/Model.h"

using namespace app;

static int checks = 0, fails = 0;
static Sound as(core::UnitId engine) {
    Sound s = {};
    s.engine = engine;
    return s;
}

static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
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
    src.root = 40;
    src.len = 11;
    src.euK = 5;
    src.euR = 3;
    setSource(src, SRC_EUCLID);
    setStepOn(stepAt(g, 2, 4), true);
    clearLaneLocks(g, 2);
    ok(setLock(g, stepPos(2, 4), 9, 77), "an engine lock on lane 3 step 5");
    ok(setLock(g, stepPos(2, 4), (uint8_t)(kLockColour + 4), -30), "a COLOUR lock on the same step");
    pj->sounds[2].engine = core::unit::Cathode;
    c->putLane(*pj, 0, 2);
    ok(c->hasLane(), "a lane is held after the copy");
    ok(!c->hasPattern(), "copying a lane leaves the pattern empty");
    ok(memcmp(&c->lane().head, &src, sizeof(LaneHead)) == 0, "the held head is the one copied, byte for byte");
    ok(memcmp(c->lane().steps, &g.steps[stepPos(2, 0)], sizeof(c->lane().steps)) == 0, "the held steps are the lane's");
    ok(c->lane().nLocks == 2 && c->lane().locks[0].pos == 4, "the lane's locks are held, by step");

    src.root = 50;
    setStepOn(stepAt(g, 2, 4), false);
    ok(c->lane().head.root == 40 && stepOn(c->lane().steps[4]),
       "changing the source afterwards leaves the held lane alone");

    // over a lane of another Ground
    Ground& g2 = pj->grounds[1];
    clearLaneLocks(g2, 0);
    setLock(g2, stepPos(0, 7), 3, 11);
    ok(pasteLane(g2, 0, c->lane(), as(core::unit::Cathode)), "the paste fits");
    const LaneHead& dst = g2.lanes[0];
    ok(dst.root == 40 && dst.len == 11 && dst.euK == 5 && dst.euR == 3 && stepOn(stepAt(g2, 0, 4)),
       "pasted lane carries what was copied");
    ok(lockValue(g2, stepPos(0, 7), 3, -1) == -1, "the lane's old lock is gone");
    ok(lockValue(g2, stepPos(0, 4), 9, -1) == 77 && lockValue(g2, stepPos(0, 4), (uint8_t)(kLockColour + 4), 0) == -30,
       "the clip's locks land on lane 1");

    clearLaneLocks(g2, 1);
    pasteLane(g2, 1, c->lane(), as(core::unit::Sampler));
    ok(lockValue(g2, stepPos(1, 4), 9, -1) == -1, "an engine lock does not cross to another engine");
    ok(lockValue(g2, stepPos(1, 4), (uint8_t)(kLockColour + 4), 0) == -30, "a COLOUR lock does");

    pj->sounds[0].engine = core::unit::Sampler;
    c->putLane(*pj, 0, 0);
    ok(memcmp(&c->lane().head, &g.lanes[0], sizeof(LaneHead)) == 0 && c->lane().engine == core::unit::Sampler,
       "a later copy replaces the earlier one");
}

static void patternTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);

    Ground& src = pj->grounds[0];
    src.lanes[0].gate = 77;
    src.lanes[kLanes - 1].root = 33;
    c->putPattern(*pj, 0);
    ok(c->hasPattern(), "a pattern is held after the copy");
    ok(!c->hasLane(), "copying a pattern leaves the lane empty");
    ok(memcmp(&c->pattern().ground, &src, sizeof(Ground)) == 0, "the held pattern is the one copied, byte for byte");

    src.lanes[0].gate = 5;
    ok(c->pattern().ground.lanes[0].gate == 77, "changing the source afterwards leaves the held pattern alone");

    pj->grounds[3] = c->pattern().ground;
    ok(pj->grounds[3].lanes[0].gate == 77 && pj->grounds[3].lanes[kLanes - 1].root == 33,
       "pasted pattern carries what was copied");

    c->putPattern(*pj, 5);
    ok(memcmp(&c->pattern().ground, &pj->grounds[5], sizeof(Ground)) == 0, "a later copy replaces the earlier one");
}

static void independenceTests() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);
    c->putLane(*pj, 0, 1);
    c->putPattern(*pj, 2);
    ok(c->hasLane() && c->hasPattern(), "a lane and a pattern can be held at once");
    ok(memcmp(&c->lane().head, &pj->grounds[0].lanes[1], sizeof(LaneHead)) == 0,
       "copying a pattern leaves the held lane as it was");
}

static Phrase phrase(uint16_t id, const char* name, int hit) {
    Phrase ph{};
    ph.id = id;
    ph.kind = (uint8_t)Role::Kick;
    ph.len = 16;
    strcpy(ph.name, name);
    for (StepCore& s : ph.steps) freshStep(s, 20);
    setStepOn(ph.steps[hit], true);
    return ph;
}
static void plays(Project& pj, int ground, int lane, const Phrase& ph) {
    ok(keepPhrase(pj, ph) >= 0, "room for the phrase");
    LaneHead& h = pj.grounds[ground].lanes[lane];
    setSource(h, SRC_PHRASE);
    h.phrase = ph.id;
    h.len = 16;
}

// Its phrases come too, its sounds only where the song has none.
static void anotherSong() {
    std::unique_ptr<Project> from(new Project), to(new Project);
    makeDefaultProject(*from);
    makeDefaultProject(*to);
    memset(from->phrases, 0, sizeof(from->phrases));
    memset(to->phrases, 0, sizeof(to->phrases));
    for (int l = 0; l < kLanes; ++l) {
        for (Project* p : {from.get(), to.get()}) {
            p->sounds[l].engine = core::unit::Prism;
            p->sounds[l].preset = 5;
            p->sounds[l].mute = 0;
        }
    }
    plays(*from, 0, 0, phrase(7, "FACTORY", 3));
    plays(*from, 0, 1, phrase(kOwnPhraseId0, "MINE 1", 5));
    plays(*from, 0, 2, phrase(kOwnPhraseId0, "MINE 1", 5));
    plays(*to, 3, 0, phrase(kOwnPhraseId0, "MINE 1", 9));   // another of that name
    from->sounds[4].engine = core::unit::Modal;
    from->sounds[4].preset = 70;
    from->sounds[5].engine = core::unit::Modal;
    to->sounds[4].engine = core::kNoUnit;
    to->sounds[4].mute = 1;
    setLock(from->grounds[0], stepPos(4, 2), 3, 11);
    setLock(from->grounds[0], stepPos(5, 2), 3, 11);
    setLock(from->grounds[0], stepPos(6, 2), 3, 11);
    from->sounds[6].slots.rec[0].effect = from->sounds[6].slots.rec[1].effect = to->sounds[6].slots.rec[0].effect =
        core::unit::LaneRoom;
    to->sounds[6].slots.rec[1].effect = core::unit::LaneChorus;
    from->grounds[0].laneFxOff = laneFxBit(6, 0) | laneFxBit(6, 1);
    std::unique_ptr<Clipboard> c(new Clipboard);
    c->putPattern(*from, 0);
    Pasted r = pasteGround(*to, 1, c->pattern());
    const Ground& g = to->grounds[1];
    ok(r.phrases, "the phrases fit");
    const Phrase *a = phraseAt(*to, g.lanes[0].phrase), *b = phraseAt(*to, g.lanes[1].phrase);
    ok(a && a->id == 7 && stepOn(a->steps[3]), "a factory phrase comes along by its id");
    ok(b && b->id != kOwnPhraseId0 && stepOn(b->steps[5]) && !strcmp(b->name, "MINE 2"),
       "one of the player's own takes a free number beside this song's");
    ok(g.lanes[2].phrase == g.lanes[1].phrase, "two lanes on one phrase stay on one");
    ok(stepOn(phraseAt(*to, to->grounds[3].lanes[0].phrase)->steps[9]), "this song's own is as it was");
    ok(r.took == 1u << 4 && to->sounds[4].preset == 70 && to->sounds[4].mute,
       "a lane with no sound here takes its own along, and keeps this song's mute");
    ok(to->sounds[5].engine == core::unit::Prism && r.other == lanePlaysOn(*to, g, 5), "a lane with a sound keeps it");
    ok(lockValue(g, stepPos(4, 2), 3, -1) == 11 && lockValue(g, stepPos(6, 2), 3, -1) == 11,
       "locks land where the engine is the one they were made on");
    ok(lockValue(g, stepPos(5, 2), 3, -1) == -1, "and nowhere else");
    ok(g.laneFxOff == laneFxBit(6, 0), "nor does it switch off another effect than the one it was made on");

    int n = 0;
    for (const Phrase& ph : to->phrases) n += ph.id != 0;
    pasteGround(*to, 2, c->pattern());
    int again = 0;
    for (const Phrase& ph : to->phrases) again += ph.id != 0;
    ok(again == n, "a second paste finds the phrases the first one brought");
    r = pasteGround(*from, 6, c->pattern());
    ok(!r.other && !r.took && !memcmp(&from->grounds[6], &from->grounds[0], sizeof(Ground)),
       "in its own song a paste is the Ground, byte for byte");

    // a song that holds all the effects it may
    for (const int room : {0, 1}) {
        std::unique_ptr<Project> full(new Project(*to));
        for (Sound& s : full->sounds) s.slots = {};
        full->sounds[4].engine = core::kNoUnit;
        for (int i = 0, n = 0; n < cap::kLaneFxRunning - room; ++i)
            if (i % kLanes != 4) {
                full->sounds[i % kLanes].slots.rec[i / kLanes].effect = core::unit::LaneDelay;
                ++n;
            }
        const std::unique_ptr<Project> was(new Project(*full));
        GroundClip with = c->pattern();
        with.sounds[4].slots.rec[0].effect = core::unit::LaneRoom;
        with.sounds[4].slots.rec[2].effect = core::unit::LaneCrush;
        with.sounds[4].slots.order = 5;
        r = pasteGround(*full, 1, with);
        bool kept = true;
        for (int l = 0; l < kLanes; ++l)
            kept = kept && (l == 4 || !memcmp(&full->sounds[l], &was->sounds[l], sizeof(Sound)));
        const fx::lane::Record* rec = full->sounds[4].slots.rec;
        ok(r.took == 1u << 4 && !r.effects && kept && laneEffects(*full) == cap::kLaneFxRunning &&
               rec[0].effect == core::kNoUnit && rec[2].effect == (room ? core::unit::LaneCrush : core::kNoUnit),
           room ? "room for one effect: the first in its order comes along, and it is said"
                : "a full song: the sound comes without its effects, and it is said");
    }

    {   // a sound made ready before the song was full (app/KitSwap.h)
        std::unique_ptr<Project> full(new Project(*to));
        std::unique_ptr<Transport> tp(new Transport);
        std::unique_ptr<Kit> ready(new Kit);
        for (Sound& s : full->sounds) s.slots = {};
        kitOf(*full, "READY", *ready);
        ready->sounds[4].slots.rec[0].effect = core::unit::LaneAmp;
        for (int i = 0, n = 0; n < cap::kLaneFxRunning; ++i)
            if (i % kLanes != 4) {
                full->sounds[i % kLanes].slots.rec[i / kLanes].effect = core::unit::LaneDelay;
                ++n;
            }
        landKit(*full, *tp, *ready, 4);
        ok(laneEffects(*full) == cap::kLaneFxRunning && !full->sounds[4].slots.any(),
           "a sound that lands on the bar takes a full song no further");
    }

    for (int i = 0; i < cap::kProjectPhrases; ++i) to->phrases[i] = phrase((uint16_t)(100 + i), "FULL", 0);
    for (int i = 0; i < cap::kProjectPhrases; ++i) {
        LaneHead& h = to->grounds[4 + i / kLanes].lanes[i % kLanes];
        setSource(h, SRC_PHRASE);
        h.phrase = (uint16_t)(100 + i);
    }
    ok(!pasteGround(*to, 7, c->pattern()).phrases, "a full table is told");

    c->putLane(*from, 0, 0);
    ok(c->lane().phrase.id == 7, "a lane holds its phrase");
    c->putLane(*from, 0, 6);
    ok(!c->lane().phrase.id, "a lane on its steps holds none");
}

static void badGround() {
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    std::unique_ptr<Clipboard> c(new Clipboard);
    Ground& g = pj->grounds[0];
    for (int i = 0; i < 19; ++i) g.locks[i] = {};
    g.nLocks = 19;
    c->putStep(*pj, 0, 0, 0);
    ok(c->step().nLocks == kLocksPerStep, "a step with more locks than one can have is copied within its room");
}

int main() {
    anotherSong();
    emptyTests();
    laneTests();
    patternTests();
    independenceTests();
    badGround();
    printf("clipboard: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
