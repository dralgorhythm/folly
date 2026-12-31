// The song row as it plays (app/Row.h, Sequencer::rowStep) and the song page's keys: the panel and a sequencer, no
// audio.
#include <stdio.h>
#include <string.h>

#include <math.h>

#include <memory>
#include <string>
#include <vector>

#define HEAP_SEAL_COUNTS
#include "HostServices.h"
#include "LaneEd.h"
#include "SaveTo.h"
#include "app/Model.h"
#include "app/KitSwap.h"
#include "app/MidiExport.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Ui.h"
#include "app/Deck.h"

using namespace app;
using namespace laneed;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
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
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
    }
    void shiftKey(Key k) {
        ui->keyDown(Key::Shift);
        key(k);
        ui->keyUp(Key::Shift);
    }
    void marked(Key k) {
        ui->keyDown(k);
        key(Key::Ok);
        ui->keyUp(k);
    }   // held, with three bars
    std::string toast() {
        const char* t = ui->toast();
        return t ? t : "";
    }
    void run(int blocks) {
        for (int b = 0; b < blocks; ++b) seq->process(32, sv.now);
    }
};

// A song leaves the project as it found it (Sequencer::rowEnter, rowLeave).
static void testSongLeaves() {
    using core::LandKind;
    const auto at = [](Rig& r, int slot, int step, LandKind k, int a, int v) {
        ok(rowEventAdd(*r.pj, slot, (uint32_t)step, core::Landing{k, core::LandGrid::Step, (uint8_t)a, 0, (uint16_t)v}),
           "(placed)");
    };
    const auto play = [](Rig& r, int from) {
        r.tp.pstep = 0;
        r.tp.gstep = -1;
        r.tp.startRow = (int8_t)from;
        r.tp.songPlaying = 1;
        r.tp.playGen = r.tp.playGen + 1;
        r.tp.playing = 1;
    };
    const auto to = [](Rig& r, int step) {
        for (int b = 0; b < 400000 && r.tp.playing && r.tp.gstep < step; ++b) r.run(1);
    };
    const auto stop = [](Rig& r) {
        r.key(Key::Stop);
        r.run(2);
    };
    const uint16_t water = cardId("D07"), far = cardId("D10"), hall = cardId("M02");   // What; Where; Where
    // Slot 1: lane 4 goes silent, lane 5 (muted by the player) sounds, Deep Water lands. Slot 2: FILL down. Slot 3:
    // nothing.
    const auto setUp = [&](Rig& r) {
        makeNewProject(*r.pj);
        for (int l = 0; l < 3; ++l) {
            r.pj->sounds[l].engine = core::unit::Drum;
            laneEd(*r.pj, 0, l).st[0].ov = 1;
        }
        for (int g = 0; g < 3; ++g) {
            r.pj->grounds[g].bars = 1;
            rowSlotInsert(*r.pj, g, g);
        }
        r.pj->sounds[4].mute = 1;
        at(r, 0, 2, LandKind::MuteSet, 3, 1);
        at(r, 0, 2, LandKind::MuteSet, 4, 0);
        at(r, 0, 4, LandKind::CardLand, 0, water);
        at(r, 1, 0, LandKind::Fill, FH_FILL, 0);
        r.ui->undoing().start();
    };
    const auto same = [](const Rig& r, const Project& was) {
        return !memcmp((const void*)r.pj->sounds, (const void*)was.sounds, sizeof was.sounds);
    };
    const std::unique_ptr<Project> was(new Project), copy(new Project);
    {
        Rig r;
        setUp(r);
        *was = *r.pj;
        play(r, 0);
        to(r, 6);
        ok(laneMuted(*r.pj, r.tp, 3) && !laneMuted(*r.pj, r.tp, 4) && r.tp.cards.idAt(CardSlot::What) == water &&
               !same(r, *was),
           "(the song has moved two mutes and landed a card)");
        ok(!r.pj->sounds[3].mute && r.pj->sounds[4].mute,
           "and the mutes in the project are still the player's: the song writes none");
        copyClean(*r.pj, r.tp, r.sv, *copy);
        ok(!memcmp((const void*)copy->sounds, (const void*)was->sounds, sizeof was->sounds),
           "a save while the song plays has the player's mutes and sounds, not the song's");
        to(r, 18);
        ok(r.tp.fillLanded == FH_FILL, "(it holds FILL)");
        stop(r);
        ok(same(r, *was) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE,
           "STOP: the mutes, the sounds, the table and FILL are as they were before PLAY");
        ok(!r.tp.songMutes, "and nothing is left to put back");
    }
    {
        Rig r;
        setUp(r);
        *was = *r.pj;
        play(r, 0);
        to(r, 1000);
        r.run(2);
        ok(r.tp.songEnds == 1 && same(r, *was) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE,
           "a song that ends by itself leaves the same");
    }
    {   // a muting card over the song's mutes, either way round
        const uint16_t box = cardId("M17");   // Music Box: every lane but the highest goes silent
        const uint8_t slot = (uint8_t)deckCard(box)->slot;
        const auto mutes = [](const Project& a, const Project& b) {
            for (int l = 0; l < cap::kLanes; ++l)
                if (a.sounds[l].mute != b.sounds[l].mute) return false;
            return true;
        };
        for (int first = 0; first < 2; ++first) {
            Rig r;
            setUp(r);
            *was = *r.pj;
            if (first) {
                r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box});
                r.run(2);
            }
            play(r, 0);
            to(r, 20);
            if (!first) {
                r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box});
                to(r, 22);
            }
            ok(r.tp.cards.idAt((CardSlot)slot) == box && r.tp.cards.muted && laneMuted(*r.pj, r.tp, 3),
               first ? "(the card, then the song's mute)" : "(the song's mute, then the card)");
            ok(mutes(*r.pj, *was), "while both act, the project's mutes are the player's");
            copyClean(*r.pj, r.tp, r.sv, *copy);
            ok(!memcmp((const void*)copy->sounds, (const void*)was->sounds, sizeof was->sounds),
               "a save now has no lane silenced that the player did not mute");
            stop(r);
            r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, slot, 0, 0});
            r.run(2);
            ok(!r.tp.cards.any() && same(r, *was), "after STOP and the lift, every lane is as the player left it");
            for (int l = 0; l < cap::kLanes; ++l)
                ok(laneMuted(*r.pj, r.tp, l) == (was->sounds[l].mute != 0), "and is heard so");
        }
    }
    {
        Rig r;
        setUp(r);
        const uint16_t box = cardId("M17");
        const uint8_t slot = (uint8_t)deckCard(box)->slot;
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, box});
        r.run(2);
        int l = 0;
        while (l < cap::kLanes && !r.tp.cards.mutes(l)) ++l;
        ok(l < cap::kLanes && !r.pj->sounds[l].mute, "(the card silences a lane the player has open)");
        r.tp.muteFlips[l] = r.tp.muteFlips[l] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, (uint8_t)l, 0, r.tp.muteFlips[l]});
        r.run(2);
        ok(!laneMuted(*r.pj, r.tp, l) && !r.pj->sounds[l].mute, "the hand's flip opens it: what is heard turns over");
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, slot, 0, 0});
        r.run(2);
        ok(!laneMuted(*r.pj, r.tp, l), "and it stays open when the card lifts");
    }
    {
        Rig r;
        setUp(r);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, hall});
        r.run(2);
        ok(r.tp.cards.idAt(CardSlot::Where) == hall, "(a card down before PLAY)");
        at(r, 0, 5, LandKind::CardLand, 0, far);
        play(r, 0);
        to(r, 6);
        ok(r.tp.cards.idAt(CardSlot::Where) == far, "(covered by the song's)");
        r.tp.muteFlips[3] = r.tp.muteFlips[3] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, 3, 0, r.tp.muteFlips[3]});
        r.tp.muteFlips[2] = r.tp.muteFlips[2] + 1;
        r.tp.landings.push({LandKind::MuteFlip, core::LandGrid::Step, 2, 0, r.tp.muteFlips[2]});
        to(r, 8);
        stop(r);
        ok(!r.pj->sounds[3].mute && r.pj->sounds[2].mute && r.pj->sounds[4].mute,
           "a lane the hand flipped stays as the hand left it; the others go home");
        ok(r.tp.cards.idAt(CardSlot::Where) == hall && !r.tp.cards.idAt(CardSlot::What),
           "the hand's card under the song's comes back, the song's own go");
    }
    {
        Rig r;
        setUp(r);
        play(r, 0);
        to(r, 6);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("M09")});   // Human Touch
        to(r, 8);
        stop(r);
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("M09"), "the hand's card stays down after STOP");
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, (uint8_t)CardSlot::What, 0, 0});
        r.run(2);
        ok(!r.tp.cards.any(), "and the song's under it does not come back when it lifts");
    }
    {
        Rig r;
        setUp(r);
        at(r, 0, 10, LandKind::CardLift, (int)CardSlot::What, 0);
        at(r, 1, 8, LandKind::Fill, FH_NONE, 0);
        play(r, 0);
        to(r, 6);
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("M09")});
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
    {
        Rig r;
        setUp(r);
        at(r, 0, 10, LandKind::CardLift, (int)CardSlot::What, 0);
        play(r, 0);
        to(r, 12);
        ok(!r.tp.cards.any(), "the song lifts its own card");
    }
    {   // slot 1's mutes and card, and slot 2's FILL
        Rig r;
        setUp(r);
        *was = *r.pj;
        play(r, 2);
        to(r, 1);
        ok(laneMuted(*r.pj, r.tp, 3) && !laneMuted(*r.pj, r.tp, 4) && r.tp.cards.idAt(CardSlot::What) == water &&
               r.tp.fillLanded == FH_FILL,
           "started at a later slot, what the slots before it left down is down");
        stop(r);
        ok(same(r, *was) && !r.tp.cards.any(), "and goes home from there too");
    }
    {
        Rig r;
        setUp(r);
        r.pj->rowLoop = 1;
        play(r, 0);
        to(r, 47);
        ok(laneMuted(*r.pj, r.tp, 3), "(silent at the end of the song)");
        to(r, 49);
        ok(!laneMuted(*r.pj, r.tp, 3) && laneMuted(*r.pj, r.tp, 4) && !r.tp.cards.any() && r.tp.fillLanded == FH_NONE,
           "round again, the song starts as the first time");
        to(r, 51);
        ok(laneMuted(*r.pj, r.tp, 3), "and its changes land again");
    }
    {
        Rig r;
        setUp(r);
        play(r, 0);
        to(r, 18);
        r.tp.nextPat = 5;
        to(r, 34);
        ok(r.tp.pat == 5 && r.tp.fillLanded == FH_NONE, "a Ground queued by hand: the song's FILL lets go");
    }
    {
        Rig r;
        setUp(r);
        at(r, 0, 6, LandKind::CardLand, 0, cardId("M01"));
        play(r, 0);
        to(r, 8);
        ok(!r.tp.cardRefusals && !r.tp.landed,
           "the song's cards land without a message and without a gesture for UNDO");
    }
    {   // the exports run the same player
        Rig r;
        setUp(r);
        *was = *r.pj;
        struct Sink : ByteSink {
            size_t n = 0;
            bool write(const void*, size_t k) override {
                n += k;
                return true;
            }
        } o;
        ok(writeSongMidi(*r.pj, kRowSong, r.lib.get(), o) && o.n && same(r, *was),
           "a MIDI file of the song leaves the project as it was");
        midiExportInit();
        gLateAllocs = 0;
        {
            const HeapSealed s;
            writeSongMidi(*r.pj, kRowSong, r.lib.get(), o);
        }
        ok(!gLateAllocs, "a MIDI file is made without new memory: the board has none after its start");
    }
}

