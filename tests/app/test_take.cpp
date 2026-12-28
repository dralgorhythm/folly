// A take (app/Take.h): what the player does over a song that plays goes into it, where it landed.
#include "core/capacity/Hand.h"
#include "TakeRig.h"
#include "../play/WorldProjects.h"
#include "app/KnobWords.h"
#include "app/Performers.h"
#include "app/ProjectFile.h"
#include "engines/Prism.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "app/Deck.h"

using namespace app;
using namespace laneed;
using namespace takerig;

int takerig::checks = 0, takerig::fails = 0;
void takerig::ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

static void testTake() {
    const auto setUp = [](Rig& r, bool loop) {
        makeNewProject(*r.pj);
        r.pj->grounds[0].bars = 2;
        r.pj->grounds[1].bars = 1;
        for (int g = 0; g < 2; ++g)
            for (int l = 0; l < 8; ++l) {
                r.pj->sounds[l].engine = core::unit::Drum;
                laneEd(*r.pj, g, l).st[0].ov = 1;
            }
        r.pj->hand[0] = cardId("D07");
        rowSlotInsert(*r.pj, 0, 0);
        rowSlotInsert(*r.pj, 1, 1);
        r.pj->rowLoop = loop;
        r.ui->undoing().start();
        r.shiftKey(Key::Lane);
    };
    const auto to = [](Rig& r, int step) {   // the step read, not heard
        for (int b = 0; b < 200000 && r.tp.playing && r.tp.gstep < step; ++b) {
            r.run(1);
            if (b % 16 == 0) {
                r.sv.now += 11;
                r.ui->tick();
            }
        }
        r.ui->tick();
    };
    const auto rec = [](Rig& r) {
        r.ui->keyDown(Key::Rec);
        r.ui->keyDown(Key::Play);
        r.ui->keyUp(Key::Play);
        r.ui->keyUp(Key::Rec);
    };
    const std::string M = std::to_string((int)core::LandKind::MuteSet), F = std::to_string((int)core::LandKind::Fill),
                      L = std::to_string((int)core::LandKind::CardLand), C = std::to_string((int)core::LandKind::Chord),
                      card = std::to_string(cardId("D07"));
    {
        Rig r;
        setUp(r, false);
        rec(r);
        ok(r.tp.playing && r.tp.songPlaying && r.ui->taking() && !r.ui->stepRecording(),
           "REC + PLAY on the song page: the song plays, and a take is on");
        const std::unique_ptr<Project> was(new Project(*r.pj));
        to(r, 3);
        r.ui->keyDown(Key::Mute);
        r.tap(2);
        r.ui->keyUp(Key::Mute);   // step 17
        to(r, 6);
        r.ui->keyDown(Key::Fill);
        to(r, 10);
        r.ui->keyUp(Key::Fill);
        r.home();
        r.tap(4);   // the take goes on, on any page
        ok(has(r.toast(), "TAPS ARE NOT KEPT"), "a lane key sounds and says it is not written: " + r.toast());
        r.shiftKey(Key::Lane);
        to(r, 18);
        ok(r.ui->take().count() == 3 && !r.pj->nRowEvents,
           "what landed is held, and the song is not touched yet: " + std::to_string(r.ui->take().count()));
        r.ui->keyDown(Key::Glob);
        r.tap(0);
        r.ui->keyUp(Key::Glob);
        to(r, 34);
        // the chord IV, now
        r.at(core::LandGrid::Step);
        r.ui->keyDown(Key::Info);
        r.tap(3);
        r.ui->keyUp(Key::Info);
        r.at(core::LandGrid::Bar);
        to(r, 40);
        r.key(Key::Stop);
        r.run(1);
        r.ui->tick();
        const std::string want = "0:0 " + M + "/2/0; 0:7 " + F + "/1/0; 0:11 " + F + "/0/0; 0:16 " + M + "/2/1; 1:0 " +
            L + "/4/" + card + "; 1:3 " + C + "/3/2; ";
        ok(lines(*r.pj) == want && !r.ui->take().count(),
           "STOP: the take is in the song, each change where it landed: " + lines(*r.pj));
        ok(has(r.toast(), "5 CHANGES KEPT"), "and says how many: " + r.toast());
        {   // the song's own end closes a take
            Rig e;
            setUp(e, false);
            rec(e);
            to(e, 3);
            e.ui->keyDown(Key::Mute);
            e.tap(2);
            e.ui->keyUp(Key::Mute);
            to(e, 1000);
            e.run(1);
            e.ui->tick();
            ok(!e.tp.playing && !e.ui->taking() && has(e.toast(), "1 CHANGES KEPT"),
               "the song ends, and says what the take kept: " + e.toast());
        }
        ok(!r.tp.cards.any(),
           "the card is the song's now, and goes home with it: the next play starts with the table this one started with");
        ok(!memcmp(&r.pj->grounds[0].prog, &was->grounds[0].prog, sizeof(Progression)) &&
               !memcmp(&r.pj->grounds[1].prog, &was->grounds[1].prog, sizeof(Progression)) &&
               laneEd(*r.pj, 0, 4).st[10].ov == 0,
           "the chord is the song's: no progression is written, and no step");
        std::vector<std::string> got;
        r.pj->sounds[2].mute = 0;
        {
            Rig q;
            *q.pj = *r.pj;
            q.pj->sounds[2].mute = 1;   // whatever the hand left
            q.shiftKey(Key::Lane);
            q.key(Key::Play);
            to(q, 1);
            ok(!laneMuted(*q.pj, q.tp, 2),
               "played back: the lane starts as it was before the take, whatever the hand has left");
            to(q, 8);
            ok(q.tp.fillLanded == FH_FILL, "FILL is down where it was pressed");
            to(q, 12);
            ok(q.tp.fillLanded == FH_NONE, "and up where it was let go");
            to(q, 16);
            ok(laneMuted(*q.pj, q.tp, 2), "the mute on its bar line");
            to(q, 32);
            ok(q.tp.cards.idAt(CardSlot::What) == cardId("D07"), "the card on its own");
        }
        r.key(Key::SongK);
        ok(!r.pj->nRowEvents && has(r.toast(), "SONG TAKE"), "one UNDO takes the whole take out: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(lines(*r.pj) == want, "and REDO puts it back");
    }
    {   // REC let go before the bar line
        Rig r;
        setUp(r, false);
        r.key(Key::Play);
        to(r, 3);
        r.ui->keyDown(Key::Rec);
        r.ui->keyDown(Key::Mute);
        r.tap(1);
        r.ui->keyUp(Key::Mute);
        r.ui->keyUp(Key::Rec);
        ok(!r.ui->taking(), "REC held for one mute does not stay on");
        r.ui->keyDown(Key::Mute);
        r.tap(5);
        r.ui->keyUp(Key::Mute);
        to(r, 12);
        ok(!r.pj->nRowEvents, "nothing is written before it lands");
        to(r, 18);
        ok(lines(*r.pj) == "0:0 " + M + "/1/0; 0:16 " + M + "/1/1; ",
           "it lands and is kept, and the mute made after REC is not: " + lines(*r.pj));
    }
    {   // a song that loops
        Rig r;
        setUp(r, true);
        rec(r);
        // lane 4, now: step 1
        r.at(core::LandGrid::Step);
        r.ui->keyDown(Key::Mute);
        r.tap(3);
        r.ui->keyUp(Key::Mute);
        r.at(core::LandGrid::Bar);
        to(r, 20);
        r.ui->keyDown(Key::Mute);
        r.tap(3);
        r.ui->keyUp(Key::Mute);   // on the bar: slot 2's first step
        to(r, 47);
        ok(lines(*r.pj).find("1:0 " + M + "/3/0; ") != std::string::npos,
           "before the song comes round, the take is in it: " + lines(*r.pj));
        const int first = r.pj->nRowEvents;
        to(r, 48 + 4);
        ok(laneMuted(*r.pj, r.tp, 3) && r.ui->taking(), "round again: the mute lands by itself, and the take goes on");
        r.ui->keyDown(Key::Mute);
        r.tap(3);
        r.ui->keyUp(Key::Mute);
        to(r, 48 + 18);
        ok(!laneMuted(*r.pj, r.tp, 3), "the hand opens the lane a bar earlier");
        r.key(Key::Rec);
        r.ui->tick();
        ok(r.pj->nRowEvents == first + 1 && lines(*r.pj).find("0:16 " + M + "/3/0; ") != std::string::npos,
           "and REC off keeps it: " + lines(*r.pj));
        r.key(Key::Stop);
    }
    {
        Rig r;
        setUp(r, false);
        rec(r);
        to(r, 4);
        r.tp.nextPat = 5;
        to(r, 34);
        r.at(core::LandGrid::Step);
        r.ui->keyDown(Key::Mute);
        r.tap(1);
        r.ui->keyUp(Key::Mute);
        r.at(core::LandGrid::Bar);
        to(r, 38);
        r.key(Key::Stop);
        r.run(1);
        r.ui->tick();
        ok(!r.pj->nRowEvents, "a mute made in a Ground the hand queued stays out of the song: " + lines(*r.pj));
    }
    {   // no song yet
        const auto empty = [&](Rig& r) {
            setUp(r, false);
            rowSlotRemove(*r.pj, 0);
            rowSlotRemove(*r.pj, 0);
        };
        const auto slots = [](const Project& pj) {
            std::string v;
            for (int s = 0; s < pj.rowLen; ++s)
                v += "G" + std::to_string(pj.row[s].ground + 1) + "x" + std::to_string(pj.row[s].times) + " ";
            return v;
        };
        const auto mute = [](Rig& r, int l) {
            r.at(core::LandGrid::Step);
            r.ui->keyDown(Key::Mute);
            r.tap(l);
            r.ui->keyUp(Key::Mute);
            r.at(core::LandGrid::Bar);
        };
        {
            Rig r;
            empty(r);
            rec(r);
            ok(r.tp.playing && !r.tp.songPlaying && r.ui->taking() && !r.ui->stepRecording(),
               "REC + PLAY on an empty song page: a song is being made, and no step is written");
            to(r, 36);
            mute(r, 2);   // the second time round Ground 1: step 37
            r.ui->keyDown(Key::Lane);
            r.tap(1);
            r.ui->keyUp(Key::Lane);
            to(r, 70);
            mute(r, 2);
            r.tp.nextPat = 0;
            to(r, 82);
            ok(!r.pj->rowLen && r.ui->draft() && r.ui->draft()->n == 3, "nothing is in the project while it is played");
            to(r, 95);
            r.key(Key::Stop);
            r.run(1);
            r.ui->tick();
            const std::string want = "0:0 " + M + "/2/0; 0:37 " + M + "/2/1; 1:7 " + M + "/2/0; ";
            ok(slots(*r.pj) == "G1x2 G2x1 G1x1 " && lines(*r.pj) == want,
               "STOP: a slot for each Ground, and the changes where they landed: " + slots(*r.pj) + lines(*r.pj));
            ok(has(r.toast(), "SONG MADE: 3 SLOTS"), "and says so: " + r.toast());
            const auto now = [&] { return slots(*r.pj) + lines(*r.pj); };
            const std::string all = now();
            r.key(Key::SongK);
            ok(!r.pj->rowLen && !r.pj->nRowEvents, "one UNDO takes the song out");
            r.shiftKey(Key::SongK);
            ok(now() == all, "and REDO puts it back");
            r.key(Key::Play);
            to(r, 38);
            ok(r.tp.songPlaying && laneMuted(*r.pj, r.tp, 2), "it plays back as a song");
            to(r, 72);
            ok(r.tp.pat == 1 && !laneMuted(*r.pj, r.tp, 2), "its Grounds and its mutes");
        }
        {
            Rig r;
            empty(r);
            const auto pedal = [&](int v) {
                r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)v});
                r.ui->midiKnobs();
            };
            r.key(Key::Lane);
            r.ui->keyDown(Key::StepK);
            for (int e = 3; e < 8; ++e) r.ui->turn(e, 6);
            r.ui->keyUp(Key::StepK);
            r.run(1);
            r.ui->tick();
            r.shiftKey(Key::Lane);
            const Sound sound = r.pj->sounds[r.ui->sel()];
            rec(r);
            pedal(64);
            ok(r.ui->tempHeld(), "the pedal has the hold");
            to(r, 36);
            mute(r, 2);
            to(r, 60);
            r.key(Key::Stop);
            r.run(1);
            r.ui->tick();
            ok(slots(*r.pj) == "G1x2 " && has(r.toast(), "SONG MADE"),
               "STOP with the pedal down: the song is there: " + slots(*r.pj) + r.toast());
            pedal(0);
            ok(!memcmp(&sound, &r.pj->sounds[r.ui->sel()], sizeof(Sound)), "and its sounds are at home");
            r.key(Key::SongK);
            ok(!r.pj->rowLen, "one UNDO takes the take");
        }
        {   // a STOP just after the wrap
            Rig r;
            empty(r);
            rec(r);
            to(r, 34);
            r.key(Key::Stop);
            r.run(1);
            r.ui->tick();
            ok(slots(*r.pj) == "G1x1 ", "a STOP a little late is a STOP on the line: " + slots(*r.pj));
            r.key(Key::SongK);
            rec(r);
            to(r, 20);
            r.key(Key::Rec);
            r.ui->tick();
            ok(slots(*r.pj) == "G1x1 " && r.tp.playing && !r.ui->draft() && !r.ui->stepRecording(),
               "REC off: the song is made and the Ground plays on: " + slots(*r.pj));
        }
        {
            Rig r;
            empty(r);
            r.pj->grounds[0].bars = 1;
            rec(r);
            int step = 4;
            for (int k = 0; k < cap::kRowSlots; ++k, step += 16) {
                to(r, step);
                r.tp.nextPat = k % 2 ? 0 : 1;
            }
            to(r, step);
            ok(r.pj->rowLen == cap::kRowSlots && r.pj->row[cap::kRowSlots - 1].times == 1 && !r.ui->draft() &&
                   has(r.toast(), "SONG IS FULL"),
               "a full song ends the take and says so: " + slots(*r.pj) + r.toast());
            r.key(Key::Stop);
        }
    }
    {   // a card that lay on the table before the take
        const uint16_t under = cardId("D07");
        const auto lay = [&](Rig& r) {
            r.ui->keyDown(Key::Glob);
            r.tap(0);
            r.ui->keyUp(Key::Glob);
        };
        const auto mute = [](Rig& r, int l) {
            r.at(core::LandGrid::Step);
            r.ui->keyDown(Key::Mute);
            r.tap(l);
            r.ui->keyUp(Key::Mute);
            r.at(core::LandGrid::Bar);
        };
        Rig r;
        setUp(r, false);
        r.key(Key::Play);
        to(r, 2);
        lay(r);
        to(r, 18);
        ok(r.tp.cards.idAt(CardSlot::What) == under && !r.tp.cards.isSongs(CardSlot::What),
           "a card played before REC is the hand's");
        r.key(Key::Rec);
        to(r, 20);
        r.key(Key::Rec);
        r.ui->tick();
        ok(!r.pj->nRowEvents && !r.tp.cards.isSongs(CardSlot::What),
           "REC on and off with nothing done leaves the song and the card alone: " + lines(*r.pj));
        r.key(Key::Rec);
        mute(r, 2);
        to(r, 24);
        r.key(Key::Stop);
        r.run(1);
        r.ui->tick();
        const std::string card0 = "0:0 " + L + "/" + std::to_string(r.ui->sel()) + "/" + card + "; ";
        ok(lines(*r.pj).find(card0) != std::string::npos && has(r.toast(), "2 CHANGES KEPT"),
           "the take keeps the mute and the card: " + lines(*r.pj) + r.toast());
        ok(!r.tp.cards.any(), "and the card goes home with the song");
        // as a finger does: what the song lands comes while the key is down
        const auto held = [](Rig& x, Key k) {
            x.ui->keyDown(k);
            x.run(1);
            x.ui->tick();
            x.ui->keyUp(k);
            x.ui->tick();
        };
        const int steps = r.ui->undoing().undos();
        held(r, Key::Play);
        to(r, 3);
        ok(r.tp.cards.idAt(CardSlot::What) == under && r.tp.cards.isSongs(CardSlot::What),
           "played back, it lies there as it was heard");
        held(r, Key::Stop);
        ok(r.ui->undoing().undos() == steps && !r.tp.cards.any(),
           "what the song lands at PLAY and takes home at STOP is no step of UNDO: " +
               std::to_string(r.ui->undoing().undos() - steps));
        r.key(Key::SongK);
        ok(!r.pj->nRowEvents, "one UNDO takes both out: " + lines(*r.pj) + r.toast());
        Rig q;
        setUp(q, false);
        rowEventAdd(*q.pj, 1, 4, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, under});
        q.key(Key::Play);
        to(q, 2);
        lay(q);
        to(q, 18);
        q.key(Key::Rec);
        mute(q, 2);
        to(q, 24);
        q.key(Key::Stop);
        q.run(1);
        q.ui->tick();
        ok(lines(*q.pj).find("0:0 " + L) == std::string::npos && has(q.toast(), "1 CHANGE"),
           "a place the song uses is left to it: " + lines(*q.pj) + q.toast());
    }
    {
        Rig r;
        setUp(r, false);
        while (rowEventAdd(*r.pj, 0, (uint32_t)(r.pj->nRowEvents % 32),
                           core::Landing{core::LandKind::PhraseNow, core::LandGrid::Step, 9, 0, 0})) {}
        rec(r);
        to(r, 3);
        r.ui->keyDown(Key::Mute);
        r.tap(1);
        r.ui->keyUp(Key::Mute);
        to(r, 18);
        r.key(Key::Stop);
        r.run(1);
        r.ui->tick();
        ok(r.pj->nRowEvents == cap::kRowEvents && has(r.toast(), "SONG FULL: 1 LOST"),
           "a full song keeps what it has and says so: " + r.toast());
    }
    {
        Rig r;
        setUp(r, false);
        rec(r);
        to(r, 5);
        r.ui->keyDown(Key::Fill);
        to(r, 9);
        r.key(Key::Stop);
        r.ui->keyUp(Key::Fill);
        r.run(1);
        r.ui->tick();
        ok(lines(*r.pj) == "0:6 " + F + "/1/0; 0:16 " + F + "/0/0; ",
           "FILL held into STOP ends on the bar line in the song: " + lines(*r.pj));
    }
}

