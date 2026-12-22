// The song row as it plays (app/Row.h, Sequencer::rowStep): the panel, a sequencer and nothing else. Its page is in test_app.cpp (testRowFace),
// its file in tests/storage. A binary of its own, so a change to the song's player waits for nobody else's test.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "HostServices.h"
#include "LaneEd.h"
#include "app/MidiExport.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Ui.h"

using namespace app;
using namespace laneed;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

struct Silent : NoteSink {
    int32_t noteOn(const NoteStart&, int) override { return 0; }
    void noteOff(int, int32_t, int) override {}
};
bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    Transport tp;
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    Silent sink;
    std::unique_ptr<Ui> ui;
    std::unique_ptr<Sequencer> seq;
    Rig() {
        makeDefaultProject(*pj);
        ui.reset(new Ui(*pj, tp, *lib, sv));
        seq.reset(new Sequencer(*pj, tp, sink));
    }
    void key(Key k) { ui->keyDown(k); ui->keyUp(k); }
    std::string toast() { const char* t = ui->toast(); return t ? t : ""; }
    void run(int blocks) { for (int b = 0; b < blocks; ++b) seq->process(32, sv.now); }
};

// A song leaves the project as it found it (Sequencer::rowEnter, rowLeave): what its changes did to the mutes, the table and FILL goes home at
// STOP and at its end, what the hand did meanwhile stays, a copy made while it plays has none of it, and a song entered anywhere but its
// first slot starts as if it had played up to there.
static void testSongLeaves() {
    using core::LandKind;
    const auto at = [](Rig& r, int slot, int step, LandKind k, int a, int v) {
        ok(rowEventAdd(*r.pj, slot, (uint32_t)step, core::Landing{k, core::LandGrid::Step, (uint8_t)a, 0, (uint16_t)v}), "(placed)");
    };
    const auto play = [](Rig& r, int from) {
        r.tp.pstep = 0; r.tp.gstep = -1; r.tp.startRow = (int8_t)from; r.tp.songPlaying = 1;
        r.tp.playGen = r.tp.playGen + 1;
        r.tp.playing = 1;
    };
    const auto to = [](Rig& r, int step) { for (int b = 0; b < 400000 && r.tp.playing && r.tp.gstep < step; ++b) r.run(1); };
    const auto stop = [](Rig& r) { r.key(Key::Stop); r.run(2); };
    const uint16_t water = cardId("D07"), far = cardId("D10"), hall = cardId("M02");   // What; Where; Where
    // Slot 1: lane 4 goes silent, lane 5 (muted by the player) sounds, Underwater lands. Slot 2: FILL down on its first step. Slot 3: nothing.
    const auto setUp = [&](Rig& r) {
        makeNewProject(*r.pj);
        for (int l = 0; l < 3; ++l) { r.pj->sounds[l].engine = core::unit::Drum; laneEd(*r.pj, 0, l).st[0].ov = 1; }
        for (int g = 0; g < 3; ++g) { r.pj->grounds[g].bars = 1; rowSlotInsert(*r.pj, g, g); }
        r.pj->sounds[4].mute = 1;
        at(r, 0, 2, LandKind::MuteSet, 3, 1);
        at(r, 0, 2, LandKind::MuteSet, 4, 0);
        at(r, 0, 4, LandKind::CardLand, 0, water);
        at(r, 1, 0, LandKind::Fill, FH_FILL, 0);
        r.ui->undoing().start();
    };
    const auto same = [](const Rig& r, const Project& was) { return !memcmp((const void*)r.pj->sounds, (const void*)was.sounds, sizeof was.sounds); };
    const std::unique_ptr<Project> was(new Project), copy(new Project);
    {
        Rig r; setUp(r); *was = *r.pj;
        play(r, 0); to(r, 6);
        ok(laneMuted(*r.pj, r.tp, 3) && !laneMuted(*r.pj, r.tp, 4) && r.tp.cards.idAt(CardSlot::What) == water && !same(r, *was), "(the song has moved two mutes and landed a card)");
        ok(!r.pj->sounds[3].mute && r.pj->sounds[4].mute, "and the mutes in the project are still the player's: the song writes none");
        copyClean(*r.pj, r.tp, r.sv, *copy);
        ok(!memcmp((const void*)copy->sounds, (const void*)was->sounds, sizeof was->sounds), "a save while the song plays has the player's mutes and sounds, not the song's");
        to(r, 18);
        ok(r.tp.fillLanded == FH_FILL, "(it holds FILL)");
        stop(r);
        ok(same(r, *was) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE, "STOP: the mutes, the sounds, the table and FILL are as they were before PLAY");
        ok(!r.tp.songMutes, "and nothing is left to put back");
    }
    {
        Rig r; setUp(r); *was = *r.pj;
        play(r, 0); to(r, 1000); r.run(2);
        ok(r.tp.songEnds == 1 && same(r, *was) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE, "a song that ends by itself leaves the same");
    }
    {   // R4: a muting card over the song's mutes, either way round. Only the hand writes a lane's mute, so neither can be saved or left behind.
        const uint16_t box = cardId("M17");   // Music Box: every lane but the highest goes silent
        const uint8_t slot = (uint8_t)cardById(box)->slot;
        const auto mutes = [](const Project& a, const Project& b) { for (int l = 0; l < cap::kLanes; ++l) if (a.sounds[l].mute != b.sounds[l].mute) return false; return true; };
        for (int first = 0; first < 2; ++first) {   // count-ok: the song mutes first, then the card; and the card first
            Rig r; setUp(r); *was = *r.pj;
            if (first) { r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box}); r.run(2); }
            play(r, 0); to(r, 20);
            if (!first) { r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box}); to(r, 22); }
            ok(r.tp.cards.idAt((CardSlot)slot) == box && r.tp.cards.muted && laneMuted(*r.pj, r.tp, 3), first ? "(the card, then the song's mute)" : "(the song's mute, then the card)");
            ok(mutes(*r.pj, *was), "while both act, the project's mutes are the player's");
            copyClean(*r.pj, r.tp, r.sv, *copy);
            ok(!memcmp((const void*)copy->sounds, (const void*)was->sounds, sizeof was->sounds), "a save now has no lane silenced that the player did not mute");
            stop(r);
            r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, slot, 0, 0}); r.run(2);
            ok(!r.tp.cards.any() && same(r, *was), "after STOP and the lift, every lane is as the player left it");
            for (int l = 0; l < cap::kLanes; ++l) ok(laneMuted(*r.pj, r.tp, l) == (was->sounds[l].mute != 0), "and is heard so");
        }
    }
    {   // the last word: a mute the hand flips on a lane a card silences opens it, and the card's lift leaves the hand's word
        Rig r; setUp(r);
        const uint16_t box = cardId("M17");
        const uint8_t slot = (uint8_t)cardById(box)->slot;
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box}); r.run(2);
        int l = 0;
        while (l < cap::kLanes && !r.tp.cards.mutes(l)) ++l;
        ok(l < cap::kLanes && !r.pj->sounds[l].mute, "(the card silences a lane the player has open)");
        r.tp.muteFlips[l] = r.tp.muteFlips[l] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, (uint8_t)l, 0, r.tp.muteFlips[l]}); r.run(2);
        ok(!laneMuted(*r.pj, r.tp, l) && !r.pj->sounds[l].mute, "the hand's flip opens it: what is heard turns over");
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, slot, 0, 0}); r.run(2);
        ok(!laneMuted(*r.pj, r.tp, l), "and it stays open when the card lifts");
    }
    {   // the hand, meanwhile
        Rig r; setUp(r);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, hall});
        r.run(2);
        ok(r.tp.cards.idAt(CardSlot::Where) == hall, "(a card down before PLAY)");
        at(r, 0, 5, LandKind::CardLand, 0, far);   // the song covers it
        play(r, 0); to(r, 6);
        ok(r.tp.cards.idAt(CardSlot::Where) == far, "(covered by the song's)");
        r.tp.muteFlips[3] = r.tp.muteFlips[3] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, 3, 0, r.tp.muteFlips[3]});   // the song's mute: the hand opens it
        r.tp.muteFlips[2] = r.tp.muteFlips[2] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, 2, 0, r.tp.muteFlips[2]});   // and shuts one the song never touched
        to(r, 8);
        stop(r);
        ok(!r.pj->sounds[3].mute && r.pj->sounds[2].mute && r.pj->sounds[4].mute, "a lane the hand flipped stays as the hand left it; the others go home");
        ok(r.tp.cards.idAt(CardSlot::Where) == hall && !r.tp.cards.idAt(CardSlot::What), "the hand's card under the song's comes back, the song's own go");
    }
    {   // the hand's card over the song's: it stays, and lifts to an empty table
        Rig r; setUp(r); play(r, 0); to(r, 6);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("M09")});   // Human Touch, a What
        to(r, 8);
        stop(r);
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("M09"), "the hand's card stays down after STOP");
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, (uint8_t)CardSlot::What, 0, 0});
        r.run(2);
        ok(!r.tp.cards.any(), "and the song's under it does not come back when it lifts");
    }
    {   // the song lifts its own card and lets go of its own FILL, never a hand's
        Rig r; setUp(r);
        at(r, 0, 10, LandKind::CardLift, (int)CardSlot::What, 0);
        at(r, 1, 8, LandKind::Fill, FH_NONE, 0);
        play(r, 0); to(r, 6);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("M09")});   // over the song's
        to(r, 12);
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("M09"), "the song's lift leaves the hand's card down");
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, (uint8_t)CardSlot::What, 0, 0});
        r.tp.landings.push({LandKind::Fill, core::LandGrid::Step, FH_DRAIN, 0, 0});
        to(r, 14);
        ok(!r.tp.cards.any(), "and the song's own, under it, was lifted");
        to(r, 26);
        ok(r.tp.fillLanded == FH_DRAIN, "a FILL held by hand goes on through the song's press and release");
        stop(r);
        ok(r.tp.fillLanded == FH_DRAIN, "and through STOP");
    }
    {   // the song's lift of its own
        Rig r; setUp(r);
        at(r, 0, 10, LandKind::CardLift, (int)CardSlot::What, 0);
        play(r, 0); to(r, 12);
        ok(!r.tp.cards.any(), "the song lifts its own card");
    }
    {   // in at slot 3: slot 1's mutes and card, and slot 2's FILL
        Rig r; setUp(r); *was = *r.pj;
        play(r, 2); to(r, 1);
        ok(laneMuted(*r.pj, r.tp, 3) && !laneMuted(*r.pj, r.tp, 4) && r.tp.cards.idAt(CardSlot::What) == water && r.tp.fillLanded == FH_FILL,
           "started at a later slot, what the slots before it left down is down");
        stop(r);
        ok(same(r, *was) && !r.tp.cards.any(), "and goes home from there too");
    }
    {   // round again: slot 1 starts clean, not on slot 3's leavings
        Rig r; setUp(r); r.pj->rowLoop = 1; play(r, 0); to(r, 47);
        ok(laneMuted(*r.pj, r.tp, 3), "(silent at the end of the song)");
        to(r, 49);
        ok(!laneMuted(*r.pj, r.tp, 3) && laneMuted(*r.pj, r.tp, 4) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE, "round again, the song starts as the first time");
        to(r, 51);
        ok(laneMuted(*r.pj, r.tp, 3), "and its changes land again");
    }
    {   // a Ground cut in by hand is not the song's to fill
        Rig r; setUp(r); play(r, 0); to(r, 18);
        r.tp.nextPat = 5;
        to(r, 34);
        ok(r.tp.pat == 5 && r.tp.fillLanded == FH_NONE, "a Ground queued by hand: the song's FILL lets go");
    }
    {   // a card the song's place has no use for says nothing, and the song's cards are no gestures
        Rig r; setUp(r);
        at(r, 0, 6, LandKind::CardLand, 0, cardId("M01"));   // Fireflies Wake, with no Fireflies
        play(r, 0); to(r, 8);
        ok(!r.tp.cardRefusals && !r.tp.landed, "the song's cards land without a message and without a gesture for UNDO");
    }
    {   // the exports run the same player
        Rig r; setUp(r); *was = *r.pj;
        struct Sink : ByteSink { size_t n = 0; bool write(const void*, size_t k) override { n += k; return true; } } o;
        ok(writeSongMidi(*r.pj, kRowSong, r.lib.get(), o) && o.n && same(r, *was), "a MIDI file of the song leaves the project as it was");
    }
}