static void testOneChange() {
    Rig r;
    makeNewProject(*r.pj);
    for (int g = 0; g < 2; ++g) {
        r.pj->grounds[g].bars = 1;
        rowSlotInsert(*r.pj, g, g);
    }
    const auto put = [&](int slot, int step, int lane, int on) {
        rowEventAdd(*r.pj, slot, (uint32_t)step,
                    core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)lane, 0, (uint16_t)on});
    };
    put(0, 2, 3, 1);
    put(0, 6, 3, 0);
    put(1, 1, 5, 1);
    r.ui->undoing().start();
    const auto rest = [&] {
        for (int i = 0; i < 80; ++i) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto says = [&](int e) {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        return std::string(c[e].value.c_str());
    };
    const auto same = [&](const Project& was) {
        return r.pj->nRowEvents == was.nRowEvents && r.pj->rowLen == was.rowLen &&
            !memcmp(r.pj->rowEvents, was.rowEvents, sizeof was.rowEvents);
    };
    const std::unique_ptr<Project> was(new Project(*r.pj));
    constexpr int kChange = 5, kWhen = 6;
    r.shiftKey(Key::Lane);
    r.key(Key::Spare);   // (KNOBS: a level up, CHANGES)
    ok(says(kChange) == "2 HERE" && r.ui->rowPicked().at < 0, "nothing is picked until the knob turns");
    r.ui->turn(kWhen, 1);
    ok(same(*was), "and WHEN moves nothing then");
    r.ui->turn(kChange, 2);
    ok(says(kChange) == "SOUND 4" && says(kWhen) == "1.2.3" && r.ui->rowPicked().at == 1,
       "CHANGE picks the second, by what it does and when");
    rest();
    ok(!r.ui->undoing().undos(), "picking is not an edit");
    r.ui->turn(kWhen, -3);
    r.ui->turn(kWhen, -2);
    ok(r.pj->nRowEvents == 3 && r.pj->rowEvents[0].step == 1 && r.ui->rowPicked().at == 0 && says(kChange) == "SOUND 4",
       "WHEN takes it over the other, and it stays picked");
    rest();
    r.key(Key::SongK);
    ok(same(*was), "one UNDO for the turn");
    rest();
    r.marked(Key::Clear);
    ok(r.pj->nRowEvents == 2 && r.pj->rowLen == 2, "the small ring takes the change out, and the slot stays");
    rest();
    r.key(Key::SongK);
    ok(same(*was), "one UNDO brings it back");
    r.key(Key::Right);
    ok(r.ui->rowPicked().at < 0 && says(kChange) == "1 HERE", "on another slot nothing is picked");
    r.ui->turn(kChange, 1);
    r.marked(Key::Clear);
    ok(r.pj->rowLen == 2 && r.pj->nRowEvents == 2 && says(kChange) == "NONE",
       "the last of a slot goes, and the knob says so");
    r.marked(Key::Clear);
    ok(r.pj->rowLen == 2 && has(r.toast(), "NO CHANGES"),
       "with none there the small ring says so, and never takes the slot: " + r.toast());
    r.key(Key::Spare);
    r.marked(Key::Clear);
    ok(r.pj->rowLen == 1, "on SONG it takes the slot");
    rest();
    r.key(Key::Clear);
    r.sv.now += 60;
    r.key(Key::Ok);
    ok(r.pj->rowLen == 1, "three bars rolled off the small ring adds no slot");
    rest();
    r.key(Key::Ok);
    ok(r.pj->rowLen == 2, "on its own it does");
}

static void testTyping() {
    Rig r;
    makeNewProject(*r.pj);
    r.shiftKey(Key::Lane);
    const auto type = [&](int g) {
        r.ui->keyDown(Key::Lane);
        r.ui->layerDown(g);
        r.ui->layerUp(g);
        r.ui->keyUp(Key::Lane);
    };
    const int song[] = {0, 0, 1, 0};
    for (int i = 0; i < 4; ++i) {
        type(song[i]);
        const std::string want = "SLOT " + std::to_string(i + 1) + " ";
        ok(has(r.toast(), want.c_str()) && has(r.toast(), ("GROUND " + std::to_string(song[i] + 1)).c_str()),
           "typed: " + r.toast());
    }
    ok(r.pj->rowLen == 4 && r.pj->row[2].ground == 1, "four slots, whether L is held or pressed for each");
    r.key(Key::Play);
    ok(r.tp.songPlaying && r.tp.startRow == 0, "PLAY starts on the first slot typed");
    r.key(Key::Stop);
    r.key(Key::Right);
    r.key(Key::Right);
    r.key(Key::Play);
    ok(r.tp.startRow == 2, "and on the slot picked after that");
    r.key(Key::Stop);
    type(1);
    ok(r.pj->rowLen == 4 && r.pj->row[2].ground == 1 && has(r.toast(), "SLOT 3 "),
       "typing over a slot names it: " + r.toast());
    type(1);
    r.key(Key::Left);
    r.key(Key::Play);
    ok(r.tp.startRow == 2,
       "a slot picked by hand after typing is where PLAY starts, slot " + std::to_string(r.tp.startRow + 1));
    r.key(Key::Stop);
}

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
    r.shiftKey(Key::Lane);
    r.key(Key::Play);
    ok(!has(r.toast(), "NOTHING TO PLAY"), "the song plays Ground 1: " + r.toast());
    r.key(Key::Stop);
    r.pj->row[0].ground = (uint8_t)empty;
    r.tp.pat = 0;
    r.key(Key::Play);
    ok(has(r.toast(), "IS EMPTY, YOUR MUSIC IS IN"), "the song starts on an empty Ground: " + r.toast());
    r.key(Key::Stop);
}

static void testBarsUnderThePlayhead() {
    Rig r;
    makeNewProject(*r.pj);
    r.pj->grounds[0].bars = 4;
    r.tp.pstep = 0;
    r.tp.gstep = -1;
    r.tp.playGen = r.tp.playGen + 1;
    r.tp.playing = 1;
    const auto to = [&](int step) {
        for (int b = 0; b < 400000 && r.tp.gstep < step; ++b) r.run(1);
    };
    to(37);   // bar 3, step 6
    ok(r.tp.pstep > 32 && r.tp.pstep < 48, "(inside bar 3)");
    r.pj->grounds[0].bars = 1;
    bool inside = true;
    int last = r.tp.pstep;
    for (int b = 0; b < 400000 && r.tp.gstep < 46; ++b) {
        r.run(1);
        inside = inside && r.tp.pstep >= last;
        last = r.tp.pstep;
    }
    ok(inside && r.tp.pstep >= 38, "made one bar long while bar 3 plays: bar 3 plays to its end");
    to(49);
    ok(r.tp.pstep >= 1 && r.tp.pstep <= 3, "and the Ground wraps on that bar line");
    to(66);
    ok(r.tp.pstep >= 1 && r.tp.pstep <= 4, "then every bar");
    r.pj->grounds[0].bars = 2;
    to(82);
    ok(r.tp.pstep >= 17 && r.tp.pstep <= 20, "made longer, it plays on into the new bar");
}

static void testNextCard() {
    const std::unique_ptr<Project> pj(new Project);
    makeNewProject(*pj);
    for (int g = 0; g < 2; ++g) {
        pj->grounds[g].bars = 1;
        rowSlotInsert(*pj, g, g);
        pj->row[g].times = 2;
    }
    const core::Landing card{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")};
    rowEventAdd(*pj, 0, 16, core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_FILL, 0, 0});
    rowEventAdd(*pj, 0, 20, card);
    rowEventAdd(*pj, 1, 16, card);
    int bars = -1;
    ok(rowNextCard(*pj, 0, 0, bars) == &pj->rowEvents[1] && bars == 1, "a card in the next bar is one bar off");
    ok(rowNextCard(*pj, 0, 16, bars) == &pj->rowEvents[1] && bars == 0, "and then in this one");
    ok(rowNextCard(*pj, 0, 20, bars) == &pj->rowEvents[2] && bars == 2,
       "landed, the one after it counts: in the next slot, two bars off");
    ok(!rowNextCard(*pj, 1, 16, bars), "and after the last there is none");
}