static void testKnobs() {
    const auto setUp = [](Rig& r) {   // two bars, then one, the panel on HOME
        makeNewProject(*r.pj);
        r.pj->grounds[0].bars = 2;
        r.pj->grounds[1].bars = 1;
        for (int g = 0; g < 2; ++g)
            for (int l = 0; l < 8; ++l) {
                r.pj->sounds[l].engine = core::unit::Drum;
                laneEd(*r.pj, g, l).st[0].ov = 1;
            }
        sanitize(*r.pj);
        rowSlotInsert(*r.pj, 0, 0);
        rowSlotInsert(*r.pj, 1, 1);
        r.ui->undoing().start();
        r.shiftKey(Key::Lane);
    };
    const auto to = [](Rig& r, int step) {
        for (int b = 0; b < 200000 && r.tp.playing && r.tp.gstep < step; ++b) {
            r.run(1);
            if (b % 16 == 0) {
                r.sv.now += 11;
                r.ui->tick();
            }
        }
        r.ui->tick();
    };
    const auto stop = [](Rig& r) {
        r.key(Key::Stop);
        r.run(2);
        r.ui->tick();
    };
    const auto rec = [](Rig& r) {
        r.ui->keyDown(Key::Rec);
        r.ui->keyDown(Key::Play);
        r.ui->keyUp(Key::Play);
        r.ui->keyUp(Key::Rec);
        r.run(1);
        r.home();
    };
    const auto play = [](Rig& r) { r.shiftKey(Key::Play); };
    const auto knob = [](Rig& r, const char* label) {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        for (int i = 0; i < 8; ++i)
            if (has(c[i].label.c_str(), label)) return i;
        return -1;
    };
    const auto level = [](Rig& r) -> int16_t& { return r.pj->sounds[r.ui->sel()].colour[engines::colour::LEVEL]; };
    const auto same = [](const Project& a, const Project& b) {
        return !memcmp(a.sounds, b.sounds, sizeof a.sounds) && !memcmp(&a.fx, &b.fx, sizeof a.fx) &&
            !memcmp(a.grounds, b.grounds, sizeof a.grounds);
    };
    Rig r;
    setUp(r);
    const std::unique_ptr<Project> was(new Project(*r.pj)), copy(new Project);
    rec(r);
    const int lv = knob(r, "LEVEL"), en = knob(r, "ENERGY");
    ok(lv >= 0 && en >= 0, "LEVEL and ENERGY are on HOME");
    const int home = level(r), rest = r.pj->grounds[0].rest;
    std::vector<int> hand(48, home);
    for (int s = 4; s < 12; ++s) {
        to(r, s);
        r.ui->turn(lv, -4);
        hand[(size_t)s + 1] = level(r);
    }
    for (int s = 13; s < 48; ++s) hand[(size_t)s] = hand[12];
    ok(level(r) < home, "the knob turns as it does");
    r.ui->turn(en, rest ? -1 : 1);
    const int energy = r.pj->grounds[0].rest;
    ok(energy != rest, "ENERGY too");
    {
        UiFrameState f;
        r.ui->frame(f);
        ok(f.home[lv] >= 0 && f.home[lv] > f.cells[lv].bar,
           "the knob shows where it goes home to: " + std::to_string(f.home[lv]) + " " +
               std::to_string(f.cells[lv].bar) + " " + std::to_string(f.home[en]) + " " +
               std::to_string(f.cells[en].bar));
    }
    copyClean(*r.pj, r.tp, r.sv, *copy);
    ok(same(*copy, *was), "a save made meanwhile has none of it");
    to(r, 34);
    ok(level(r) == hand[12] && r.pj->grounds[0].rest == rest,
       "in the next slot the lane's knob stays and the Ground's is home");
    stop(r);
    ok(same(*r.pj, *was) && !r.tp.knobs.n, "STOP: every knob is home");
    int n = 0;
    for (int i = 0; i < r.pj->moves.n; ++i) n += r.pj->moves.v[i].kind == MoveKind::Colour;
    ok(n >= 2 && n <= 4 && r.pj->moves.n == n + 1 && has(r.toast(), "2 CHANGES KEPT"),
       "the sweep is a few moves in the song, ENERGY one: " + std::to_string(n) + " " + r.toast());
    r.key(Key::SongK);
    ok(!r.pj->moves.n && same(*r.pj, *was), "one UNDO takes the take out: " + r.toast());
    r.shiftKey(Key::SongK);
    ok(r.pj->moves.n == n + 1 && same(*r.pj, *was), "and REDO puts it back");

    play(r);
    int worst = 0;
    // a knob's turn comes within a few blocks of the line; from there it is on its way to the next
    for (int s = 0; s < 47; ++s) {
        to(r, s);
        r.run(SongKnobs::kRound);
        const int a = hand[(size_t)s], b = hand[(size_t)s + 1], v = level(r), lo = a < b ? a : b, hi = a < b ? b : a,
                  d = v < lo ? lo - v
            : v > hi         ? v - hi
                             : 0;
        worst = d > worst ? d : worst;
    }
    ok(worst <= 2, "played back, the knob goes where the hand took it: " + std::to_string(worst));
    copyClean(*r.pj, r.tp, r.sv, *copy);
    ok(same(*copy, *was), "a save while the song moves a knob has the project's own");
    to(r, 60);
    r.run(2);
    ok(!r.tp.playing && same(*r.pj, *was), "the song's end: home");

    const int moves = r.pj->moves.n;
    const auto undos = r.ui->undoing().undos();
    play(r);
    r.home();
    to(r, 8);
    r.ui->turn(lv, 6);
    const int mine = level(r);
    to(r, 30);
    ok(level(r) == mine, "a knob the hand turned is the hand's");
    stop(r);
    ok(same(*r.pj, *was) && r.pj->moves.n == moves && r.ui->undoing().undos() == undos,
       "and home at STOP, and nothing to undo");

    play(r);
    r.home();
    to(r, 6);
    const int pan = knob(r, "FILTER");
    ok(pan >= 0, "FILTER is on HOME");
    r.ui->turn(pan, -5);
    to(r, 14);
    ok(!same(*r.pj, *was), "FILTER is turned");
    r.key(Key::SongK);
    to(r, 16);
    ok(abs(level(r) - hand[16]) <= 8, "UNDO meanwhile leaves the song's knob where the song has it");
    stop(r);
    ok(same(*r.pj, *was), "UNDO took the FILTER back, and only that");
    // an older turn of the same knob, undone while the song holds it
    r.home();
    r.ui->turn(lv, -10);
    r.sv.now += 2000;
    r.ui->tick();
    ok(level(r) < home, "LEVEL turned while stopped");
    play(r);
    to(r, 20);
    r.key(Key::SongK);
    to(r, 24);
    ok(abs(level(r) - hand[24]) <= 8, "the song still has it");
    stop(r);
    ok(level(r) == home, "and home is the undone value");

    // someone else writes a held value
    play(r);
    to(r, 10);
    level(r) = -300;
    to(r, 12);
    stop(r);
    ok(level(r) == -300, "a preset loaded over it stays");
    level(r) = (int16_t)home;

    {
        play(r);
        to(r, 10);
        ok(r.tp.knobs.n, "(the song holds LEVEL)");
        const int l = r.ui->sel();
        static_cast<Panel&>(*r.ui).switchEngine(l, core::unit::Sampler);
        level(r) = r.tp.knobs.k[0].last;   // the new sound happens to have the value the song had set
        const Sound fresh = r.pj->sounds[l];
        to(r, 12);
        stop(r);
        ok(!memcmp(&fresh, &r.pj->sounds[l], sizeof fresh),
           "a new instrument gets nothing of the old one's from the song");
        r.key(Key::SongK);
        r.home();
    }

    // a knob turned under a card: the value without the card's offset may lie outside its range
    {
        static MoveTake take;
        const std::unique_ptr<Project> p(new Project);
        makeNewProject(*p);
        rowSlotInsert(*p, 0, 0);
        const SongKnob k{core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, 0};
        const KnobRange range = knobRange(k, engines::paramsOf);
        for (int s = 0; s < 4; ++s) take.turned(0, (uint32_t)s, k, range.lo - 16 * s);
        take.write(*p, p->moves, engines::paramsOf);
        bool in = p->moves.n > 0;
        for (int i = 0; i < p->moves.n; ++i) in = in && p->moves.v[i].value >= range.lo;
        ok(in, "a move is inside its knob's range");
    }

    // a low-pass turned down from OFF (0, past its top): a glide would pass through the dark
    {
        static MoveTake take;
        const std::unique_ptr<Project> p(new Project);
        makeNewProject(*p);
        rowSlotInsert(*p, 0, 0);
        const SongKnob k{core::unit::Prism, MoveKind::Sound, engines::prism::HI_CUT, 0};
        const auto at = [&](uint32_t s) { return knobNow(p->moves, 0, k, s, knobRange(k, engines::paramsOf).jumps); };
        take.turned(0, 0, k, 0);
        take.turned(0, 4, k, 20000);
        take.turned(0, 5, k, 12000);
        take.turned(0, 6, k, 4000);
        take.turned(0, 10, k, 0);
        take.write(*p, p->moves, engines::paramsOf);
        ok(at(3).from == 0 && at(3).leaps && at(3).to == 20000, "from OFF it jumps to its top");
        ok(at(4).from == 20000 && at(4).to == 12000 && !at(4).leaps && at(5).to == 4000 && !at(5).leaps,
           "and closes in a glide");
        ok(at(9).from == 4000 && at(9).leaps && at(9).to == 0, "back to OFF is a jump too");
        // BITS counts down, and an older song's 0 is OFF past its 16
        const SongKnob bits{core::unit::Prism, MoveKind::Sound, engines::prism::BITS, 0};
        const auto bit = [&](uint32_t s) {
            return knobNow(p->moves, 0, bits, s, knobRange(bits, engines::paramsOf).jumps);
        };
        take.turned(0, 0, bits, 0);
        take.turned(0, 4, bits, 15);
        take.turned(0, 5, bits, 9);
        take.turned(0, 6, bits, 3);
        take.write(*p, p->moves, engines::paramsOf);
        ok(bit(3).from == 0 && bit(3).leaps && bit(3).to == 15 && bit(4).from == 15 && bit(4).to == 9 &&
               !bit(4).leaps && bit(5).to == 3 && !bit(5).leaps,
           "a take on BITS from a stored 0 jumps to the clean end, then glides");
        take.turned(0, 6, k, 8000);   // over what the song has there now
        take.turned(0, 7, k, 0);
        take.turned(0, 8, k, 9000);
        take.write(*p, p->moves, engines::paramsOf);
        ok(at(6).leaps && at(6).to == 0 && at(7).leaps && at(7).to == 9000, "a take over it keeps to that");
    }

    {
        Rig q;
        setUp(q);
        rec(q);
        to(q, 4);
        q.ui->keyDown(Key::StepK);
        q.ui->turn(lv, -20);
        const int low = level(q);
        to(q, 9);
        q.ui->keyUp(Key::StepK);
        to(q, 22);
        ok(level(q) == home && !q.tp.knobs.n, "TEMP let go: home, and the song holds nothing");
        stop(q);
        const SongKnob k{core::unit::Colour, MoveKind::Colour, engines::colour::LEVEL, (uint8_t)q.ui->sel()};
        ok(low < home && knobNow(q.pj->moves, 0, k, 6, false).from == low &&
               knobNow(q.pj->moves, 0, k, 21, false).from == home,
           "the take has the hold and the way home");
        int line = 9;   // the line it was let go for
        while (line < 20 && !knobNow(q.pj->moves, 0, k, (uint32_t)line, false).leapt) ++line;
        const KnobNow before = knobNow(q.pj->moves, 0, k, (uint32_t)line - 1, false);
        ok(line < 20 && before.leaps && before.from == low && before.to == home,
           "it jumps home on the line it was let go for, line " + std::to_string(line));
        play(q);
        to(q, line - 1);
        bool rests = level(q) == low;
        int blocks = 0;
        while (q.tp.gstep < line) {
            rests = rests && level(q) == low;
            q.seq->process(32, q.sv.now);
            ++blocks;
        }
        ok(rests && blocks > 20 && level(q) == home, "and so it plays: at rest until then");
        stop(q);
    }
    {
        Rig q;
        setUp(q);
        const std::unique_ptr<Project> before(new Project(*q.pj));
        const int lane = q.ui->sel();
        const auto rests = [&](int g) { return (int)q.pj->grounds[g].lanes[lane].rests; };
        for (int i = 0; i < 16; ++i)
            for (int g = 0; g < 2; ++g) laneEd(*q.pj, g, lane).st[i].ov = 1;
        *before = *q.pj;
        rec(q);
        const int thin = knob(q, "THIN");
        to(q, 4);
        q.ui->turn(thin, 6);
        const int at4 = rests(0);
        ok(at4 && !has(q.toast(), "NOT KEPT"), "THIN turns and is kept: " + std::to_string(at4) + " " + q.toast());
        to(q, 12);
        q.ui->turn(thin, 6);
        const int at12 = rests(0);
        q.ui->turn(knob(q, "TEMPO"), 1);
        ok(has(q.toast(), "KNOB IS NOT KEPT"), "TEMPO says it is not in the take: " + q.toast());
        q.sv.now += 3000;
        q.ui->tick();
        q.ui->keyDown(Key::Spare);
        q.ui->turn(knob(q, "SWING"), 1);
        q.ui->keyUp(Key::Spare);
        ok(has(q.toast(), "KNOB IS NOT KEPT"), "nor is SWING: " + q.toast());
        q.pj->bpm = before->bpm;
        q.pj->swing = before->swing;
        to(q, 34);
        ok(!rests(0) && !rests(1), "the next slot's Ground has its own");
        stop(q);
        ok(same(*q.pj, *before) && q.pj->moves.n >= 2,
           "STOP: home, and the turns are in the song: " + std::to_string(q.pj->moves.n));
        for (int i = 0; i < q.pj->moves.n; ++i) {
            const auto& m = q.pj->moves.v[i];
            ok(m.kind == MoveKind::Thin && m.at == lane &&
                   knobWords(*q.pj, SongKnob{m.unit, m.kind, m.index, m.at}).knob == "THIN",
               "each is this lane's THIN");
        }
        play(q);
        to(q, 6);
        q.run(SongKnobs::kRound);
        ok(rests(0) >= at4 - 1 && rests(0) < at12, "played back it is there: " + std::to_string(rests(0)));
        to(q, 20);
        ok(rests(0) == at12, "all of it: " + std::to_string(rests(0)));
        stop(q);
        ok(same(*q.pj, *before), "and home at STOP");
    }
    {
        Rig q;
        setUp(q);
        rowSlotRemove(*q.pj, 1);
        rowSlotRemove(*q.pj, 0);
        const std::unique_ptr<Project> before(new Project(*q.pj));
        rec(q);
        to(q, 6);
        q.ui->turn(lv, -8);
        const int first = level(q);
        q.tp.nextPat = 1;
        to(q, 36);
        q.ui->turn(lv, -8);
        q.ui->turn(en, q.pj->grounds[1].rest ? -1 : 1);
        const int second = level(q);
        q.tp.nextPat = 0;
        to(q, 60);
        ok(q.pj->grounds[1].rest == before->grounds[1].rest, "the Ground's ENERGY went home with it");
        stop(q);
        ok(same(*q.pj, *before) && q.pj->rowLen == 3 && q.pj->moves.n == 3,
           "STOP: the song is made, the knobs are home: " + std::to_string(q.pj->moves.n) + " " + q.toast());
        play(q);
        to(q, 30);
        ok(level(q) == first, "slot 1's knob");
        to(q, 46);
        ok(level(q) == second && q.pj->grounds[1].rest != before->grounds[1].rest, "slot 2's knobs");
        to(q, 60);
        ok(level(q) == second, "and it stays");
        stop(q);
        ok(same(*q.pj, *before), "home");
    }

    {
        Rig q;
        setUp(q);
        q.pj->grounds[1].bars = 1;
        const auto knobOn = [](int i) {
            return i < 10 ? SongKnob{core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)i}
                          : SongKnob{core::unit::Drum, MoveKind::Sound, (uint8_t)(i - 9), 0};
        };
        const auto at = [&](int i) {
            const KnobSpot p = knobSpot(*q.pj, knobOn(i), 0);
            return valueAt(p.at, p.wide);
        };
        for (int l = 0; l < cap::kLanes; ++l)
            if (l >= 8) q.pj->sounds[l].engine = core::unit::Drum;
        for (int i = 0; i < cap::kSongKnobs; ++i) {
            const KnobRange k = knobRange(knobOn(i), engines::paramsOf);
            moveSet(q.pj->moves, moveOf(0, 0, knobOn(i), k.lo));
            moveSet(q.pj->moves, moveOf(0, 31, knobOn(i), k.hi));
        }
        play(q);
        int most = 0, off = 0;
        while (q.tp.playing && q.tp.gstep < 30) {
            int was_[cap::kSongKnobs], moved = 0;
            for (int i = 0; i < cap::kSongKnobs; ++i) was_[i] = at(i);
            const int step = q.tp.gstep;
            q.run(1);
            for (int i = 0; i < cap::kSongKnobs; ++i) moved += at(i) != was_[i];
            if (step > 1 && moved > most) most = moved;
            if (step > 1 && q.tp.gstep != step)
                for (int i = 10; i < cap::kSongKnobs; ++i)
                    off += abs(at(i) -
                               knobNow(q.pj->moves, 0, knobOn(i), (uint32_t)q.tp.gstep,
                                       knobRange(knobOn(i), engines::paramsOf).jumps)
                                   .from) > 1;
        }
        ok(most > 0 && most <= SongKnobs::kInBlock, "a block moves a few: " + std::to_string(most));
        ok(off == 0, "a step reads its engine's knobs where the song has them: " + std::to_string(off) + " late");
        stop(q);
    }

    const uint16_t quiet = [] {
        for (int i = 0; i < kDeckCards; ++i)
            for (int f = 0; f < kDeck[i].nFx; ++f)
                if (kDeck[i].fx(f).what == CardDo::Offset && kDeck[i].fx(f).index == engines::colour::FILTER &&
                    !kDeck[i].fx(f).ramp && kDeck[i].slot != CardSlot::None && !kDeck[i].life)
                    return kDeck[i].id;
        return kNoCard;
    }();
    ok(quiet != kNoCard, "a card that moves FILTER");
    if (quiet != kNoCard) {
        r.pj->moves = MoveList{};
        for (int l = 0; l < 8; ++l) {
            moveSet(r.pj->moves,
                    moveOf(0, 0, SongKnob{core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)l},
                           -900));
            moveSet(r.pj->moves,
                    moveOf(0, 31, SongKnob{core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)l},
                           900));
        }
        const std::unique_ptr<Project> before(new Project(*r.pj));
        play(r);
        to(r, 6);
        r.tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, quiet});
        to(r, 28);
        copyClean(*r.pj, r.tp, r.sv, *copy);
        ok(same(*copy, *before), "a save under a card and the song has the project's own");
        stop(r);
        ok(r.tp.cards.any(), "the hand's card stays on the table");
        r.tp.cards.home(*r.pj);
        ok(same(*r.pj, *before), "the card lifted after the song: the project is as it was");
    }
}