// One change of the song by hand (design 13.1): CHANGE picks it, WHEN moves it, the small ring takes it out and leaves the slot; each is one UNDO
static void testOneChange() {
    Rig r;
    makeNewProject(*r.pj);
    for (int g = 0; g < 2; ++g) { r.pj->grounds[g].bars = 1; rowSlotInsert(*r.pj, g, g); }
    const auto put = [&](int slot, int step, int lane, int on) {
        rowEventAdd(*r.pj, slot, (uint32_t)step, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)lane, 0, (uint16_t)on});
    };
    put(0, 2, 3, 1); put(0, 6, 3, 0); put(1, 1, 5, 1);
    r.ui->undoing().start();
    const auto rest = [&] { for (int i = 0; i < 80; ++i) { r.sv.now += 20; r.ui->tick(); } };
    const auto says = [&](int e) { Cell c[8]; r.ui->settle(); r.ui->cells(c); return std::string(c[e].value.c_str()); };
    const auto same = [&](const Project& was) { return r.pj->nRowEvents == was.nRowEvents && r.pj->rowLen == was.rowLen && !memcmp(r.pj->rowEvents, was.rowEvents, sizeof was.rowEvents); };
    const std::unique_ptr<Project> was(new Project(*r.pj));
    constexpr int kChange = 5, kWhen = 6;
    r.key(Key::Glob); r.key(Key::Right); r.key(Key::Right);
    ok(says(kChange) == "2 HERE" && r.ui->rowChange() < 0, "nothing is picked until the knob turns");
    r.ui->turn(kWhen, 1);
    ok(same(*was), "and WHEN moves nothing then");
    r.ui->turn(kChange, 2);
    ok(says(kChange) == "SOUND 4" && says(kWhen) == "1.2.3" && r.ui->rowChange() == 1, "CHANGE picks the second, by what it does and when");
    rest();
    ok(!r.ui->undoing().undos(), "picking is not an edit");
    r.ui->turn(kWhen, -3); r.ui->turn(kWhen, -2);
    ok(r.pj->nRowEvents == 3 && r.pj->rowEvents[0].step == 1 && r.ui->rowChange() == 0 && says(kChange) == "SOUND 4", "WHEN takes it over the other, and it stays picked");
    rest();
    r.key(Key::SongK);
    ok(same(*was), "one UNDO for the turn");
    rest();
    r.key(Key::Clear);
    ok(r.pj->nRowEvents == 2 && r.pj->rowLen == 2, "the small ring takes the change out, and the slot stays");
    rest();
    r.key(Key::SongK);
    ok(same(*was), "one UNDO brings it back");
    r.key(Key::Down);
    ok(r.ui->rowChange() < 0 && says(kChange) == "1 HERE", "on another slot nothing is picked");
    r.ui->turn(kChange, 1);
    r.key(Key::Clear);
    ok(r.pj->rowLen == 2 && r.pj->nRowEvents == 2 && says(kChange) == "NONE", "the last of a slot goes, and the knob says so");
    r.key(Key::Clear);
    ok(r.pj->rowLen == 2 && has(r.toast(), "NO CHANGES"), "with none there the small ring says so, and never takes the slot: " + r.toast());
    r.key(Key::Left); r.key(Key::Clear);
    ok(r.pj->rowLen == 1, "on SONG it takes the slot");
}