// A slot that names a kit (app/KitSwap.h): neither a save nor UNDO may take its sounds for the player's own.
static void testSongKit() {
    namespace col = engines::colour;
    using core::LandKind;
    struct KitRig : Rig {
        std::unique_ptr<Kit> staged{new Kit}, home{new Kit};
        bool ring = false;   // a note or an echo is still in the air
        KitRig() {
            tp.kit.staged = staged.get();
            tp.songKit.home = home.get();
            makeNewProject(*pj);
            for (int l = 0; l < 3; ++l) {
                pj->sounds[l].engine = core::unit::Prism;
                laneEd(*pj, 0, l).st[0].ov = 1;
            }
            pj->sounds[0].colour[col::LEVEL] = -30;
            pj->sounds[2].midiNote = 47;
            for (int g = 0; g < 4; ++g) {
                pj->grounds[g].bars = 1;
                rowSlotInsert(*pj, g, g);
            }
            pj->row[1].kit = 2;   // PORCH LIGHT
            pj->row[2].kit = 2;
            pj->row[3].kit = 4;   // BELL TOWER
            setLock(pj->grounds[1], stepPos(0, 0), 1, 5);   // on a lane whose engine the kit changes
            go(4);   // the first pass takes the project as the device started with it
            ui->undoing().start();
        }
        void go(int blocks) {
            for (int b = 0; b < blocks; ++b) {
                ui->tick();
                seq->process(32, sv.now);
                seq->rings(ring);
            }
        }
        void to(int step) {
            for (int b = 0; b < 400000 && tp.playing && tp.gstep < step; ++b) go(1);
            go(4);
        }
        void play(int from) {
            songKitStage(*pj, tp, from);
            tp.pstep = 0;
            tp.gstep = -1;
            tp.startRow = (int8_t)from;
            tp.songPlaying = 1;
            tp.playGen = tp.playGen + 1;
            tp.playing = 1;
        }
        void stop() {
            key(Key::Stop);
            go(4);
        }
        void turn(int lane, int v) {
            sv.now += 5000;
            ui->undoing().begin(sv.now);
            pj->sounds[lane].colour[col::LEVEL] = (int16_t)v;
            ui->undoing().name("LEVEL");
            go(200);
        }
        int level(int lane) const { return pj->sounds[lane].colour[col::LEVEL]; }
        void undo() {
            sv.now += 5000;
            key(Key::SongK);
            go(200);
        }
        bool plays(uint8_t kit) const {
            Kit k;
            if (!factoryKitInto(kit - 1, k) || pj->kit != k.kit || memcmp(&pj->fx, &k.fx, sizeof k.fx)) return false;
            for (int l = 0; l < cap::kLanes; ++l) {
                // a lane the kit has none for plays the player's own
                const Sound& due = kitHas(k, l) ? k.sounds[l] : tp.songKit.home->sounds[l];
                if (pj->sounds[l].engine != due.engine || memcmp(pj->sounds[l].params, due.params, sizeof due.params))
                    return false;
            }
            return true;
        }
    };
    const auto same = [](const Project& a, const Project& b) {
        return !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
            !memcmp(&a.fx, &b.fx, sizeof a.fx) && !memcmp(a.mixMovers, b.mixMovers, sizeof a.mixMovers) &&
            a.kit == b.kit && !memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof a.grounds);
    };
    const std::unique_ptr<Project> was(new Project), copy(new Project);
    {
        KitRig r;
        *was = *r.pj;
        r.play(0);
        r.to(14);
        ok(!r.tp.songKit.on && same(*r.pj, *was), "a slot with no kit plays the player's own sounds");
        r.to(16);
        ok(r.tp.songKit.on == 2 && r.plays(2), "a slot's kit sounds from its first step");
        ok(r.pj->sounds[2].midiNote == 47 && (r.tp.songKit.lanes & 1),
           "the lane keeps its MIDI note, and its engine is another");
        ok(!memcmp((const void*)r.pj->grounds, (const void*)was->grounds, sizeof was->grounds),
           "no lock in any Ground is touched");
        const uint32_t moved = r.tp.songKit.moved;
        r.to(33);
        ok(r.tp.songKit.moved == moved, "the next slot on the same kit changes nothing");
        r.pj->sounds[1].colour[col::PAN] = 100;
        copyClean(*r.pj, r.tp, r.sv, *copy);
        ok(same(*copy, *was), "a save while the song's kit is on has the player's own sounds");
        r.to(48);
        ok(r.plays(4), "one kit goes straight to the next");
        r.stop();
        ok(same(*r.pj, *was) && !r.tp.songKit.on && !r.tp.songKit.lanes,
           "STOP: the player's own sounds, effects and locks are back");
        r.play(2);
        r.to(0);
        ok(r.plays(2), "started at a later slot, its kit is on from the first step");
        r.ring = true;
        r.stop();
        r.go(400);
        ok(r.plays(2), "STOP: its last notes ring out on it");
        r.sv.lib = r.lib.get();   // the kept file names its samples
        ++r.pj->bpm;
        r.sv.now += 900;
        r.go(1);
        *copy = *was;
        ++copy->bpm;
        MemSink own;
        ok(r.plays(2) && writeProject(*copy, own, r.sv.lib) && r.sv.work == own.bytes,
           "and what is kept meanwhile has the player's own (#1871)");
        r.ring = false;
        r.go(2);
        ok(same(*r.pj, *was) && !r.tp.songKit.on, "and the player's own are back when they have");
        r.play(2);
        r.to(0);
        r.ring = true;
        r.stop();
        r.play(0);
        r.go(1);
        ok(same(*r.pj, *was), "PLAY from a slot without one, the notes before it still ringing: the player's own");
        r.stop();
        r.play(2);
        r.to(0);
        r.stop();
        r.key(Key::Mixer);
        r.ui->turn(0, 1);
        ok(!r.tp.songKit.on && !same(*r.pj, *was), "a knob turned while they ring is turned on the player's own");
        r.undo();
        ok(same(*r.pj, *was), "and UNDO takes it back");
        r.play(2);
        r.to(0);
        r.stop();
        r.tp.live.push(LiveHit{0, 100});
        r.go(1);
        ok(!r.tp.songKit.on, "and so is a note from a keyboard played on them");
        r.ring = false;
        r.stop();
        r.play(2);
        r.to(0);
        r.to(1000);
        r.go(4);
        ok(r.tp.songEnds == 1 && same(*r.pj, *was), "the song's end brings them back too");
    }
    for (const bool own : {true, false}) {   // the player's own song has a mover for the mix, or the kit has
        KitRig r;
        const Mover gold = moverOn(moverWave(audio::Wave::Sine), MIX_FILTER, 300);
        if (own) r.pj->mixMovers[0] = gold;
        r.go(400);
        r.ui->undoing().start();
        *was = *r.pj;
        const int undos = r.ui->undoing().undos();
        r.play(0);
        if (!own) r.staged->mixMovers[0] = gold;
        r.to(17);
        ok(r.tp.songKit.on && r.pj->mixMovers[0].depth == (own ? 0 : 300),
           "a slot's kit brings its own movers for the mix, or none");
        r.sv.now += 5000;
        r.go(400);
        ok(r.ui->undoing().undos() == undos, "(landing it is nothing to undo)");
        r.stop();
        r.sv.now += 5000;
        r.go(400);
        ok(same(*r.pj, *was) && r.ui->undoing().undos() == undos,
           "STOP: the player's own are back, with nothing to undo");
    }
    {
        KitRig r;
        r.pj->mixMovers[0] = moverOn(moverWave(audio::Wave::Sine), MIX_FILTER, 300);
        r.go(400);
        r.ui->undoing().start();
        *was = *r.pj;
        r.play(0);
        r.to(17);
        r.sv.now += 5000;
        r.ui->undoing().begin(r.sv.now);
        r.pj->mixMovers[1] = moverOn(moverWave(audio::Wave::Sine), MIX_WIDTH, -500);
        r.ui->undoing().name("DEPTH");
        r.go(200);
        r.stop();
        r.sv.now += 5000;
        r.go(400);
        ok(same(*r.pj, *was), "a mover for the mix set up on the song's kit is gone with it");
        r.undo();
        ok(same(*r.pj, *was), "and UNDO puts nothing of the kit's on the player's own");
    }
    {
        KitRig r;
        r.pj->mixMovers[0] = moverOn(moverWave(audio::Wave::Sine), MIX_FILTER, 300);
        r.go(400);
        r.ui->undoing().start();
        *was = *r.pj;
        r.play(0);
        r.to(2);
        r.ui->keyDown(Key::StepK);
        r.ui->temp().edit(*r.pj, 0, [&] { r.pj->mixMovers[0].depth = -900; });
        r.to(17);
        r.ui->keyUp(Key::StepK);
        r.to(20);
        r.stop();
        r.sv.now += 5000;
        r.go(400);
        ok(same(*r.pj, *was), "TEMP held over the change leaves nothing on the player's movers for the mix");
    }
    {   // own, 2, own, 2
        KitRig r;
        *was = *r.pj;
        r.pj->rowLoop = 1;
        r.pj->row[2].kit = 0;
        r.pj->row[3].kit = 2;
        r.play(0);
        r.to(16);
        ok(r.plays(2), "(on)");
        r.to(32);
        ok(!r.tp.songKit.on && same(*r.pj, *was), "a slot that names none has the player's own again");
        r.to(48);
        ok(r.plays(2), "and the same kit can come back after it");
        r.to(64);
        ok(!r.tp.songKit.on, "round again, the first slot has the player's own");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.pj->row[1].times = 3;
        r.play(0);
        r.tp.songKit.ready = 0;
        for (int b = 0; b < 400000 && r.tp.gstep < 20; ++b) r.seq->process(32, r.sv.now);
        ok(!r.tp.songKit.on && same(*r.pj, *was), "a kit that is not staged in time is not half there");
        r.to(32);
        ok(r.plays(2), "it lands on the next bar line");
        r.stop();
        r.pj->row[1].kit = 250;
        r.play(1);
        r.to(20);
        ok(!r.tp.songKit.on, "a kit this build has not: the sounds go on");
    }
    {   // a kit on the card: the song holds its name
        KitRig r;
        *was = *r.pj;
        r.sv.withKits();
        Kit attic;
        kitOf(*r.pj, "ATTIC", attic);
        for (int l = 0; l < 3; ++l) attic.sounds[l].engine = core::unit::Drum;
        attic.sounds[0].colour[col::LEVEL] = -12;
        *r.sv.kitBank.next() = attic;
        r.sv.kitBank.add();
        const auto attics = [&] {
            return r.pj->sounds[0].engine == core::unit::Drum && r.pj->sounds[0].colour[col::LEVEL] == -12;
        };
        ok(rowKitSet(*r.pj, 1, "ATTIC") && rowKitSet(*r.pj, 2, "ATTIC") && r.pj->row[1].kit == kSlotKitNamed &&
               r.pj->row[2].kit == kSlotKitNamed,
           "two slots on one kit of the card's hold one name");
        ok(rowKitSet(*r.pj, 3, "GONE") && r.pj->row[3].kit == kSlotKitNamed + 1, "another kit, another name");
        {
            MemSink sink;
            const std::unique_ptr<Project> back(new Project), scratch(new Project);
            ok(writeProject(*r.pj, sink), "(saved)");
            MemSource src(sink.bytes);
            ok(readProject(src, *scratch, *back) && !memcmp(back->row, r.pj->row, sizeof back->row) &&
                   !memcmp(back->rowKits, r.pj->rowKits, sizeof back->rowKits),
               "save and load keep each slot's kit and its name");
            MemSink plain;
            *scratch = *r.pj;
            for (RowSlot& sl : scratch->row) sl.kit = 0;
            sanitize(*scratch);
            ok(writeProject(*scratch, plain) && plain.bytes.size() + sizeof r.pj->rowKits < sink.bytes.size() &&
                   !scratch->rowKits[0][0],
               "a song that names none has no names in its file, nor in memory");
        }
        r.play(0);
        r.to(16);
        ok(r.tp.songKit.on == kSlotKitNamed && attics() && r.pj->sounds[2].midiNote == 47,
           "the card's kit sounds from the slot's first step, the lane's MIDI note kept");
        r.to(48);
        ok(!r.tp.songKit.on && same(*r.pj, *was) && (r.tp.songKit.missing & 2),
           "a kit the card has not: the slot plays the player's own sounds");
        r.stop();
        ok(same(*r.pj, *was), "(STOP: home)");
        Kit gone = attic;
        strcpy(gone.name, "GONE");
        gone.sounds[0].colour[col::LEVEL] = -7;
        *r.sv.kitBank.next() = gone;
        r.sv.kitBank.add();
        r.play(3);
        r.to(4);
        ok(r.tp.songKit.on == kSlotKitNamed + 1 && r.pj->sounds[0].colour[col::LEVEL] == -7 &&
               !(r.tp.songKit.missing & 2),
           "on a card that has it, it plays");
        r.stop();
        // the same place in the list, another kit
        strcpy(r.pj->rowKits[0], "GONE");
        r.play(1);
        r.to(4);
        ok(r.pj->sounds[0].colour[col::LEVEL] == -7, "a kit staged for another song's name is not this song's");
        r.stop();
        strcpy(r.pj->rowKits[0], "ATTIC");
        for (int i = 0; i < cap::kRowKits - 2; ++i) rowSlotInsert(*r.pj, r.pj->rowLen, 0);
        bool all = true;
        for (int i = 2; i < cap::kRowKits; ++i) all = all && rowKitSet(*r.pj, 2 + i, ("K" + std::to_string(i)).c_str());
        ok(all && !rowKitSet(*r.pj, 0, "ONE MORE") && r.pj->row[0].kit == 0,
           "a song names as many as the list holds, and no more");
        ok(rowKitSet(*r.pj, 3, "ONE MORE") && r.pj->row[3].kit == kSlotKitNamed + 1 &&
               !strcmp(r.pj->rowKits[1], "ONE MORE"),
           "a slot that changes its kit gives its place in the list");
        ok(!rowKitSet(*r.pj, 0, "TWO MORE", (uint8_t)(kSlotKitNamed + 1)) || r.pj->row[0].kit != kSlotKitNamed + 1,
           "never the place of the kit that sounds");
        {
            app::Project& pj = *r.pj;
            const int last = pj.rowLen - 1, name = pj.row[last].kit - kSlotKitNamed;
            pj.row[0].kit = pj.row[last].kit;
            rowSlotRemove(pj, last);
            const bool kept = pj.rowKits[name][0] != 0;
            rowSlotRemove(pj, 0);
            ok(name >= 0 && kept && !pj.rowKits[name][0], "a kit's name goes with the last slot that plays on it");
        }
    }
    {   // on the board the kit's samples are read first (feeds)
        KitRig r;
        *was = *r.pj;
        r.sv.withKits();
        Kit attic;
        kitOf(*r.pj, "ATTIC", attic);
        attic.sounds[0].colour[col::LEVEL] = -12;
        *r.sv.kitBank.next() = attic;
        r.sv.kitBank.add();
        rowKitSet(*r.pj, 1, "ATTIC");
        r.pj->row[1].times = 3;
        r.pj->row[2].kit = 0;
        r.pj->row[3].kit = 0;
        r.tp.songKit.feeds = true;
        r.play(0);
        r.to(20);
        ok(!r.tp.songKit.on && same(*r.pj, *was) && r.tp.songKit.asks != r.tp.songKit.fed,
           "a kit whose samples are still being read waits, and what sounds is whole");
        r.tp.songKit.fed = r.tp.songKit.asks;
        r.to(32);
        ok(r.tp.songKit.on == kSlotKitNamed && r.pj->sounds[0].colour[col::LEVEL] == -12,
           "read, it lands on the next bar line");
    }
    for (int how = 0; how < 3; ++how) {   // read in time, called off, and stopped before it was read
        KitRig r;
        r.tp.songKit.feeds = true;
        Kit k;
        kitOf(*r.pj, "HAND", k);
        for (Sound& s : k.sounds) s.engine = core::unit::Prism;
        k.sounds[0].colour[col::LEVEL] = -12;
        r.key(Key::Play);
        r.to(4);
        *was = *r.pj;
        ok(postKitSwap(*r.pj, r.tp, r.sv, k) == KitPost::Posted && !r.tp.kit.unread,
           "a kit with no sample has nothing to wait for");
        core::Landing off;
        ok(callOff(r.tp, off) && !kitPending(r.tp.kit), "(called off)");
        k.sounds[1].engine = core::unit::Sampler;
        ok(postKitSwap(*r.pj, r.tp, r.sv, k) == KitPost::Posted && r.tp.kit.unread, "a kit with a sample waits for it");
        r.to(36);
        ok(kitPending(r.tp.kit) && same(*r.pj, *was), "its bar line passes, and what sounds is whole");
        if (how == 0) {
            r.tp.kit.unread = false;
            r.to(47);
            ok(kitPending(r.tp.kit), "read, it waits for the next bar line");
            r.to(50);
        } else if (how == 1) {
            ok(callOff(r.tp, off) && !kitPending(r.tp.kit), "UNDO calls it off while it waits");
            r.to(68);
            ok(same(*r.pj, *was), "and it never comes");
            continue;
        } else r.stop();
        ok(!kitPending(r.tp.kit) && r.pj->sounds[0].colour[col::LEVEL] == -12,
           how ? "STOP leaves no kit waiting" : "it lands there");
    }
    {
        KitRig r;
        const uint16_t water = cardId("D07");
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, water});
        r.go(4);
        *was = *r.pj;
        r.play(0);
        r.to(17);
        r.stop();
        ok(same(*r.pj, *was) && r.tp.cards.idAt(CardSlot::What) == water,
           "a card down through it all is over the same sounds after");
        r.play(0);
        r.to(17);
        r.tp.landings.push({LandKind::CardLift, core::LandGrid::Step, (uint8_t)CardSlot::What, 0, 0});
        r.to(19);
        r.stop();
        KitRig clean;
        ok(same(*r.pj, *clean.pj), "lifted while the song's kit is on, it is off the player's sounds as well");
    }
    {
        KitRig r;
        const auto pedal = [&](int v) {
            r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)v});
            r.ui->midiKnobs();
            r.go(4);
        };
        r.key(Key::Mixer);
        r.ui->keyDown(Key::StepK);
        for (int e = 0; e < 4; ++e) r.ui->turn(e, -9);
        r.ui->keyUp(Key::StepK);
        r.go(4);
        r.ui->undoing().start();
        *was = *r.pj;
        pedal(64);
        ok(r.ui->tempHeld() && !same(*r.pj, *was), "(the pedal is down)");
        const int undos = r.ui->undoing().undos();
        r.play(0);
        r.to(5);
        pedal(90);
        r.to(17);
        ok(r.tp.songKit.on == 2, "(the song's kit is on)");
        copyClean(*r.pj, r.tp, r.sv, *copy);
        ok(same(*copy, *was), "a save has the player's own sounds, at home");
        pedal(30);
        r.to(35);
        pedal(100);
        r.to(50);
        pedal(70);
        r.stop();
        r.sv.now += 5000;
        r.go(400);
        ok(r.ui->undoing().undos() == undos, "neither the kits nor the pedal left a gesture");
        r.ui->keyDown(Key::Mute);
        r.ui->layerDown(4);
        r.ui->layerUp(4);
        r.ui->keyUp(Key::Mute);
        r.go(400);
        ok(r.pj->sounds[4].mute != was->sounds[4].mute, "(a mute)");
        r.undo();
        pedal(0);
        ok(same(*r.pj, *was), "the pedal at rest: the song as it was");
    }
    {
        KitRig r;
        const auto pedal = [&](int v) {
            r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)v});
            r.ui->midiKnobs();
            r.go(4);
        };
        r.ui->keyDown(Key::StepK);
        r.ui->temp().edit(*r.pj, 0, [&] {
            for (int k = 1; k < 4; ++k)
                r.pj->fx.reverb[kFxModel + k] += r.pj->fx.reverb[kFxModel + k] > 50 ? -9 - k : 9 + k;
        });
        r.ui->keyUp(Key::StepK);
        r.go(4);
        for (Mover& m : r.pj->mixMovers) m = Mover{};
        pedal(127);
        *was = *r.pj;   // the three, all the way
        pedal(64);
        const uint32_t kinds = tempKinds(*r.pj);
        r.ui->keyDown(Key::Shift);
        r.key(Key::Amp);
        r.ui->keyUp(Key::Shift);
        r.go(11);
        r.ui->turn(0, 20);
        ok(r.ui->mode() == Mode::Movers && r.ui->tempHeld() && tempKinds(*r.pj) != kinds,
           "(the hand gives the mix its first mover)");
        pedal(127);
        ok(!memcmp(&r.pj->fx, &was->fx, sizeof was->fx),
           "a mover made with the pedal down takes no knob from the pedal");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.play(0);
        r.to(2);
        r.ui->keyDown(Key::StepK);
        r.ui->temp().edit(*r.pj, 0, [&] { r.pj->sounds[0].colour[col::LEVEL] = -90; });
        r.to(17);
        ok(r.plays(2), "(TEMP held)");
        r.ui->keyUp(Key::StepK);
        r.to(20);
        r.stop();
        ok(same(*r.pj, *was), "TEMP held over the change leaves nothing on the player's sounds");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.play(0);
        r.to(17);
        ok(r.tp.songKit.on == 2, "(the song's kit is on)");
        r.key(Key::File);
        for (int i = 0; i < 80 && r.ui->slot() != kDemoRow; ++i) r.ui->turn(4, r.ui->slot() < kDemoRow ? 1 : -1);
        for (int i = 0; i < 2; ++i) {
            r.sv.now += 500;
            r.key(Key::Ok);
        }
        r.go(200);
        ok(!same(*r.pj, *was) && !r.tp.songKit.on, "(another song)");
        for (int i = 0; i < 3 && strcmp(r.pj->name, was->name); ++i) r.undo();
        ok(same(*r.pj, *was), "UNDO of a load under a slot's kit: the player's own sounds are back");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.turn(0, -50);
        r.play(0);
        r.to(17);
        const int kits = r.level(0);
        r.turn(0, kits - 20);
        r.undo();
        ok(r.level(0) == kits, "a turn on the song's kit is undone on it");
        r.undo();
        ok(r.level(0) == kits && r.plays(2) && r.home->sounds[0].colour[col::LEVEL] == -30,
           "a turn made before is undone on the player's own sounds, unheard");
        r.sv.now += 5000;
        r.ui->keyDown(Key::Shift);
        r.key(Key::SongK);
        r.ui->keyUp(Key::Shift);
        r.go(200);
        ok(r.level(0) == kits && r.home->sounds[0].colour[col::LEVEL] == -50, "and done again there");
        r.turn(0, kits - 40);
        r.stop();
        ok(r.level(0) == -50, "(STOP)");
        r.undo();
        ok(r.level(0) == -30 && same(*r.pj, *was), "after STOP, UNDO passes over what was turned on the song's kit");
    }
    {
        KitRig r;
        r.sv.now += 5000;
        r.ui->undoing().begin(r.sv.now);
        r.ui->undoing().wide();
        r.pj->sounds[0].colour[col::LEVEL] = -50;
        for (int g : {1, 9}) r.pj->grounds[g].bpm = 90;
        r.go(200);
        r.play(1);
        r.to(2);
        r.undo();
        ok(!r.pj->grounds[1].bpm && !r.pj->grounds[9].bpm && r.home->sounds[0].colour[col::LEVEL] == -30 && r.plays(2),
           "UNDO brings back all of it");
        r.sv.now += 5000;
        r.ui->keyDown(Key::Shift);
        r.key(Key::SongK);
        r.ui->keyUp(Key::Shift);
        r.go(200);
        ok(r.pj->grounds[1].bpm == 90 && r.pj->grounds[9].bpm == 90 && r.home->sounds[0].colour[col::LEVEL] == -50 &&
               r.plays(2),
           "and does all of it again");
        r.undo();
        ok(!r.pj->grounds[1].bpm && !r.pj->grounds[9].bpm && r.home->sounds[0].colour[col::LEVEL] == -30 && r.plays(2),
           "and back once more");
        r.stop();
        ok(r.level(0) == -30, "(the player's own at STOP)");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.play(0);
        r.to(17);
        r.sv.now += 5000;
        r.ui->undoing().lands("Deep Water");
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")});
        r.to(20);
        r.stop();
        r.go(200);
        ok(r.tp.cards.any() && !same(*r.pj, *was), "(the card stays down after STOP, over the player's own)");
        r.undo();
        ok(!r.tp.cards.any() && same(*r.pj, *was), "UNDO takes the card and all it added");
    }
    {
        KitRig r;
        *was = *r.pj;
        r.play(0);
        r.to(10);
        r.ui->undoing().lands("Deep Water");
        r.tp.landings.push({LandKind::CardLand, core::LandGrid::Bar, 0, 0, cardId("D07")});
        r.to(20);
        ok(r.tp.cards.any() && r.tp.songKit.on, "(both landed)");
        r.undo();
        ok(!r.tp.cards.any() && r.plays(2), "UNDO takes the card, and the kit is as it is");
        r.stop();
        ok(same(*r.pj, *was), "and the player's sounds have nothing of it");
    }
    // Edits of all kinds on the player's own sounds, then UNDO and REDO at random with the song's kit on: the kit is
    // never touched, and the song is each time what it was after that many edits. With a card on the table too.
    int turned = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed) {
        uint32_t x = seed * 2654435761u;
        const auto rnd = [&](int n) {
            x = x * 1664525u + 1013904223u;
            return (int)((x >> 8) % (uint32_t)n);
        };
        const std::string who = "seed " + std::to_string(seed);
        KitRig r;
        const auto clean = [&](std::vector<Project>& to) {
            copyClean(*r.pj, r.tp, r.sv, *copy);
            to.resize((size_t)r.ui->undoing().undos());   // an edit that changes nothing is no gesture
            to.push_back(*copy);
        };
        std::vector<Project> after;
        clean(after);
        for (int e = 0; e < 6; ++e) {
            r.sv.now += 5000;
            r.ui->undoing().begin(r.sv.now);
            r.ui->undoing().wide();
            for (int k = 0, n = 1 + rnd(5); k < n; ++k) {
                Sound& so = r.pj->sounds[rnd(cap::kLanes)];
                const int v = 1 + e * 5 + k;
                switch (rnd(7)) {
                    case 0: so.colour[col::LEVEL] = (int16_t)-v; break;
                    case 1: so.params[rnd(cap::kSoundParams)] = (int16_t)v; break;
                    case 2: so.mute = !so.mute; break;
                    case 3: so.movers[rnd(cap::kMovers)].rate = (int16_t)v; break;
                    case 4: r.pj->fx.comp[0] = (int16_t)v; break;
                    case 5: r.pj->mixMovers[rnd(cap::kMovers)].rate = (int16_t)v; break;
                    default: {
                        Kit other;
                        if (factoryKitInto(rnd(kFactoryKitCount), other)) applyKit(*r.pj, other);
                    }
                }
                r.pj->grounds[rnd(4)].bpm = (uint16_t)(90 + v);
            }
            r.go(200);
            clean(after);
        }
        r.play(1);
        r.to(2);
        if (seed % 3 == 0) {
            r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")});
            r.to(6);
            r.go(200);
        }
        const int edits = (int)after.size() - 1;
        for (int k = 0; k < 16; ++k) {
            r.sv.now += 5000;
            const int at = r.ui->undoing().undos();
            const bool again = r.ui->undoing().redos() && (!at || rnd(2));
            if (!again && !at) continue;
            if (again) r.ui->keyDown(Key::Shift);
            r.key(Key::SongK);
            r.ui->keyUp(Key::Shift);
            r.go(20);
            const int now = r.ui->undoing().undos();
            turned += now == at + (again ? 1 : -1);   // not all: an older one asks first
            ok(r.tp.songKit.on == 2, who + ": the song's kit stays on");
            if (r.tp.cards.any() || now > edits) continue;
            copyClean(*r.pj, r.tp, r.sv, *copy);
            ok(same(*copy, after[(size_t)now]), who + ": as after " + std::to_string(now) + " edits");
            ok(r.plays(2), who + ": the kit is untouched");
        }
        const int now = r.ui->undoing().undos();
        r.stop();
        if (now <= edits && !r.tp.cards.any()) ok(same(*r.pj, after[(size_t)now]), who + ": and so it is after STOP");
    }
    // The same with cards that add to the sounds, put down and changed between the edits, values at their ends
    // included, and one more put down over the kit. Each time the player's own sounds with what the cards add are as
    // they were.
    std::vector<uint16_t> adds;
    for (const CardDef& d : kDeck)
        for (int i = 0; i < d.nFx; ++i)
            if ((d.fx(i).what == CardDo::Offset || d.fx(i).what == CardDo::Duck) && !d.life && !d.fx(i).ramp &&
                (adds.empty() || adds.back() != d.id))
                adds.push_back(d.id);
    ok(adds.size() >= 8, "(cards that add to the sounds)");
    int walked = 0, under = 0;
    for (uint32_t seed = 1; seed <= 60; ++seed) {
        uint32_t x = seed * 2654435761u;
        const auto rnd = [&](int n) {
            x = x * 1664525u + 1013904223u;
            return (int)((x >> 8) % (uint32_t)n);
        };
        const std::string who = "cards, seed " + std::to_string(seed);
        KitRig r;
        const std::unique_ptr<CardTable> table(new CardTable);
        const auto put = [&] {
            r.ui->undoing().lands("a card");
            r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, adds[(size_t)rnd((int)adds.size())]});
            r.go(200);
        };
        std::vector<Project> after;
        const auto keep = [&] {
            after.resize((size_t)r.ui->undoing().undos());
            after.push_back(*r.pj);
        };
        keep();
        for (int e = 0; e < 7; ++e) {
            r.sv.now += 5000;
            if (rnd(2)) put();
            else {
                r.ui->undoing().begin(r.sv.now);
                r.ui->undoing().wide();
                r.tp.cards.unbase(*r.pj);
                for (int k = 1 + rnd(6); k > 0; --k) {
                    const int i = rnd(engines::colour::kParams);
                    const core::ParamDef& p = engines::colour::kParamDefs[i];
                    const int v[] = {p.lo, p.hi, p.lo + rnd(p.hi - p.lo + 1)};
                    r.pj->sounds[rnd(cap::kLanes)].colour[i] = (int16_t)v[rnd(3)];
                }
                if (rnd(2)) r.pj->fx.comp[kFxDuckDepth] = (int16_t)rnd(100);
                r.tp.cards.rebase(*r.pj);
                r.go(200);
            }
            keep();
        }
        r.play(1);
        r.to(2);
        const bool over = seed % 3 == 0;
        if (over) put();
        under += over;
        const int edits = (int)after.size() - 1;
        for (int k = 0; k < 24; ++k) {
            r.sv.now += 5000;
            const int at = r.ui->undoing().undos();
            const bool again = r.ui->undoing().redos() && (!at || rnd(2));
            if (!again && !at) continue;
            if (again) r.ui->keyDown(Key::Shift);
            r.key(Key::SongK);
            r.ui->keyUp(Key::Shift);
            r.go(20);
            ok(r.tp.songKit.on == 2, who + ": the song's kit stays on");
            ok(same(r.ui->undoing().before(), *r.pj), who + ": UNDO knows the song as it is");
            const int now = r.ui->undoing().undos();
            if (now > edits || (over && now == edits)) continue;
            ++walked;
            *copy = *r.pj;
            *table = r.tp.cards;
            table->unbase(*copy);
            Kit kit;
            takeKitPart(*copy, kit);
            const Kit* slots = factoryKitInto(kFactoryKitCount ? r.tp.songKit.on - 1 : 0, kit) ? &kit : nullptr;
            bool bare = slots != nullptr;
            for (int l = 0; bare && l < cap::kLanes; ++l)
                bare = !kitHas(kit, l) ||
                    !memcmp(copy->sounds[l].colour, kit.sounds[l].colour, sizeof kit.sounds[l].colour);
            ok(bare, who + ": less the cards, the kit that sounds is the slot's");
            putKitPart(*copy, *r.home);
            table->rebase(*copy);
            ok(same(*copy, after[(size_t)now]), who + ": the player's own as after " + std::to_string(now) + " edits");
        }
        r.stop();
    }
    ok(walked > 500 && under > 10, "(so many looks)");
    // The kit lands inside each audio hold between a gesture on the player's own sounds and UNDO's last look at it,
    // with a card on the value: UNDO and REDO bring the player's own back.
    {
        static KitRig* rig = nullptr;
        static int left = 0;
        static const auto onHold = [](bool on) {
            if (!on || !rig || --left) return;
            KitRig& r = *rig;
            rig = nullptr;
            --r.sv.held;
            for (int b = 0; b < 40000 && !r.tp.songKit.on; ++b) r.seq->process(32, r.sv.now);
            ++r.sv.held;
        };
        constexpr int kLane = 1, kAt = col::LEVEL + 1;
        const core::ParamDef& p = col::kParamDefs[kAt];
        const char* const kinds[] = {"a turn to the end", "a turn off the end", "a card lands", "a card lifts"};
        int landed = 0;
        for (int kind = 0; kind < 4; ++kind)
            for (int at = 1; at < 400; ++at) {
                const std::string who =
                    std::string(kinds[kind]) + ", the kit lands in hold " + std::to_string(at) + ": ";
                KitRig r;
                MintedCard& m = r.pj->minted[0];
                m = MintedCard();
                m.id = kMintBase + 1;
                m.nFx = 1;
                snprintf(m.name, sizeof m.name, "MINE");
                m.fx[0].what = (uint8_t)CardDo::Offset;
                m.fx[0].target = (uint8_t)CardTarget::Lane;
                m.fx[0].arg = kLane;
                m.fx[0].index = kAt;
                m.fx[0].by = (int16_t)((p.hi - p.lo) / 2);
                r.pj->sounds[kLane].colour[kAt] = (int16_t)(kind == 1 ? p.hi : p.lo);
                r.go(200);
                r.ui->undoing().start();
                const auto land = [&](LandKind what) {
                    r.ui->undoing().lands("a card");
                    r.tp.landings.push({what, core::LandGrid::Step, 0, 0, m.id});
                };
                if (kind != 2) {
                    land(LandKind::CardLand);
                    r.go(200);
                }
                const auto own = [&](Project& to) {
                    to = *r.pj;
                    const std::unique_ptr<CardTable> t(new CardTable(r.tp.cards));
                    t->unbase(to);
                    if (r.tp.songKit.on) putKitPart(to, *r.home);
                };
                own(*was);
                const uint16_t card = r.tp.cards.idAt((CardSlot)0);
                r.play(0);
                r.to(14);
                r.sv.now += 5000;
                r.sv.onHold = onHold;
                left = at;
                rig = &r;
                if (kind < 2) {
                    r.ui->undoing().begin(r.sv.now);
                    r.tp.cards.unbase(*r.pj);
                    r.pj->sounds[kLane].colour[kAt] = (int16_t)(kind == 1 ? p.lo : p.hi);
                    r.tp.cards.rebase(*r.pj);
                    r.ui->undoing().name("LEVEL");
                } else land(kind == 2 ? LandKind::CardLand : LandKind::CardLift);
                r.go(200);
                const bool in = !rig;
                rig = nullptr;
                r.sv.onHold = nullptr;
                if (!in) break;
                ++landed;
                r.to(20);
                own(*copy);
                const uint16_t then = r.tp.cards.idAt((CardSlot)0);
                r.undo();
                const std::unique_ptr<Project> now(new Project);
                own(*now);
                ok(same(*now, *was) && r.tp.cards.idAt((CardSlot)0) == card, who + "UNDO");
                r.sv.now += 5000;
                r.ui->keyDown(Key::Shift);
                r.key(Key::SongK);
                r.ui->keyUp(Key::Shift);
                r.go(200);
                own(*now);
                ok(same(*now, *copy) && r.tp.cards.idAt((CardSlot)0) == then, who + "REDO");
                r.sv.now += 5000;
                r.stop();
            }
        ok(landed > 20, "(so many holds: " + std::to_string(landed) + ")");
    }
    // A run of turns goes on before the panel has seen the kit go, or after the cards moved: the turn is a step.
    for (const bool goes : {true, false}) {
        KitRig r;
        const std::string who = goes ? "a run goes on as the kit goes: " : "a run goes on after the cards moved: ";
        r.go(200);
        *was = *r.pj;
        const uint32_t run = Undo::kRunKnob | 1;
        if (goes) {
            r.play(1);
            r.to(4);
            ok(r.tp.songKit.on == 2, who + "(the kit is on)");
            r.ui->undoing().begin(r.sv.now, run, Undo::kNoEnd);
            r.go(200);
            r.tp.playing = 0;   // no key: that would end the run
            for (int b = 0; b < 400 && r.tp.songKit.on; ++b) {
                r.seq->process(32, r.sv.now);
                r.seq->rings(false);
            }
            ok(!r.tp.songKit.on, who + "(and gone)");
        } else {
            r.ui->undoing().begin(r.sv.now, run, Undo::kNoEnd);
            r.go(200);
            r.tp.cards.changed();
            r.go(200);
        }
        const int undos = r.ui->undoing().undos();
        r.ui->undoing().begin(r.sv.now, run, Undo::kNoEnd);
        r.pj->sounds[0].colour[col::LEVEL] = -50;
        r.ui->undoing().name("LEVEL");
        r.go(200);
        ok(r.ui->undoing().undos() == undos + 1, who + "one step");
        r.undo();
        ok(same(*r.pj, *was), who + "UNDO takes it back");
    }
    // The kit goes when only a part of a take has been looked at: the song stops, the next slot has another kit, or
    // that and a card on the same line. The take is one step still, and UNDO leaves no half of it.
    {
        const char* const kinds[] = {"the song stops", "the next slot has another kit", "and a card lands with it"};
        int within = 0;
        for (int kind = 0; kind < 3; ++kind)
            for (int passes = 0; passes < 24; ++passes) {
                const std::string who =
                    std::string("a take, ") + std::to_string(passes) + " passes, " + kinds[kind] + ": ";
                KitRig r;
                r.go(200);
                r.play(2);
                r.to(12);
                r.go(200);
                Ground& g = r.pj->grounds[2];
                *was = *r.pj;
                Undo& undo = r.ui->undoing();
                const int undos = undo.undos();
                const uint8_t kit = r.tp.songKit.on;
                if (kind == 2) {
                    undo.lands("a card");
                    r.tp.landings.push({LandKind::CardLand, core::LandGrid::Bar, 0, 0, kDeck[0].id});
                }
                r.sv.now += 5000;
                undo.begin(r.sv.now);
                for (int l = 5; l < 8; ++l)
                    for (int i = 0; i < cap::kStepsPerBar; ++i) {
                        laneEd(*r.pj, 2, l).st[i].ov = 1;
                        setLock(g, stepPos(l, i), kLockColour + col::LEVEL, (int16_t)(-20 - i));
                    }
                undo.name("TAKE");
                for (int n = 0; n < passes; ++n) r.ui->tick();
                if (kind == 0) r.tp.playing = 0;   // no key: that would look at all of it
                const uint32_t moved = r.tp.songKit.moved;
                for (int b = 0; b < 40000 && r.tp.songKit.moved == moved; ++b) {
                    r.seq->process(32, r.sv.now);
                    r.seq->rings(false);
                }
                ok(kit && r.tp.songKit.moved != moved && r.tp.songKit.on != kit, who + "(the kit is gone)");
                within += undo.undos() > undos && memcmp(undo.before().grounds[2].locks, g.locks, sizeof g.locks);
                r.go(200);
                *copy = *r.pj;
                ok(undo.undos() == undos + 1, who + "one step, not " + std::to_string(undo.undos() - undos));
                r.undo();
                const auto isAs = [&](const Project& p) {
                    const Ground &a = r.pj->grounds[2], &b = p.grounds[2];
                    return a.nLocks == b.nLocks && !memcmp(a.steps, b.steps, sizeof a.steps) &&
                        !memcmp(a.locks, b.locks, sizeof a.locks);
                };
                ok(isAs(*was), who + "UNDO takes all of it back");
                r.sv.now += 5000;
                r.ui->keyDown(Key::Shift);
                r.key(Key::SongK);
                r.ui->keyUp(Key::Shift);
                r.go(200);
                ok(isAs(*copy), who + "REDO brings all of it");
            }
        ok(within > 2, "(the kit went inside so many looks: " + std::to_string(within) + ")");
    }
    // A card that moves COLOUR lifts by itself while the song's kit is on, after a gesture on the player's own sounds.
    int lives = 0;
    for (const CardDef& d : kDeck) {
        bool moves = false;
        for (int i = 0; i < d.nFx; ++i) moves = moves || d.fx(i).what == CardDo::Offset;
        if (!d.life || !moves) continue;
        ++lives;
        for (const bool playing : {false, true}) {
            KitRig r;
            const std::string at = std::string(d.name) + (playing ? ", as it plays: " : ", stopped: ");
            r.go(200);
            *was = *r.pj;
            r.ui->undoing().lands(d.name);
            r.tp.landings.push({LandKind::CardLand, core::LandGrid::Step, 0, 0, d.id});
            r.go(200);
            const std::unique_ptr<Project> down(new Project(*r.pj)), end(new Project);
            r.turn(0, -50);
            r.play(1);
            r.to(d.life * cap::kStepsPerBar + 4);
            ok(!r.tp.cards.any() && r.tp.songKit.on, at + "(its LIFE is over, and the song's kit is on)");
            if (!playing) r.stop();
            copyClean(*r.pj, r.tp, r.sv, *end);
            const auto redo = [&] {
                r.sv.now += 5000;
                r.ui->keyDown(Key::Shift);
                r.key(Key::SongK);
                r.ui->keyUp(Key::Shift);
                r.go(200);
            };
            const auto own = [&](const Project& as) {   // the player's own sounds, with what the cards on the table add
                *copy = *r.pj;
                if (!r.tp.songKit.on) return same(*copy, as);
                r.tp.cards.unbase(*copy);
                putKitPart(*copy, *r.home);
                r.tp.cards.rebase(*copy);
                return same(*copy, as);
            };
            ok(own(*end), at + "(the song at its end)");
            r.undo();
            ok(r.tp.cards.any() && own(*down), at + "UNDO of the turn has the card back, with all it adds");
            r.undo();
            ok(!r.tp.cards.any() && own(*was), at + "UNDO of the card has every value as before it");
            redo();
            ok(r.tp.cards.any() && own(*down), at + "REDO puts it down");
            redo();
            ok(!r.tp.cards.any() && own(*end), at + "REDO to the end has every value as it was");
        }
    }
    ok(lives > 0, "(cards that move COLOUR and lift themselves)");
}