static void testTakeOut() {
    using K = core::LandKind;
    std::unique_ptr<Project> pj(new Project);
    makeNewProject(*pj);
    rowSlotInsert(*pj, 0, 0);
    const auto add = [&](int step, K k, int a, int v) {
        rowEventAdd(*pj, 0, (uint32_t)step, core::Landing{k, core::LandGrid::Step, (uint8_t)a, 0, (uint16_t)v});
    };
    const uint16_t c = cardId("D07"), other = cardId("M01");
    add(0, K::Fill, 1, 0);
    add(1, K::CardLand, 4, c);
    add(2, K::MuteSet, 2, 1);
    add(3, K::Fill, 0, 0);
    add(5, K::CardLift, (int)deckCard(c)->slot, c);
    add(6, K::Fill, 1, 0);
    add(8, K::Fill, 0, 0);
    ok(deckCard(other)->slot != deckCard(c)->slot, "(two places on the table)");
    rowEventTakeOut(*pj, 0);
    ok(pj->nRowEvents == 5 && pj->rowEvents[2].what.kind == K::CardLift && pj->rowEvents[3].what.a == 1,
       "a FILL goes with its own release: " + lines(*pj));
    rowEventTakeOut(*pj, 0);
    ok(pj->nRowEvents == 3 && pj->rowEvents[0].what.kind == K::MuteSet, "a card goes with its lift: " + lines(*pj));
    rowEventTakeOut(*pj, 0);
    ok(pj->nRowEvents == 2, "a mute goes alone: " + lines(*pj));
}
static void testOwnCard() {
    const std::unique_ptr<Project> pj(new Project);
    makeNewProject(*pj);
    const core::Landing l{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, kMintBase + 1};
    ok(landSubject(*pj, l) == -1, "a card the project does not have has no place");
    pj->minted[0].id = kMintBase + 1;
    pj->minted[0].slot = (uint8_t)CardSlot::Where;
    ok(landSubject(*pj, l) == kSubjectCards + (int)CardSlot::Where, "its own card has the place it was made for");
}

