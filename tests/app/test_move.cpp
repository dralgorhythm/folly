// MOVE (RowSlot::move): a song's part some scale steps up or down. What sounds moves, what is written does not.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
#include "app/Model.h"
#include "app/ProjectFile.h"
#include "app/Row.h"
#include "app/Sequencer.h"
#include "worlds/Registry.h"

using namespace app;
using namespace laneed;

namespace {
int checks = 0, fails = 0;
void ok(bool c, const std::string& m) {
    ++checks;
    if (c) return;
    ++fails;
    printf("FAIL %s\n", m.c_str());
}

struct Heard {
    int lane, pitch, toRoot;
    core::Tick tick;
};
struct Ear : NoteSink {
    std::vector<Heard> all;
    int32_t noteOn(const NoteStart& n, int) override {
        all.push_back({n.lane, n.pitch, n.toRoot, (core::Tick)n.tick});
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

enum { Kick, Key, Chords, InKey, ToChord, Own, Echo, Arped, Shaken, kUsed };
const char* const kNames[] = {"KICK", "KEY", "CHORD", "IN KEY", "TO CHORD", "OWN NOTES", "ECHO", "ARP", "WORLD"};

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    Ear ear;
    std::unique_ptr<Sequencer> seq;
    Rig() {
        makeNewProject(*pj);
        pj->scale = kScaleMajor;
        pj->bpm = 240;
        Ground& g = pj->grounds[0];
        g.bars = 1;
        g.prog.length = 1;
        const Follow lens[] = {Follow::Auto, Follow::Key,   Follow::Chord, Follow::InKey, Follow::ToChord,
                               Follow::Free, Follow::InKey, Follow::Chord, Follow::Key};
        const Role role[] = {Role::Kick, Role::Lead, Role::Chord, Role::Lead, Role::Lead,
                             Role::Lead, Role::Lead, Role::Chord, Role::Lead};
        for (int l = 0; l < kUsed; ++l) {
            pj->sounds[l].engine = core::unit::Fm;
            pj->sounds[l].role = (uint8_t)role[l];
            LaneHead& h = g.lanes[l];
            h.pitch = (uint8_t)lens[l];
            h.root = 60;
            h.home = lens::homeOf(60, pj->key, pj->scale, false);
        }
        auto on = [&](int lane, int step, int note) {
            auto a = laneEd(*pj, 0, lane);
            a.st[step].ov = 1;
            a.st[step].note = note;
        };
        on(Kick, 0, 0);
        on(Key, 0, 0), on(Key, 4, 2), on(Key, 8, 6);
        on(Chords, 0, 0);
        laneEd(*pj, 0, Chords).st[0].chord = 1;
        on(InKey, 0, 0), on(InKey, 4, 4);
        on(ToChord, 0, 0), on(ToChord, 4, 7);
        on(Own, 0, 0), on(Own, 4, 3);
        on(Arped, 0, 0);
        g.lanes[Arped].arp.mode = 1;
        g.lanes[Echo].under = SRC_FOLLOW;
        g.lanes[Echo].follow = Key;
        g.lanes[Echo].root = 64;
        g.worlds[0].type = core::unit::Loom;
        const uint8_t knobs[] = {56, 24, 35, 64};
        memcpy(g.worlds[0].knobs, knobs, sizeof knobs);
        intoWorld(g.lanes[Shaken], 0, 0);
        g.lanes[Shaken].range = 7;
    }
    void slots(std::vector<int> moves) {
        for (size_t s = 0; s < moves.size(); ++s) {
            rowSlotInsert(*pj, (int)s, 0);
            pj->row[s].move = (int8_t)moves[s];
        }
        sanitizeRow(*pj);
    }
    void play(int bars, bool song = true) {
        seq.reset(new Sequencer(*pj, *tp, ear));
        tp->gstep = -1;
        tp->songPlaying = song;
        tp->playGen = tp->playGen + 1;
        tp->playing = 1;
        to(bars * cap::kStepsPerBar);
    }
    void to(int step) {
        for (int b = 0; b < 200000 && tp->playing && tp->gstep < step; ++b) seq->process(32, 0);
    }
    std::vector<int> bar(int lane, int n) const {
        std::vector<int> v;
        for (const Heard& h : ear.all)
            if (h.lane == lane && (int)(h.tick / core::kTicksPerBar) == n) v.push_back(h.pitch);
        return v;
    }
};
std::string text(const std::vector<int>& v) {
    std::string s;
    for (int p : v) s += std::to_string(p) + " ";
    return s;
}
std::vector<int> up(std::vector<int> v, const Project& pj, int steps) {
    for (int& p : v) p = pj.key + lens::inKey(p - pj.key, pj.scale, pj.scale, steps);
    return v;
}

void everyLens() {
    for (const int n : {3, -2, 7}) {
        Rig r;
        r.slots({0, n, 0});
        r.play(3);
        for (int l = 0; l < kUsed; ++l) {
            const auto home = r.bar(l, 0), moved = r.bar(l, 1), back = r.bar(l, 2);
            const std::string name = std::string(kNames[l]) + " " + std::to_string(n) + ": ";
            ok(!home.empty(), name + "it plays");
            if (l != Shaken) ok(back == home, name + "the next part is at home: " + text(back) + "for " + text(home));
            if (l == Kick || l == Own) ok(moved == home, name + "stays: " + text(moved) + "for " + text(home));
            else if (l != Shaken)
                ok(moved == up(home, *r.pj, n), name + "moves: " + text(moved) + "from " + text(home));
        }
        if (n == 3) {
            ok(r.bar(Chords, 0) == std::vector<int>({60, 64, 67}) && r.bar(Chords, 1) == std::vector<int>({65, 69, 72}),
               "C E G is F A C three steps up: " + text(r.bar(Chords, 1)));
            ok(r.bar(Key, 1) == std::vector<int>({65, 69, 76}), "a tune keeps to the scale: " + text(r.bar(Key, 1)));
        }
    }
}
// A World deals the same hits; only their notes move
void world() {
    Rig a, b;
    a.slots({0, 0});
    b.slots({0, 3});
    a.play(2);
    b.play(2);
    ok(a.bar(Shaken, 0) == b.bar(Shaken, 0), "WORLD: the part before is as it was");
    ok(!a.bar(Shaken, 1).empty() && b.bar(Shaken, 1) == up(a.bar(Shaken, 1), *a.pj, 3),
       "WORLD: " + text(b.bar(Shaken, 1)) + "from " + text(a.bar(Shaken, 1)));
}
// A step that starts before its line belongs to the part it is written in, on both sides
void earlyStep() {
    Rig r;
    laneEd(*r.pj, 0, Key).st[0].c.micro = -10;
    r.slots({0, 3, 0});
    r.play(4);
    std::vector<int> firsts;
    core::Tick last = ~(core::Tick)0;
    for (const Heard& h : r.ear.all)
        if (h.lane == Key && (h.pitch == 60 || h.pitch == 65) && h.tick != last)
            firsts.push_back(h.pitch), last = h.tick;
    ok(firsts.size() >= 3 && firsts[0] == 60 && firsts[1] == 65 && firsts[2] == 60, "early: " + text(firsts));
}
void outOfASong() {
    Rig r;
    r.slots({3, 3});
    r.play(1, false);
    ok(r.bar(Key, 0) == std::vector<int>({60, 64, 71}), "a Ground on its own is at home: " + text(r.bar(Key, 0)));
    Rig five;
    five.pj->scale = 0;
    five.slots({0, 3});
    five.play(2);
    ok(five.bar(Key, 1) == five.bar(Key, 0), "SCALE OFF has no seven steps: nothing moves");
}
// A Ground queued by hand is not the song's part
void aside() {
    Rig r;
    r.pj->grounds[1] = r.pj->grounds[0];
    r.slots({3, 3, 3});
    r.play(0);
    r.to(4);
    r.tp->nextPat = 1;
    r.to(3 * cap::kStepsPerBar);
    ok(r.bar(Key, 0) == std::vector<int>({65, 69, 76}), "(moved) " + text(r.bar(Key, 0)));
    ok(r.bar(Key, 1) == std::vector<int>({60, 64, 71}),
       "a Ground the hand asked for is at home: " + text(r.bar(Key, 1)));
    ok(r.bar(Key, 2) == std::vector<int>({65, 69, 76}), "and the song goes on moved: " + text(r.bar(Key, 2)));
}
// A key plays along with the moved part; REC keeps it as written, so it sounds the same next time round
void hand() {
    Rig r;
    r.slots({3, 3});
    r.play(0);
    r.to(6);
    r.ear.all.clear();
    LiveHit h{};
    h.lane = Key;
    h.vel = 100;
    h.notch = 1;
    h.key = LiveHit::kNoKey;
    h.rec = true;
    r.tp->live.push(h);
    r.to(7);
    ok(r.bar(Key, 0) == std::vector<int>({67}), "D of the scale sounds G: " + text(r.bar(Key, 0)));
    RecHit rec;
    ok(r.tp->recorded.pop(rec) &&
           lens::pitchOf({rec.note, rec.marks}, laneLens(*r.pj, r.pj->grounds[0].lanes[Key], Key), 60, r.pj->key,
                         nullptr) == 62,
       "REC keeps D");
}
// The chord a hand names is the one that sounds, moved part or not; what REC writes sounds so again
void chordByHand() {
    for (const bool rec : {false, true}) {
        Rig r;
        r.slots({0, 3, 3});
        r.play(0);
        r.to(cap::kStepsPerBar + 4);
        ok(r.tp->chordDegree == 3, "the panel says IV in a part on IV: " + std::to_string(r.tp->chordDegree));
        core::Landing l{core::LandKind::Chord, core::LandGrid::Bar, 4, 0, (uint16_t)(rec ? core::kChordWrite : 0)};
        r.tp->landings.push(l);
        r.to(3 * cap::kStepsPerBar);
        ok(r.bar(Chords, 1) == std::vector<int>({65, 69, 72}), "(F A C) " + text(r.bar(Chords, 1)));
        const auto now = r.bar(Chords, 2);
        bool g = !now.empty();
        for (int p : now) g = g && (p % 12 == 7 || p % 12 == 11 || p % 12 == 2);
        ok(g, "V by hand is G B D: " + text(now));
        ok(r.tp->chordDegree == 4, "and the panel says V");
        ok(r.pj->grounds[0].prog.slots[0].degree == (rec ? 1 : 0), "what REC wrote is II, which sounds as V here");
    }
}
void file() {
    Rig r;
    r.slots({0, 3, -7});
    std::vector<uint8_t> bytes(1 << 20);
    bytes.resize(encodeProject(*r.pj, bytes.data(), (uint32_t)bytes.size()));
    const std::unique_ptr<Project> scratch(new Project), back(new Project);
    MemSource in(bytes);
    ok(!bytes.empty() && readProject(in, *scratch, *back), "a song with moved parts opens");
    ok(back->rowLen == 3 && !back->row[0].move && back->row[1].move == 3 && back->row[2].move == -7,
       "and they are moved as they were");
}
}   // namespace

int main() {
    file();
    chordByHand();
    everyLens();
    world();
    earlyStep();
    outOfASong();
    aside();
    hand();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