// A Ground's own tempo reached over its first bars (app/Model.h TempoSlide).
static void testTempoSlide() {
    Rig r;
    Project& pj = *r.pj;
    pj.bpm = 120;
    pj.grounds[0].bars = 1;
    pj.grounds[1].bars = 2;
    pj.grounds[2].bars = 1;
    pj.grounds[1].bpm = 140;
    pj.grounds[2].bpm = 90;
    for (int g = 0; g < 3; ++g) rowSlotInsert(pj, g, g);
    sanitize(pj);
    // the tempo of every step, as the export has it
    const auto written = [&] {
        std::vector<int> v;
        rowTempos(pj, pj.rowLen, [&](int bpm, uint32_t n) { v.insert(v.end(), n, bpm); });
        return v;
    };
    ok(written()[16] == 140 && written()[48] == 90, "no slide: each Ground's own at once");
    const double jump = rowSamples(pj, 44100.0);
    pj.grounds[1].rampBars = 1;
    pj.grounds[2].rampBars = 2;   // longer than its slot: the song ends on the way
    const std::vector<int> w = written();
    ok(w.size() == 64 && w[15] == 120 && w[16] == 120 && w[24] == 130 && w[32] == 140 && w[47] == 140,
       "up over a bar, and there");
    ok(w[48] == 140 && w[56] == 127 && w[63] < 120 && w[63] > 90, "down over two, half of the way in one");
    const double long_ = rowSamples(pj, 44100.0);
    ok(long_ != jump, "an export is as long as the song with its slides");

    std::vector<int> heard;
    const auto listen = [&](int blocks) {
        heard.clear();
        int n = 0, step = -1;
        while (r.tp.playing && n < blocks) {
            const int bpm = r.seq->bpm();
            r.run(1);
            ++n;
            if (r.tp.gstep != step && r.tp.playing) {
                step = r.tp.gstep;
                heard.push_back(step ? bpm : r.seq->bpm());
            }
        }
        return n;
    };
    const auto play = [&](int from, int song) {
        r.tp.startRow = (int8_t)from;
        r.tp.songPlaying = (uint8_t)song;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.tp.playing = 1;
        r.tp.playGen = r.tp.playGen + 1;
    };
    const auto stop = [&] {
        r.tp.playing = 0;
        r.run(1);
    };
    play(0, 1);
    const int blocks = listen(100000);
    ok(fabs(blocks * 32.0 - long_) <= 64.0, "played, it lasts as long as it says");
    ok(heard == w, "every step at the tempo of its place");
    r.run(1);
    ok(!r.tp.slideBpm, "and nothing of the slide is left");
    play(1, 1);
    listen(3000);
    ok(heard.size() > 8 &&
           std::vector<int>(w.begin() + 16, w.begin() + 24) == std::vector<int>(heard.begin(), heard.begin() + 8),
       "started at a slot, it slides as if the song had played up to there");
    stop();
    pj.rowLoop = 1;
    pj.grounds[0].bpm = 100;
    pj.grounds[0].rampBars = 1;
    play(2, 1);
    listen(9000);
    ok(heard.size() > 32 && heard[15] == w[63] && heard[16] == w[63] && heard[24] == (w[63] + 100) / 2 &&
           heard[32] != 90,
       "round again, the first Ground slides from what was heard last");
    stop();
    pj.rowLoop = 0;
    pj.grounds[0].bpm = kFollowBpm;

    pj.row[1].ground = 0;
    pj.row[1].times = 1;
    pj.grounds[0].bpm = 100;
    pj.grounds[0].rampBars = 8;
    ok(written()[0] == 100 && written()[20] == 100,
       "the first Ground has nothing to slide from, and once more it stays");
    pj.row[1].ground = 1;

    r.tp.pat = 0;
    pj.grounds[0].bpm = kFollowBpm;
    pj.grounds[0].rampBars = 0;
    play(0, 0);
    r.tp.nextPat = 1;
    listen(6000);
    ok(heard.size() > 32 &&
           std::vector<int>(heard.begin(), heard.begin() + 33) == std::vector<int>(w.begin(), w.begin() + 33),
       "a Ground queued by hand slides in the same");
    stop();
    r.tp.pat = 1;
    play(0, 0);
    r.run(8);
    ok(r.seq->bpm() == 140, "PLAY on it: its own at once");
    stop();

    struct Sink : ByteSink {
        std::vector<uint8_t> b;
        bool write(const void* p, size_t n) override {
            b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n);
            return true;
        }
    } o;
    ok(writeSongMidi(pj, kRowSong, r.lib.get(), o), "a MIDI file of it");
    int tempi = 0, runs = 0, was = 0;
    for (size_t i = 0; i + 5 < o.b.size(); ++i) tempi += o.b[i] == 0xFF && o.b[i + 1] == 0x51 && o.b[i + 2] == 3;
    for (int bpm : w) {
        runs += bpm != was;
        was = bpm;
    }
    ok(tempi == runs && runs > 14, "with a tempo wherever it moves");
}