// Ahead of its line a tap is written on the step to come, which has sounded by then: it must not sound twice.
static void testTapOnce() {
    for (int into = 0; into < 6; ++into) {   // a sixth of a step at a time
        std::vector<Heard::Hit> world[2];
        for (int rec = 0; rec < 2; ++rec) {
            Rig r;
            makeNewProject(*r.pj);
            r.pj->sounds[0].engine = r.pj->sounds[1].engine = core::unit::Drum;
            Ground& g = r.pj->grounds[0];
            g.rest = EN_PEAK;
            g.bars = 2;
            play::setWorld(g, 0, core::unit::Aftershock);
            g.worlds[0].hear = 0;
            play::tap(g, 1, 0, 0);
            r.home();
            if (rec) r.key(Key::Rec);
            r.key(Key::Play);
            r.to(5);
            r.run(into * 27);
            const size_t from = r.sink.hits.size();
            r.tap(0);
            for (int b = 0; b < 1200; ++b) {
                r.run(1);
                r.ui->tick();
            }
            int taps = 0;
            for (size_t i = from; i < r.sink.hits.size(); ++i) {
                if (r.sink.hits[i].lane == 0) ++taps;
                else world[rec].push_back(r.sink.hits[i]);
            }
            int steps = 0;
            for (int i = 0; i < 16; ++i) steps += stepOn(stepAt(g, 0, i));
            ok(taps == 1 && steps == rec,
               "a tap " + std::to_string(into) + "/6 into its step sounds once" + (rec ? " with REC on" : "") + ": " +
                   std::to_string(taps) + " hits, " + std::to_string(steps) + " steps");
        }
        const auto same = [](const Heard::Hit& a, const Heard::Hit& b) { return a.tick == b.tick && a.vel == b.vel; };
        ok(!world[0].empty() && world[0].size() == world[1].size() &&
               std::equal(world[0].begin(), world[0].end(), world[1].begin(), same),
           "the World that follows the lane answers it, the same with REC on: " + std::to_string(world[0].size()) +
               " and " + std::to_string(world[1].size()));
    }
}