// Typing a song: each message names the slot it wrote, and PLAY starts where the typing did (audit finding 6), unless a slot was picked since
static void testTyping() {
    Rig r;
    makeNewProject(*r.pj);
    const auto type = [&](int g) { r.ui->keyDown(Key::Glob); r.ui->layerDown(g); r.ui->layerUp(g); r.ui->keyUp(Key::Glob); };
    const int song[] = {0, 0, 1, 0};
    for (int i = 0; i < 4; ++i) {
        type(song[i]);
        const std::string want = "SLOT " + std::to_string(i + 1) + " ";
        ok(has(r.toast(), want.c_str()) && has(r.toast(), ("GROUND " + std::to_string(song[i] + 1)).c_str()), "typed: " + r.toast());
    }
    ok(r.pj->rowLen == 4 && r.pj->row[2].ground == 1, "four slots, whether the ring is held or pressed for each");
    r.key(Key::Play);
    ok(r.tp.songPlaying && r.tp.startRow == 0, "PLAY starts on the first slot typed");
    r.key(Key::Stop);
    r.key(Key::Down); r.key(Key::Down);
    r.key(Key::Play);
    ok(r.tp.startRow == 2, "and on the slot picked after that");
    r.key(Key::Stop);
    type(1);
    ok(r.pj->rowLen == 4 && r.pj->row[2].ground == 1 && has(r.toast(), "SLOT 3 "), "typing over a slot names it: " + r.toast());
    type(1);
    r.key(Key::Up);
    r.key(Key::Play);
    ok(r.tp.startRow == 2, "a slot picked by hand after typing is where PLAY starts, slot " + std::to_string(r.tp.startRow + 1));
    r.key(Key::Stop);
}