// STARTER and ROUND show what they would deal (RowMode::wouldBe).
static void testWouldBe() {
    Rig r;
    makeDemo(*r.pj);
    r.ui->tick();
    const std::unique_ptr<Project> was(new Project(*r.pj)), would(new Project);
    int ground = 5;
    r.shiftKey(Key::Lane);
    ok(!r.ui->rowWouldBe(&ground), "nothing is shown until a knob is turned");
    r.ui->turn(7, 6);
    ok(r.ui->rowWouldBe(&ground) && ground == -1 && !r.pj->rowLen &&
           !memcmp((const void*)r.pj.get(), (const void*)was.get(), sizeof(Project)),
       "ROUND shows a song and changes none");
    *would = *r.ui->rowWouldBe(&ground);
    r.key(Key::Ok);
    ok(r.pj->rowLen && rowMark(*r.pj) == rowMark(*would) && !r.ui->rowWouldBe(&ground),
       "dealt, it is that song, and the picture goes");
    for (int i = 0; i <= kNextParts; ++i) {
        r.sv.now += 200;
        r.ui->turn(3, 1);
    }   // past the parts
    ok(r.ui->rowWouldBe(&ground) && ground == r.pj->row[0].ground, "STARTER shows the picked slot's Ground");
    *would = *r.ui->rowWouldBe(&ground);
    r.key(Key::Ok);
    ok(!memcmp((const void*)&r.pj->grounds[ground], (const void*)&would->grounds[ground], sizeof(Ground)),
       "dealt, it is that Ground");
    r.ui->turn(7, 1);
    r.ui->turn(0, 1);
    ok(!r.ui->rowWouldBe(&ground), "another knob ends it");
    r.ui->turn(7, 1);
    r.sv.now += 60000;
    r.ui->tick();
    ok(r.ui->rowWouldBe(&ground), "it stays while three bars would deal it");
    r.key(Key::Right);
    ok(!r.ui->rowWouldBe(&ground), "and an arrow ends it");
}