static void testEmptySong() {
    Rig r;
    makeNewProject(*r.pj);
    sanitize(*r.pj);
    r.shiftKey(Key::Lane);
    for (Key k : {Key::Left, Key::Right}) {
        r.sv.now += 5000;
        r.ui->tick();
        r.key(k);
        ok(has(r.toast(), "SONG IS EMPTY"), "an empty song says so: " + r.toast());
    }
    r.sv.now += 5000;
    r.ui->tick();
    r.marked(Key::Clear);
    ok(has(r.toast(), "SONG IS EMPTY"), "the small ring held and three bars too: " + r.toast());
}

static void testGestures() {
    const auto page = [](Rig& r) {
        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
    };
    const auto to = [](Rig& r, int step) {
        while (r.tp.playing && r.tp.gstep < step) {
            r.run(1);
            r.sv.now += 1;
            r.ui->tick();
        }
    };
    const auto make = [&](Rig& r) {   // REC + PLAY on the empty song page
        page(r);
        r.ui->keyDown(Key::Rec);
        r.key(Key::Play);
        r.ui->keyUp(Key::Rec);
        r.run(1);
    };
    const auto moves = [](const Project& a, const Project& b) {
        return a.moves.n == b.moves.n &&
            !memcmp((const void*)a.moves.v, (const void*)b.moves.v, sizeof(SongMove) * a.moves.n);
    };
    {
        Rig r;
        makeFactoryProject(0, *r.pj);
        while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
        rowSlotInsert(*r.pj, 0, 0);
        rowSlotInsert(*r.pj, 1, 1);
        for (int i = 0; i < 6; ++i)
            moveSet(
                r.pj->moves,
                moveOf(i % 2, (uint32_t)i,
                       SongKnob{core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, (uint8_t)i}, -100 * i));
        r.ui->undoing().start();
        const std::unique_ptr<Project> was(new Project(*r.pj));
        page(r);
        r.ui->turn(7, 1);
        r.key(Key::Ok);
        ok(has(r.toast(), "ROUND") && !moves(*r.pj, *was),
           "a Round takes the song's place, and its knob moves: " + r.toast());
        r.key(Key::SongK);
        ok(moves(*r.pj, *was) && r.pj->rowLen == 2, "UNDO brings the song back with its knob moves");
        r.shiftKey(Key::SongK);
        ok(!moves(*r.pj, *was), "and REDO the Round");
    }
    {   // STOP straight after the Ground came round, before the main loop has looked
        Rig r;
        makeFactoryProject(0, *r.pj);
        while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
        r.pj->grounds[0].bars = 1;
        make(r);
        to(r, 14);
        while (r.tp.draft.slots[0].times < 2) r.run(1);
        r.key(Key::Stop);
        r.run(2);
        r.ui->tick();
        ok(r.pj->rowLen == 1 && r.pj->row[0].times == 1,
           "a STOP on the line is once, not twice: " + std::to_string(r.pj->row[0].times));
    }
    {
        Rig r;
        makeFactoryProject(0, *r.pj);
        while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
        make(r);
        to(r, 4);
        const int bars = r.pj->grounds[r.tp.pat].bars;
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        int at = -1;
        for (int i = 0; i < 8; ++i)
            if (has(c[i].label.c_str(), "BARS")) at = i;
        ok(at >= 0, "BARS is on the page");
        r.ui->turn(at, 1);
        ok(r.pj->grounds[r.tp.pat].bars == bars && has(r.toast(), "STOP FIRST"), "BARS waits for STOP: " + r.toast());
    }
}

