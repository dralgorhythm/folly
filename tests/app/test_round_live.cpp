// A Round dealt while the music plays (RowMode::dealRound, Sequencer::rowTurns): it starts on the next bar line, nothing falls out of the beat
// round it, and UNDO goes back to what played.
#include <set>

#include "TakeRig.h"
#include "app/Performers.h"
#include "app/Round.h"
#include "app/Starters.h"

using namespace takerig;

namespace {

void deal(Rig& r, int number) {
    r.songPage();
    const int to = number - r.ui->rowRoundPick();
    r.ui->turn(7, to ? to : 1);
    if (!to) r.ui->turn(7, -1);   // (drawn, and three bars deals it)
    r.key(Key::Ok);
}
bool sameSong(const Project& a, const Project& b) { return rowMark(a) == rowMark(b); }
void fresh(Rig& r, int starter, bool song) {
    makeFactoryProject(starter ? kNewRow - kDemoRow + starter - 1 : 0, *r.pj);
    while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
    r.pj->grounds[0].bars = 4;
    if (song) for (int g = 0; g < 2; ++g) rowSlotInsert(*r.pj, g, g);
    r.ui->undoing().start();
    r.songPage();
}
// The hits from step `from` on, counted from it, up to `steps` steps.
std::string heard(const Rig& r, int from, int steps) {
    std::string v;
    for (const Heard::Hit& h : r.sink.hits) {
        const long t = h.tick - (long)from * cap::kTicksPerStep;
        if (t >= 0 && t < (long)steps * cap::kTicksPerStep) v += std::to_string(t) + "/" + std::to_string(h.lane) + "/" + std::to_string(h.pitch) + " ";
    }
    return v;
}

// ... without their pitches: a chord is voiced from the one before it, so the same line after other music may stand in another inversion.
std::string struck(const Rig& r, int from, int steps) {
    std::set<std::pair<long, int>> v;
    for (const Heard::Hit& h : r.sink.hits) {
        const long t = h.tick - (long)from * cap::kTicksPerStep;
        if (t >= 0 && t < (long)steps * cap::kTicksPerStep) v.insert({t, h.lane});
    }
    std::string s;
    for (const auto& h : v) s += std::to_string(h.first) + "/" + std::to_string(h.second) + " ";
    return s;
}

}  // namespace