// The song page's roll (app/SongRoll.h).
static void testSongRoll() {
    constexpr int kSlots = 6, kLong = 3000;
    SongRoll roll;
    uint32_t now = 0;
    int picked = 0, playing = -1;
    const auto at = [&](uint32_t later) {
        now += later;
        return roll.wound(kSlots, picked, playing, now);
    };
    const auto rests = [&] {
        at(0);
        return at(kLong);
    };
    ok(at(0) == 0 && !roll.gliding(), "opened, it is at the slot picked at once");
    playing = 2;
    ok(rests() == 0, "a slot that is whole on the screen moves nothing");
    playing = 3;
    const int from = at(0), some = at(SongRoll::kGlideMs / 2), there = at(kLong);
    ok(from == 0 && some > from && some < there && SongRoll::whole(3, there) && !roll.gliding(),
       "the song moves to one that isn't, and the roll glides there: " + std::to_string(some) + " of " +
           std::to_string(there));
    playing = 5;
    ok(SongRoll::whole(5, rests()), "to the last one too");
    picked = 1;
    ok(rests() == SongRoll::woundTo(1, kSlots), "a slot picked by hand is brought back");
    ok(at(kLong) == SongRoll::woundTo(1, kSlots), "and stays while the song is in the same slot");
    playing = 0;
    rests();
    playing = 4;
    ok(SongRoll::whole(4, rests()), "until the song moves on");
    playing = -1;
    ok(rests() == SongRoll::woundTo(1, kSlots), "stopped, it is at the slot picked again");
    playing = 5;
    at(0);
    int was = at(100);
    picked = 2;
    const int turned = at(0);
    ok(turned == was, "a slot picked in the middle of a glide takes it from where it is");
    roll.close();
    ok(SongRoll::whole(5, at(0)), "another page and back: it stands at the slot that plays at once");
    for (int n = 1; n <= 3; ++n)
        for (int s = 0; s < n; ++s) ok(!SongRoll::woundTo(s, n), "a song that fits never moves");
    for (int s = 0; s < kSlots; ++s)
        ok(SongRoll::whole(s, SongRoll::woundTo(s, kSlots)), "every slot is whole where the roll stands for it");
}

