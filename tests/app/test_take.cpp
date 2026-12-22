// A take (app/Take.h): what the player does over a song that plays goes into it. The panel and a sequencer; a binary of its own, as test_song.cpp.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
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
    void shiftKey(Key k) { ui->keyDown(Key::Shift); key(k); ui->keyUp(Key::Shift); }
    void home() { key(Key::Lane); }
    void tap(int i) { ui->layerDown(i); ui->layerUp(i); }
    std::string toast() { const char* t = ui->toast(); return t ? t : ""; }
    void run(int blocks) { for (int b = 0; b < blocks; ++b) seq->process(32, sv.now); }
};

static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

// A take (design 13.1, app/Take.h): REC on while the song plays, and what lands goes into the song where it landed. Pressed as a player does, on
// the panel; then the song played back lands the same changes on the same steps.
static void testTake() {
    const auto setUp = [](Rig& r, bool loop) {   // two bars, then one; every lane but 9 and 10 plays
        makeNewProject(*r.pj);
        r.pj->grounds[0].bars = 2; r.pj->grounds[1].bars = 1;
        for (int g = 0; g < 2; ++g) for (int l = 0; l < 8; ++l) { r.pj->sounds[l].engine = core::unit::Drum; laneEd(*r.pj, g, l).st[0].ov = 1; }
        r.pj->hand[0] = cardId("D07");
        rowSlotInsert(*r.pj, 0, 0); rowSlotInsert(*r.pj, 1, 1);
        r.pj->rowLoop = loop;
        r.ui->undoing().start();
        r.key(Key::Glob); r.key(Key::Right);
    };
    const auto to = [](Rig& r, int step) {   // until `step` steps of the run have been read (the panel ticks as it would)
        for (int b = 0; b < 200000 && r.tp.playing && r.tp.gstep < step; ++b) { r.run(1); if (b % 16 == 0) { r.sv.now += 11; r.ui->tick(); } }
        r.ui->tick();
    };
    const auto rec = [](Rig& r) { r.ui->keyDown(Key::Rec); r.ui->keyDown(Key::Play); r.ui->keyUp(Key::Play); r.ui->keyUp(Key::Rec); };
    const auto lines = [](const Project& pj) {
        std::string v;
        for (int i = 0; i < pj.nRowEvents; ++i) {
            const RowEvent& e = pj.rowEvents[i];
            v += std::to_string(e.slot) + ":" + std::to_string(e.step) + " " + std::to_string((int)e.what.kind) + "/" + std::to_string(e.what.a) + "/" + std::to_string(e.what.v) + "; ";
        }
        return v;
    };
    const std::string M = std::to_string((int)core::LandKind::MuteSet), F = std::to_string((int)core::LandKind::Fill), L = std::to_string((int)core::LandKind::CardLand),
                      C = std::to_string((int)core::LandKind::Chord), card = std::to_string(cardId("D07"));
    {
        Rig r; setUp(r, false);
        rec(r);
        ok(r.tp.playing && r.tp.songPlaying && r.ui->taking() && !r.ui->stepRecording(), "REC + PLAY on the song page: the song plays, and a take is on");
        const std::unique_ptr<Project> was(new Project(*r.pj));
        to(r, 3);
        r.ui->keyDown(Key::Mute); r.tap(2); r.ui->keyUp(Key::Mute);   // on the bar: step 17
        to(r, 6);
        r.ui->keyDown(Key::Fill); to(r, 10); r.ui->keyUp(Key::Fill);   // on the next step, down and up
        r.home(); r.tap(4);   // (the take goes on, on any page)
        ok(has(r.toast(), "TAPS ARE NOT KEPT"), "a lane key sounds and says it is not written: " + r.toast());
        r.key(Key::Glob); r.key(Key::Right);
        to(r, 18);
        ok(r.ui->take().count() == 3 && !r.pj->nRowEvents, "what landed is held, and the song is not touched yet: " + std::to_string(r.ui->take().count()));
        r.ui->keyDown(Key::Spare); r.tap(0); r.ui->keyUp(Key::Spare);   // the card, on slot 2's first step
        to(r, 34);
        r.ui->keyDown(Key::Info); r.ui->keyDown(Key::Shift); r.tap(3); r.ui->keyUp(Key::Shift); r.ui->keyUp(Key::Info);   // the chord IV, now
        to(r, 40);
        r.key(Key::Stop);
        r.run(1); r.ui->tick();
        const std::string want = "0:0 " + M + "/2/0; 0:7 " + F + "/1/0; 0:11 " + F + "/0/0; 0:16 " + M + "/2/1; 1:0 " + L + "/4/" + card + "; 1:3 " + C + "/3/0; ";
        ok(lines(*r.pj) == want && !r.ui->take().count(), "STOP: the take is in the song, each change where it landed: " + lines(*r.pj));
        ok(has(r.toast(), "5 CHANGES KEPT"), "and says how many: " + r.toast());
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("D07"), "the hand's card stays on the table: it is the hand's (played back, it is the song's and goes home at STOP)");
        ok(!memcmp(&r.pj->grounds[0].prog, &was->grounds[0].prog, sizeof(Progression)) && !memcmp(&r.pj->grounds[1].prog, &was->grounds[1].prog, sizeof(Progression)) &&
           laneEd(*r.pj, 0, 4).st[10].ov == 0, "the chord is the song's: no progression is written, and no step");
        // played back from the song as saved
        std::vector<std::string> got;
        r.pj->sounds[2].mute = 0;
        { Rig q; *q.pj = *r.pj; q.pj->sounds[2].mute = 1;   // (whatever the hand left)
          q.key(Key::Glob); q.key(Key::Right); q.key(Key::Play);
          to(q, 1); ok(!laneMuted(*q.pj, q.tp, 2), "played back: the lane starts as it was before the take, whatever the hand has left");
          to(q, 8); ok(q.tp.fillLanded == FH_FILL, "FILL is down where it was pressed");
          to(q, 12); ok(q.tp.fillLanded == FH_NONE, "and up where it was let go");
          to(q, 16); ok(laneMuted(*q.pj, q.tp, 2), "the mute on its bar line");
          to(q, 32); ok(q.tp.cards.idAt(CardSlot::What) == cardId("D07"), "the card on its own"); }
        r.key(Key::SongK);
        ok(!r.pj->nRowEvents && has(r.toast(), "SONG TAKE"), "one UNDO takes the whole take out: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(lines(*r.pj) == want, "and REDO puts it back");
        // SHIFT + the small ring: the picked slot's changes only
        while (r.ui->rowCursor()) r.key(Key::Up);
        r.shiftKey(Key::Clear);
        ok(r.pj->rowLen == 2 && lines(*r.pj) == "1:0 " + L + "/4/" + card + "; 1:3 " + C + "/3/0; " && has(r.toast(), "SLOT 1 CLEARED"), "SHIFT + the small ring clears a slot's changes and keeps it: " + r.toast());
        r.key(Key::SongK);
        ok(lines(*r.pj) == want, "one UNDO");
    }
    {   // REC let go before the bar line: what was pressed under it is kept; a press after it is not
        Rig r; setUp(r, false);
        r.key(Key::Play);
        to(r, 3);
        r.ui->keyDown(Key::Rec); r.ui->keyDown(Key::Mute); r.tap(1); r.ui->keyUp(Key::Mute); r.ui->keyUp(Key::Rec);
        ok(!r.ui->taking(), "REC held for one mute does not stay on");
        r.ui->keyDown(Key::Mute); r.tap(5); r.ui->keyUp(Key::Mute);
        to(r, 12);
        ok(!r.pj->nRowEvents, "nothing is written before it lands");
        to(r, 18);
        ok(lines(*r.pj) == "0:0 " + M + "/1/0; 0:16 " + M + "/1/1; ", "it lands and is kept, and the mute made after REC is not: " + lines(*r.pj));
    }
    {   // a song that loops: the second round plays the first one's changes, those on its very first steps too, and the hand's come over them
        Rig r; setUp(r, true);
        rec(r);
        r.ui->keyDown(Key::Shift); r.ui->keyDown(Key::Mute); r.tap(3); r.ui->keyUp(Key::Mute); r.ui->keyUp(Key::Shift);   // lane 4, now: step 1
        to(r, 20);
        r.ui->keyDown(Key::Mute); r.tap(3); r.ui->keyUp(Key::Mute);   // back on the bar: slot 2's first step
        to(r, 47);
        ok(lines(*r.pj).find("1:0 " + M + "/3/0; ") != std::string::npos, "before the song comes round, the take is in it: " + lines(*r.pj));
        const int first = r.pj->nRowEvents;
        to(r, 48 + 4);
        ok(laneMuted(*r.pj, r.tp, 3) && r.ui->taking(), "round again: the mute lands by itself, and the take goes on");
        r.ui->keyDown(Key::Mute); r.tap(3); r.ui->keyUp(Key::Mute);
        to(r, 48 + 18);
        ok(!laneMuted(*r.pj, r.tp, 3), "the hand opens the lane a bar earlier");
        r.key(Key::Rec);   // off
        r.ui->tick();
        ok(r.pj->nRowEvents == first + 1 && lines(*r.pj).find("0:16 " + M + "/3/0; ") != std::string::npos, "and REC off keeps it: " + lines(*r.pj));
        r.key(Key::Stop);
    }
    {   // a Ground cut in by hand is not the song: nothing is kept from it
        Rig r; setUp(r, false);
        rec(r);
        to(r, 4);
        r.tp.nextPat = 5;
        to(r, 34);
        r.ui->keyDown(Key::Shift); r.ui->keyDown(Key::Mute); r.tap(1); r.ui->keyUp(Key::Mute); r.ui->keyUp(Key::Shift);
        to(r, 38);
        r.key(Key::Stop); r.run(1); r.ui->tick();
        ok(!r.pj->nRowEvents, "a mute made in a Ground the hand queued stays out of the song: " + lines(*r.pj));
    }
    {   // no song yet: REC + PLAY makes one, a slot for each Ground played, with what landed in it
        const auto empty = [&](Rig& r) { setUp(r, false); rowSlotRemove(*r.pj, 0); rowSlotRemove(*r.pj, 0); };
        const auto slots = [](const Project& pj) { std::string v; for (int s = 0; s < pj.rowLen; ++s) v += "G" + std::to_string(pj.row[s].ground + 1) + "x" + std::to_string(pj.row[s].times) + " "; return v; };
        const auto mute = [](Rig& r, int l) { r.ui->keyDown(Key::Shift); r.ui->keyDown(Key::Mute); r.tap(l); r.ui->keyUp(Key::Mute); r.ui->keyUp(Key::Shift); };
        {
            Rig r; empty(r);
            rec(r);
            ok(r.tp.playing && !r.tp.songPlaying && r.ui->taking() && !r.ui->stepRecording(), "REC + PLAY on an empty song page: a song is being made, and no step is written");
            to(r, 36);
            mute(r, 2);   // the second time round Ground 1, now: step 37
            r.ui->keyDown(Key::Glob); r.tap(1); r.ui->keyUp(Key::Glob);   // the double ring and a lane key: Ground 2 next
            to(r, 70);    // Ground 2, step 6
            mute(r, 2);
            r.tp.nextPat = 0;
            to(r, 82);    // Ground 1 again, two steps in
            ok(!r.pj->rowLen && r.ui->draft() && r.ui->draft()->n == 3, "nothing is in the project while it is played");
            to(r, 95);
            r.key(Key::Stop); r.run(1); r.ui->tick();
            const std::string want = "0:0 " + M + "/2/0; 0:37 " + M + "/2/1; 1:7 " + M + "/2/0; ";
            ok(slots(*r.pj) == "G1x2 G2x1 G1x1 " && lines(*r.pj) == want, "STOP: a slot for each Ground, and the changes where they landed: " + slots(*r.pj) + lines(*r.pj));
            ok(has(r.toast(), "SONG MADE: 3 SLOTS"), "and says so: " + r.toast());
            const auto now = [&] { return slots(*r.pj) + lines(*r.pj); };
            const std::string all = now();
            r.key(Key::SongK);
            ok(!r.pj->rowLen && !r.pj->nRowEvents, "one UNDO takes the song out");
            r.shiftKey(Key::SongK);
            ok(now() == all, "and REDO puts it back");
            r.key(Key::Play);
            to(r, 38); ok(r.tp.songPlaying && laneMuted(*r.pj, r.tp, 2), "it plays back as a song");
            to(r, 72); ok(r.tp.pat == 1 && !laneMuted(*r.pj, r.tp, 2), "its Grounds and its mutes");
        }
        {   // a MORPH pedal left half way stops none of it, and its moves are not the song's (audit 1222, late features 2)
            Rig r; empty(r);
            const auto pedal = [&](int v) { r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)v}); r.ui->midiKnobs(); };
            r.key(Key::Lane);
            r.ui->keyDown(Key::StepK); for (int e = 3; e < 8; ++e) r.ui->turn(e, 6); r.ui->keyUp(Key::StepK);
            r.run(1); r.ui->tick();
            r.key(Key::Glob); r.key(Key::Right);
            const Sound sound = r.pj->sounds[r.ui->sel()];
            rec(r);
            pedal(64);
            ok(r.ui->tempHeld(), "the pedal has the hold");
            to(r, 36);
            mute(r, 2);
            to(r, 60);
            r.key(Key::Stop); r.run(1); r.ui->tick();
            ok(slots(*r.pj) == "G1x2 " && has(r.toast(), "SONG MADE"), "STOP with the pedal down: the song is there: " + slots(*r.pj) + r.toast());
            pedal(0);
            ok(!memcmp(&sound, &r.pj->sounds[r.ui->sel()], sizeof(Sound)), "and its sounds are at home");
            r.key(Key::SongK);
            ok(!r.pj->rowLen, "one UNDO takes the take");
        }
        {   // a STOP just after the wrap; REC off lets the Ground play on; a loaded project gets nothing of it
            Rig r; empty(r);
            rec(r);
            to(r, 34);
            r.key(Key::Stop); r.run(1); r.ui->tick();
            ok(slots(*r.pj) == "G1x1 ", "a STOP a little late is a STOP on the line: " + slots(*r.pj));
            r.key(Key::SongK);
            rec(r);
            to(r, 20);
            r.key(Key::Rec); r.ui->tick();
            ok(slots(*r.pj) == "G1x1 " && r.tp.playing && !r.ui->draft() && !r.ui->stepRecording(), "REC off: the song is made and the Ground plays on: " + slots(*r.pj));
        }
        {   // more Grounds than a song has slots
            Rig r; empty(r);
            r.pj->grounds[0].bars = 1;
            rec(r);
            int step = 4;
            for (int k = 0; k < cap::kRowSlots; ++k, step += 16) { to(r, step); r.tp.nextPat = k % 2 ? 0 : 1; }
            to(r, step);
            ok(r.pj->rowLen == cap::kRowSlots && r.pj->row[cap::kRowSlots - 1].times == 1 && !r.ui->draft() && has(r.toast(), "SONG IS FULL"), "a full song ends the take and says so: " + slots(*r.pj) + r.toast());
            r.key(Key::Stop);
        }
    }
    {   // a full song says what it lost
        Rig r; setUp(r, false);
        while (rowEventAdd(*r.pj, 0, (uint32_t)(r.pj->nRowEvents % 32), core::Landing{core::LandKind::PhraseNow, core::LandGrid::Step, 9, 0, 0})) {}
        rec(r);
        to(r, 3);
        r.ui->keyDown(Key::Mute); r.tap(1); r.ui->keyUp(Key::Mute);
        to(r, 18);
        r.key(Key::Stop); r.run(1); r.ui->tick();
        ok(r.pj->nRowEvents == cap::kRowEvents && has(r.toast(), "SONG FULL: 1 LOST"), "a full song keeps what it has and says so: " + r.toast());
    }
    {   // FILL still down at STOP: the song lets it go
        Rig r; setUp(r, false);
        rec(r);
        to(r, 5);
        r.ui->keyDown(Key::Fill);
        to(r, 9);
        r.key(Key::Stop); r.ui->keyUp(Key::Fill); r.run(1); r.ui->tick();
        ok(lines(*r.pj) == "0:6 " + F + "/1/0; 0:16 " + F + "/0/0; ", "FILL held into STOP ends on the bar line in the song: " + lines(*r.pj));
    }
}