void takerig::testRoundLive() {
    for (const bool song : {false, true}) {
        const std::string in = song ? "over a song: " : "over a Ground: ";
        Rig r, plain;
        for (Rig* x : {&r, &plain}) {
            fresh(*x, 1, song);
            if (!song) x->home();
            x->key(Key::Play);
            x->to(20);
        }
        const std::unique_ptr<Project> was(new Project(*r.pj));
        deal(r, 7);
        ok(!has(r.toast(), "ROUND 7") && r.tp.playing && !sameSong(*r.pj, *was), in + "it is dealt and the music plays on: " + r.toast());
        ok(r.ui->waiting().song && r.ui->waiting().round == 7 && r.ui->waiting().atBar(), in + "NEXT has ROUND 7, for the bar line");
        r.to(30);
        ok(r.tp.pat == 0 && (int)r.tp.songPlaying == song, in + "the old one until the bar line");
        r.to(32);
        ok(r.tp.playing && r.tp.songPlaying && r.tp.playRow == 0 && r.tp.pstep == 1 && r.tp.pat == r.pj->row[0].ground, in + "step 33 is the Round's first: slot " + std::to_string(r.tp.playRow) + " step " + std::to_string(r.tp.pstep));
        ok(!r.ui->waiting().song, in + "and NEXT is empty");
        plain.to(32);
        {   // the same Round from PLAY: what its first line plays
            Rig from;
            fresh(from, 1, song);
            deal(from, 7);
            from.key(Key::Play);
            for (const auto& [x, end] : {std::pair<Rig*, int>{&r, 33}, {&from, 2}}) x->to(end);   // (the whole step: a lane that leans late sounds after its line)
            ok(struck(r, 32, 1) == struck(from, 0, 1) && !struck(from, 0, 1).empty(), in + "its first line is the one PLAY starts with: " + struck(r, 32, 1) + "for " + struck(from, 0, 1));
        }
        if (!song) ok(heard(r, 0, 31) == heard(plain, 0, 31) && !heard(r, 0, 31).empty(), in + "until then not a note is another");
        const int first = r.pj->row[0].times * r.pj->grounds[r.pj->row[0].ground].bars * cap::kStepsPerBar;
        r.to(32 + first);
        ok(r.tp.playRow == 1, in + "and its second slot follows");
        // UNDO, in the middle of a bar
        r.to(32 + first + 5);
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: ROUND 7") && r.tp.playing && sameSong(*r.pj, *was), in + "UNDO brings the old song back and the music plays on: " + r.toast());
        r.to(32 + first + 15);
        ok(r.tp.playing, in + "still");
        r.to(32 + first + 16);
        ok(r.tp.playing && (int)r.tp.songPlaying == song && r.tp.pat == 0 && r.tp.pstep == 1, in + "from the bar line what played before plays again: Ground " + std::to_string(r.tp.pat + 1) + " step " + std::to_string(r.tp.pstep));
        const int back = 32 + first + 16;
        r.to(back + 40);
        for (int l = 0; l < kLanes; ++l) ok(!laneMuted(*r.pj, r.tp, l), in + "no mute of the Round's stays: lane " + std::to_string(l + 1));
        for (int s = 0; s < kTableSlots; ++s) ok(!r.tp.cards.idAt((CardSlot)s), in + "and no card of its");
        plain.to(41);
        ok(!memcmp((const void*)r.pj.get(), (const void*)was.get(), sizeof(Project)), in + "the project is as it was");
        // REDO, then UNDO before its line
        r.shiftKey(Key::SongK);
        ok(has(r.toast(), "REDONE: ROUND 7") && !sameSong(*r.pj, *was), in + "REDO: " + r.toast());
        r.key(Key::SongK);
        r.to(back + 60);
        ok(r.tp.playing && (int)r.tp.songPlaying == song && sameSong(*r.pj, *was), in + "UNDO before the line: what played goes on");
        r.shiftKey(Key::SongK);
        r.to(back + 64);
        ok(r.tp.songPlaying && r.tp.playRow == 0 && r.tp.pstep == 1, in + "REDO again starts it on the bar");
        // one Round after another, and two UNDOs
        const std::unique_ptr<Project> seven(new Project(*r.pj));
        deal(r, 8);
        r.to(back + 80);
        ok(r.ui->rowRound() == 8 && r.tp.pstep == 1, in + "Round 8 over Round 7");
        r.key(Key::SongK);
        r.to(back + 96);
        ok(sameSong(*r.pj, *seven) && r.tp.songPlaying && r.tp.pstep == 1, in + "UNDO: Round 7 again");
        r.key(Key::SongK);
        ok(sameSong(*r.pj, *was), in + "a Round brought back by REDO is as young as the REDO: no question");
        r.to(back + 112);
        ok(sameSong(*r.pj, *was) && r.tp.playing && (int)r.tp.songPlaying == song && r.tp.pat == 0, in + "and once more: what played before both");
        r.stop();
        ok(!memcmp((const void*)r.pj.get(), (const void*)was.get(), sizeof(Project)), in + "STOP leaves the project as it was");
    }
    {   // dealt stopped into a project without a song, played, and undone while it plays: its Ground plays on
        Rig r;
        fresh(r, 1, false);
        deal(r, 5);
        r.key(Key::Play);
        r.to(20);
        const int g = r.tp.pat;
        r.key(Key::SongK);
        r.to(100);
        ok(!r.pj->rowLen && r.tp.playing && !r.tp.songPlaying && r.tp.pat == g, "a Round dealt stopped, undone while it plays: the music does not stop");
    }
    {   // over a Ground that loops, a Round that opens on another one: undone, the Ground that looped is back, not the Round's
        Rig r;
        fresh(r, 1, false);
        for (int g = 1; g < 3; ++g) dealStarter(*r.pj, kStarters[g].card, g, false);   // count-ok: two more Grounds for the Round
        int number = kRoundNumber.lo;
        for (const std::unique_ptr<Project> w(new Project); number < kRoundNumber.hi; ++number) {
            *w = *r.pj;
            if (dealRound(*w, number) && w->row[0].ground) break;
        }
        r.home();
        r.key(Key::Play);
        r.to(20);
        deal(r, number);
        r.to(40);
        ok(r.tp.songPlaying && r.tp.pat, "Round " + std::to_string(number) + " opens on Ground " + std::to_string(r.tp.pat + 1));
        r.key(Key::SongK);
        r.to(50);
        ok(r.tp.playing && !r.tp.songPlaying && !r.tp.pat, "undone, Ground 1 loops again and not the Round's: Ground " + std::to_string(r.tp.pat + 1));
    }
    {   // over a song on a kit of the player's own (issue 1513): the kit's name goes with the slot that had it, and UNDO brings both back
        Rig r;
        fresh(r, 1, true);
        ok(rowKitSet(*r.pj, 0, "MY KIT"), "the first slot plays on a kit");
        r.key(Key::Play);
        r.to(20);
        const std::unique_ptr<Project> was(new Project(*r.pj)), valid(new Project);
        deal(r, 7);
        *valid = *r.pj;
        sanitize(*valid);
        ok(!r.pj->rowKits[0][0] && !memcmp((const void*)valid.get(), (const void*)r.pj.get(), sizeof(Project)), "no name of a kit no slot plays on stays: " + std::string(r.pj->rowKits[0]));
        r.key(Key::SongK);
        ok(!strcmp(r.pj->rowKits[0], "MY KIT") && r.pj->row[0].kit == was->row[0].kit, "UNDO: the slot's kit has its name again: " + std::string(r.pj->rowKits[0]));
    }
    {   // what REC has of this run is for the song that plays
        Rig r;
        fresh(r, 1, true);
        r.rec();
        r.to(10);
        deal(r, 5);
        ok(has(r.toast(), "STOP FIRST") && r.pj->rowLen == 2, "not into a recording: " + r.toast());
    }
    {   // the demo: a Round over a song with kits, cards and knob moves, and back
        Rig r;
        makeDemo(*r.pj);
        makeDemoSong(*r.pj);
        r.ui->undoing().start();
        r.songPage();
        r.key(Key::Play);
        r.to(5000);
        const int at = r.tp.playRow;
        const std::unique_ptr<Project> was(new Project);
        copyClean(*r.pj, r.tp, r.sv, *was);
        deal(r, 3);
        r.to(5024);
        ok(r.tp.songPlaying && r.tp.playRow == 0 && r.ui->rowRound() == 3, "over the demo: " + r.toast());
        r.to(6000);
        ok(at > 0 && r.tp.playing && r.tp.playRow > 0, "it plays on");
        r.key(Key::SongK);
        ok(!sameSong(*r.pj, *was), "UNDO of a Round dealt a minute ago asks first: " + r.toast());
        r.to(6004);
        r.key(Key::SongK);
        r.to(6020);
        ok(r.tp.playing && r.tp.songPlaying && r.tp.playRow == at && sameSong(*r.pj, *was), "UNDO: the demo from the slot it was on, " + std::to_string(at) + ": " + std::to_string(r.tp.playRow));
        r.stop();
        ok(!memcmp((const void*)r.pj.get(), (const void*)was.get(), sizeof(Project)), "and STOP leaves it as it was");
    }
}