// NEXT PART: the first entries of STARTER.
static void testNextPart() {
    Rig r;
    makeFactoryProject(2, *r.pj);
    r.ui->tick();
    // (drawn, then dealt)
    const auto deal = [&] {
        int g;
        if (!r.ui->rowWouldBe(&g)) {
            r.ui->turn(3, 1);
            r.ui->turn(3, -1);
        }
        r.key(Key::Ok);
    };
    const auto undo = [&] { r.key(Key::SongK); };
    const auto knob = [&] {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        return std::string(c[3].value.c_str());
    };
    const auto same = [](const Ground& a, const Ground& b) {
        return !memcmp((const void*)&a, (const void*)&b, sizeof a);
    };
    r.shiftKey(Key::Lane);
    const std::unique_ptr<Project> was(new Project(*r.pj)), would(new Project);
    int to = -1;
    ok(knob() == "CHORUS", "the knob rests on CHORUS: " + knob());
    r.ui->turn(3, -1);
    int from = -1;
    ok(r.ui->rowWouldPart(&from) && from == 0 && knob() == "CHORUS",
       "and a click shows it, a part of the Ground on show");
    ok(r.ui->rowWouldBe(&to) && to == 3 && !memcmp((const void*)r.pj.get(), (const void*)was.get(), sizeof(Project)),
       "it is shown in the next empty Ground, and nothing has changed");
    *would = *r.ui->rowWouldBe(&to);
    deal();
    const Ground first = r.pj->grounds[3];
    ok(same(first, would->grounds[3]), "dealt, it is that Ground");
    ok(r.pj->rowLen == 2 && r.pj->row[0].ground == 0 && r.pj->row[1].ground == 3 && r.ui->rowCursor() == 1,
       "the song is the Ground on show and its chorus, which is picked");
    ok(same(r.pj->grounds[0], was->grounds[0]), "the Ground it came from is as it was");
    ok(has(r.toast(), "G4 IS G1'S CHORUS"), "and it says so: " + r.toast());
    undo();
    ok(!r.pj->rowLen && groundEmpty(*r.pj, r.pj->grounds[3]), "one UNDO takes back the Ground and the song");
    deal();
    ok(r.pj->row[1].ground == 3 && !same(r.pj->grounds[3], first), "asked again, it is another chorus");
    r.ui->turn(3, 1);
    ok(knob() == "BREAKDOWN", "then the BREAKDOWN: " + knob());
    deal();
    ok(r.pj->rowLen == 3 && r.pj->row[2].ground == 4 && has(r.toast(), "G5 IS G1'S BREAKDOWN"),
       "from the same Ground, not from its chorus: " + r.toast());
    r.key(Key::Left);
    deal();
    ok(r.pj->rowLen == 4 && has(r.toast(), "G4'S"), "a slot picked by hand is where the next comes from: " + r.toast());
    while (r.pj->rowLen < cap::kGrounds) {
        const int n = r.pj->rowLen;
        deal();
        if (r.pj->rowLen == n) break;
    }
    const std::unique_ptr<Project> full(new Project(*r.pj));
    deal();
    ok(has(r.toast(), "NO GROUND IS EMPTY") &&
           !memcmp((const void*)full.get(), (const void*)r.pj.get(), sizeof(Project)),
       "with none left it says so and changes nothing: " + r.toast());
    r.ui->turn(3, 1);
    ok(!r.ui->rowWouldBe(&to), "and shows none");
}