// PLAY says there is nothing to play only when what starts is empty, not when the Ground on show is (audit finding 9)
static void testPlayLooksAhead() {
    Rig r;
    makeDemo(*r.pj);
    int empty = -1;
    for (int g = 0; g < kGrounds && empty < 0; ++g) {
        bool any = false;
        for (int l = 0; l < kLanes; ++l) any = any || lanePlaysOn(*r.pj, r.pj->grounds[g], l);
        if (!any) empty = g;
    }
    ok(empty > 0, "(the demo has an empty Ground)");
    r.pj->rowLen = 0;
    rowSlotInsert(*r.pj, 0, 0);
    r.tp.pat = empty;
    r.key(Key::Glob); r.key(Key::Right); r.key(Key::Play);
    ok(!has(r.toast(), "NOTHING TO PLAY"), "the song plays Ground 1: " + r.toast());
    r.key(Key::Stop);
    r.pj->row[0].ground = (uint8_t)empty;
    r.tp.pat = 0;
    r.key(Key::Play);
    ok(has(r.toast(), "NOTHING TO PLAY"), "the song starts on an empty Ground: " + r.toast());
    r.key(Key::Stop);
}

// A Ground made shorter under the playhead (BARS on the song face) wraps on a bar line, never inside a bar; made longer, it plays on.
static void testBarsUnderThePlayhead() {
    Rig r;
    makeNewProject(*r.pj);
    r.pj->grounds[0].bars = 4;
    r.tp.pstep = 0; r.tp.gstep = -1; r.tp.playGen = r.tp.playGen + 1; r.tp.playing = 1;
    const auto to = [&](int step) { for (int b = 0; b < 400000 && r.tp.gstep < step; ++b) r.run(1); };
    to(37);   // bar 3, step 6
    ok(r.tp.pstep > 32 && r.tp.pstep < 48, "(inside bar 3)");
    r.pj->grounds[0].bars = 1;
    bool inside = true;
    int last = r.tp.pstep;
    for (int b = 0; b < 400000 && r.tp.gstep < 46; ++b) { r.run(1); inside = inside && r.tp.pstep >= last; last = r.tp.pstep; }
    ok(inside && r.tp.pstep >= 38, "made one bar long while bar 3 plays: bar 3 plays to its end");
    to(49);
    ok(r.tp.pstep >= 1 && r.tp.pstep <= 3, "and the Ground wraps on that bar line");
    to(66);
    ok(r.tp.pstep >= 1 && r.tp.pstep <= 4, "then every bar");
    r.pj->grounds[0].bars = 2;
    to(82);
    ok(r.tp.pstep >= 17 && r.tp.pstep <= 20, "made longer, it plays on into the new bar");
}