// A card of the project's own (app/Cards.h cardOf) has its place on the table, as the deck's have: the take keeps the hand's.
static void testOwnCard() {
    const std::unique_ptr<Project> pj(new Project);
    makeNewProject(*pj);
    const core::Landing l{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, kMintBase + 1};
    ok(landSubject(*pj, l) == -1, "a card the project does not have has no place");
    pj->minted[0].id = kMintBase + 1;
    pj->minted[0].slot = (uint8_t)CardSlot::Where;
    ok(landSubject(*pj, l) == kSubjectCards + (int)CardSlot::Where, "its own card has the place it was made for");
}

// The song page with no slot in the song: each key that needs one says so.
static void testEmptySong() {
    Rig r;
    makeNewProject(*r.pj);
    sanitize(*r.pj);
    r.key(Key::Glob); r.key(Key::Right);
    for (Key k : {Key::Up, Key::Down, Key::Clear}) { r.sv.now += 5000; r.ui->tick(); r.key(k); ok(has(r.toast(), "SONG IS EMPTY"), "an empty song says so: " + r.toast()); }
    r.sv.now += 5000; r.ui->tick();
    r.shiftKey(Key::Clear); ok(has(r.toast(), "SONG IS EMPTY"), "SHIFT + the small ring too: " + r.toast());
}

int main() {
    testTake();
    testEmptySong();
    testOwnCard();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