// The song queues no Ground, so the chord dealt a step ahead is the old Ground's: a chord on a slot's first step must
// not go into that one and be dropped with it.
static void testChordOnSlotStart() {
    const auto to = [](Rig& r, int step) {
        for (int b = 0; b < 400000 && r.tp.playing && r.tp.gstep < step; ++b) r.run(1);
    };
    for (const bool hand : {false, true}) {
        Rig r;
        makeNewProject(*r.pj);
        for (int g = 0; g < 2; ++g) {
            r.pj->grounds[g].bars = 1;
            for (ChordSlot& s : r.pj->grounds[g].prog.slots) s.degree = (uint8_t)(g + 1);
            rowSlotInsert(*r.pj, g, g);
        }
        const core::Landing iv{core::LandKind::Chord, hand ? core::LandGrid::Bar : core::LandGrid::Step, 3, 0, 0};
        if (!hand) ok(rowEventAdd(*r.pj, 1, 0, iv), "(placed)");
        r.tp.startRow = 0;
        r.tp.songPlaying = 1;
        r.tp.playGen = r.tp.playGen + 1;
        r.tp.playing = 1;
        to(r, 14);
        ok(r.tp.pat == 0 && r.tp.chordDegree == 1, "(slot 1 plays its Ground's chord)");
        if (hand) r.tp.landings.push(iv);
        to(r, 16);
        ok(r.tp.pat == 1 && r.tp.chordDegree == 3,
           hand ? "a chord by hand on a slot's first step sounds from it"
                : "a song's chord on a slot's first step sounds from it");
    }
}

int main() {
    testTempoSlide();
    testChordOnSlotStart();
    testOneChange();
    testTyping();
    testPlayLooksAhead();
    testSongLeaves();
    testWouldBe();
    testSongRoll();
    testNextPart();
    testSongKit();
    testBarsUnderThePlayhead();
    testNextCard();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