static void testKnobsInChanges() {
    Rig r;
    makeNewProject(*r.pj);
    r.pj->grounds[0].bars = 2;
    for (int l = 0; l < 8; ++l) {
        r.pj->sounds[l].engine = core::unit::Drum;
        laneEd(*r.pj, 0, l).st[0].ov = 1;
    }
    sanitize(*r.pj);
    rowSlotInsert(*r.pj, 0, 0);
    r.ui->undoing().start();
    const auto to = [&](int step) {
        for (int b = 0; b < 200000 && r.tp.playing && r.tp.gstep < step; ++b) {
            r.run(1);
            if (b % 16 == 0) {
                r.sv.now += 11;
                r.ui->tick();
            }
        }
        r.ui->tick();
    };
    const auto rest = [&] {
        for (int i = 0; i < 80; ++i) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto cell = [&](const char* label, bool value) {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        for (const Cell& x : c)
            if (!strncmp(x.label.c_str(), label, strlen(label)))
                return std::string(value ? x.value.c_str() : x.label.c_str());
        return std::string("?");
    };
    const auto knob = [&](const char* label) {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        for (int i = 0; i < 8; ++i)
            if (!strncmp(c[i].label.c_str(), label, strlen(label))) return i;
        return 0;
    };
    r.shiftKey(Key::Lane);
    r.ui->keyDown(Key::Rec);
    r.ui->keyDown(Key::Play);
    r.ui->keyUp(Key::Play);
    r.ui->keyUp(Key::Rec);
    r.run(1);
    r.home();
    r.tap(5);
    const int lv = knob("LEVEL"), en = knob("ENERGY");
    for (int s = 4; s < 9; ++s) {
        to(s);
        r.ui->turn(lv, -4);
    }
    r.ui->keyDown(Key::Mute);
    r.tap(2);
    r.ui->keyUp(Key::Mute);   // on the bar: step 17
    to(20);
    r.ui->turn(en, r.pj->grounds[0].rest ? -1 : 1);
    to(24);
    r.key(Key::Stop);
    r.run(2);
    r.ui->tick();
    ok(has(r.toast(), "3 CHANGES KEPT"), "a mute and two knobs: " + r.toast());
    r.shiftKey(Key::Lane);
    if (!r.ui->onChanges()) r.key(Key::Spare);
    ok(cell("CHANGE", true) == "4 HERE",
       "CHANGES counts them, and the lane's mute as the song starts (Take::atStart): " + cell("CHANGE", true));
    std::string list;
    int steps[4] = {};
    const std::unique_ptr<Project> was(new Project(*r.pj));
    for (int i = 0; i < 4; ++i) {
        r.ui->turn(knob("CHANGE"), 1);
        const RowItem it = r.ui->rowPicked();
        steps[i] = it.run ? r.pj->moves.v[it.at].step : r.pj->rowEvents[it.at].step;
        list += cell("CHANGE", false) + "=" + cell("CHANGE", true) + " ";
    }
    ok(list == "CHANGE 1/4=SOUND 3 CHANGE 2/4=LANE 6 LEVEL CHANGE 3/4=MUTE 3 CHANGE 4/4=ENERGY " &&
           steps[0] < steps[1] && steps[1] < steps[2] && steps[2] < steps[3],
       "each by its name, in the order they play: " + list);
    const auto same = [&](const Project& p) {
        return !memcmp(&r.pj->moves, &p.moves, sizeof p.moves) &&
            !memcmp(r.pj->rowEvents, p.rowEvents, sizeof p.rowEvents);
    };
    r.ui->turn(knob("CHANGE"), -2);
    const std::string when = cell("WHEN", true);
    r.ui->turn(knob("WHEN"), 2);
    ok(r.pj->moves.v[r.ui->rowPicked().at].step == steps[1] + 2 && cell("WHEN", true) != when &&
           cell("CHANGE", true) == "LANE 6 LEVEL",
       "WHEN moves the whole turn, and it stays picked");
    rest();
    r.key(Key::SongK);
    ok(same(*was), "one UNDO puts it back");
    rest();
    const RowItem level = r.ui->rowPicked();
    ok(level.run, "the LEVEL is still picked");
    const int first = level.at, end = rowRunEnd(was->moves, first), n = was->moves.n;
    r.marked(Key::Clear);
    bool others = r.pj->moves.n == n - (end - first) && r.pj->nRowEvents == was->nRowEvents && r.pj->rowLen == 1;
    for (int i = 0; others && i < r.pj->moves.n; ++i)
        others = !memcmp(&r.pj->moves.v[i], &was->moves.v[i < first ? i : i + end - first], sizeof(SongMove));
    ok(others && has(r.toast(), "LANE 6 LEVEL REMOVED"),
       "the small ring takes that knob's turn out, and the rest of the take is as it was: " + r.toast());
    rest();
    ok(!r.ui->undoing().late(), "and UNDO saw it at once");
    r.key(Key::SongK);
    ok(same(*was), "one UNDO brings it back: " + r.toast());
}

int main() {
    testTake();
    testGestures();
    testKnobs();
    testKnobsInChanges();
    testTapOnce();
    testEmptySong();
    testOwnCard();
    testTakeOut();
    testUndoWhileRecording();
    testNothingLost();
    testPedal();
    testPerformances();
    testRoundLive();
    testKeep();
    testSamplerKnobs();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