// The card on its way, which the song page names (app::rowNextCard).
static void testNextCard() {
    const std::unique_ptr<Project> pj(new Project);
    makeNewProject(*pj);
    for (int g = 0; g < 2; ++g) { pj->grounds[g].bars = 1; rowSlotInsert(*pj, g, g); pj->row[g].times = 2; }
    const core::Landing card{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")};
    rowEventAdd(*pj, 0, 16, core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_FILL, 0, 0});
    rowEventAdd(*pj, 0, 20, card);
    rowEventAdd(*pj, 1, 16, card);
    int bars = -1;
    ok(rowNextCard(*pj, 0, 0, bars) == &pj->rowEvents[1] && bars == 1, "a card in the next bar is one bar off");
    ok(rowNextCard(*pj, 0, 16, bars) == &pj->rowEvents[1] && bars == 0, "and then in this one");
    ok(rowNextCard(*pj, 0, 20, bars) == &pj->rowEvents[2] && bars == 2, "landed, the one after it counts: in the next slot, two bars off");
    ok(!rowNextCard(*pj, 1, 16, bars), "and after the last there is none");
}

int main() {
    testOneChange();
    testTyping();
    testPlayLooksAhead();
    testSongLeaves();
    testBarsUnderThePlayhead();
    testNextCard();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
