// Takes as they are really made (test_take.cpp has each kind of change alone), and whole performances played back note
// by note.
#include <algorithm>

#include "TakeRig.h"
#include "app/Performers.h"
#include "app/Starters.h"
#include "app/Deck.h"

using namespace takerig;

namespace {

const std::string M = std::to_string((int)core::LandKind::MuteSet), F = std::to_string((int)core::LandKind::Fill),
                  L = std::to_string((int)core::LandKind::CardLand), C = std::to_string((int)core::LandKind::Chord);

void fresh(Rig& r, int starter = 1) {
    makeFactoryProject(starter ? kNewRow - kDemoRow + starter - 1 : 0, *r.pj);
    while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
    r.pj->grounds[0].bars = 2;
    r.ui->undoing().start();
    r.songPage();
}
void withSong(Rig& r, int times) {
    fresh(r);
    rowSlotInsert(*r.pj, 0, 0);
    r.pj->row[0].times = (uint8_t)times;
    r.ui->undoing().start();
}
bool muted(const Rig& r, int lane) { return laneMuted(*r.pj, r.tp, lane); }

}   // namespace

// A change that waits is called off; else the last one goes, from what plays and from the take.
void takerig::testUndoWhileRecording() {
    for (const bool over : {false, true}) {
        const std::string in = over ? "over a song: " : "a song in the making: ";
        Rig r;
        if (over) withSong(r, 4);
        else fresh(r);
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(20);
        r.with(Key::Mute, 2);
        r.to(40);
        r.with(Key::Mute, 3);   // for the bar at 48
        r.key(Key::SongK);
        ok(has(r.toast(), "CALLED OFF: MUTE OF LANE 4") && r.ui->taking() && r.ui->take().count() == 2,
           in + "what waits is called off, and nothing else: " + r.toast());
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: MUTE OF LANE 3") && r.ui->taking() && !muted(r, 2) && muted(r, 1) &&
               r.ui->take().count() == 1,
           in + "then the last change goes: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(has(r.toast(), "REDONE: MUTE OF LANE 3") && muted(r, 2) && r.ui->take().count() == 2,
           in + "REDO brings it back: " + r.toast());
        r.key(Key::SongK);
        r.to(50);
        r.with(Key::Info, 3, true);
        r.to(54);
        r.ui->keyDown(Key::Fill);
        r.to(56);
        r.with(Key::Mute, 4, true);
        r.to(60);
        r.ui->keyUp(Key::Fill);
        r.to(63);
        ok(r.ui->take().count() == 5,
           in + "a chord, a mute and FILL around it: " + std::to_string(r.ui->take().count()));
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: FILL") && r.ui->take().count() == 3,
           in + "FILL goes, press and release: " + r.toast());
        r.key(Key::SongK);
        ok(has(r.toast(), "MUTE OF LANE 5") && !muted(r, 4), in + "the mute under it: " + r.toast());
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: CHORD") && r.ui->take().count() == 1, in + "and the chord: " + r.toast());
        for (int i = 0; i < 3; ++i) r.shiftKey(Key::SongK);
        ok(r.ui->take().count() == 5 && muted(r, 4),
           in + "REDO brings all three back, in order: " + std::to_string(r.ui->take().count()));
        for (int i = 0; i < 2; ++i) r.key(Key::SongK);
        r.to(70);
        r.stop();
        const std::string want = over ? "0:0 " + M + "/1/0; 0:16 " + M + "/1/1; 0:51 " + C + "/3/2; "
                                      : "0:0 " + M + "/1/0; 0:16 " + M + "/1/1; 0:51 " + C + "/3/2; ";
        ok(slots(*r.pj) == (over ? "G1x4 " : "G1x2 ") && lines(*r.pj) == want,
           in + "STOP keeps what is left: " + slots(*r.pj) + lines(*r.pj));
        r.key(Key::SongK);
        ok(has(r.toast(), "SONG TAKE") && !r.pj->nRowEvents && r.pj->rowLen == (over ? 1 : 0),
           in + "and after STOP one UNDO takes back all of it: " + r.toast());
    }
    {
        Rig r;
        withSong(r, 4);
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(20);
        r.home();
        r.ui->turn(0, 5);
        r.key(Key::SongK);
        ok(!has(r.toast(), "MUTE") && muted(r, 1) && r.ui->take().count() == 1,
           "a knob turned since goes first: " + r.toast());
        r.key(Key::SongK);
        ok(!muted(r, 1) && !r.ui->take().count() && r.ui->taking(), "then the mute: " + r.toast());
    }
    for (const bool over : {false, true}) {
        const std::string in = over ? "over a song, " : "in the making, ";
        Rig r;
        if (over) withSong(r, 4);
        else fresh(r);
        const std::unique_ptr<Project> own(new Project(*r.pj));
        const int lane = r.ui->sel();
        const auto differ = [&] {
            int n = 0;
            for (int i = 0; i < cap::kColourParams; ++i)
                n += r.pj->sounds[lane].colour[i] != own->sounds[lane].colour[i];
            return n;
        };
        const auto turn = [&](int enc) {
            for (int i = 0; i < 3; ++i) {
                r.ui->turn(enc, 3);
                r.to(r.tp.gstep + 1);
            }
        };
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(17);
        r.home();
        r.key(viewOf(Place::Colour).key);
        ok(r.ui->taking(), in + "recording");
        turn(0);
        ok(differ() == 1, in + "a knob is turned: " + std::to_string(differ()));
        const Project one = *r.pj;
        r.sv.now += 3000;
        r.ui->tick();
        turn(1);
        ok(differ() == 2, in + "and another");
        r.key(Key::SongK);
        ok(!memcmp(&one.sounds, &r.pj->sounds, sizeof one.sounds) && has(r.toast(), "UNDONE"),
           in + "UNDO takes the second turn back, all of it: " + r.toast());
        r.key(Key::SongK);
        ok(differ() == 0 && muted(r, 1), in + "then the first: " + r.toast());
        r.key(Key::SongK);
        ok(!muted(r, 1), in + "then the mute: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(muted(r, 1) && differ() == 0, in + "REDO: the mute");
        r.shiftKey(Key::SongK);
        ok(!memcmp(&one.sounds, &r.pj->sounds, sizeof one.sounds), in + "the first knob: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(differ() == 2, in + "the second");
        r.key(Key::SongK);
        r.to(40);
        r.stop();
        ok(differ() == 0 && r.pj->moves.n, in + "at STOP it is home, and the song has a knob");
        int knobs = 0;
        for (int i = 0; i < r.pj->moves.n; ++i)
            knobs += !i || !(knobOf(r.pj->moves.v[i]) == knobOf(r.pj->moves.v[i - 1]));
        ok(knobs == 1, in + "the one that was not undone: " + std::to_string(knobs));
        r.key(Key::SongK);
        ok(!r.pj->moves.n, in + "after STOP one UNDO takes back all of it: " + r.toast());
    }
    {
        Rig r;
        withSong(r, 4);
        const int lane = r.ui->sel();
        const SongKnob k{core::unit::Colour, MoveKind::Colour, 0, (uint8_t)lane};
        moveSet(r.pj->moves, moveOf(0, 0, k, 10));
        moveSet(r.pj->moves, moveOf(0, 60, k, 70));
        r.ui->undoing().start();
        const auto at = [&](const Rig& q) { return (int)q.pj->sounds[lane].colour[0]; };
        const int home = at(r);
        r.rec();
        r.to(20);
        const int song = at(r);
        r.home();
        r.key(viewOf(Place::Colour).key);
        r.ui->turn(0, -9);
        r.to(24);
        ok(song >= 28 && song <= 32 && at(r) < song,
           "the hand takes a knob from the song: " + std::to_string(song) + ", " + std::to_string(at(r)));
        r.key(Key::SongK);
        r.to(30);
        ok(at(r) >= 38 && at(r) <= 42,
           "UNDO: the song has it again, where it would be by now: " + std::to_string(at(r)));
        r.shiftKey(Key::SongK);
        r.to(34);
        ok(at(r) < song, "REDO: the hand's: " + std::to_string(at(r)));
        r.key(Key::SongK);
        r.stop();
        ok(at(r) == home && r.pj->moves.n == 2, "undone and stopped, the song is as it was, and the sound is home");
    }
    {
        Rig r;
        withSong(r, 4);
        rowEventAdd(*r.pj, 0, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1});
        r.ui->undoing().start();
        r.rec();
        r.to(4);
        r.with(Key::Mute, 2, true);
        r.to(8);
        ok(!muted(r, 2) && r.ui->take().count() == 1, "the hand opens a lane the song has muted");
        r.key(Key::SongK);
        ok(muted(r, 2) && !r.ui->take().count(), "UNDO: the song's mute is back: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(!muted(r, 2) && r.ui->take().count() == 1, "REDO: open again: " + r.toast());
        r.stop();
        ok(lines(*r.pj) == "0:0 " + M + "/2/1; 0:5 " + M + "/2/0; ", "and that is the take: " + lines(*r.pj));
    }
    {
        Rig r;
        fresh(r);
        r.pj->hand[0] = cardId("D07");
        r.ui->undoing().start();
        r.rec();
        r.to(3);
        r.with(Key::Glob, 0, true);
        r.to(8);
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("D07") && r.ui->take().count() == 1, "a card in a take");
        r.key(Key::SongK);
        ok(r.tp.cards.idAt(CardSlot::What) == kNoCard && !r.ui->take().count() && r.ui->taking(),
           "UNDO lifts it, and the recording goes on: " + r.toast());
    }
    {
        Rig r;
        withSong(r, 4);
        dealStarter(*r.pj, cardId("S08"), 0, true);
        r.pj->hand[0] = cardId("M30");
        r.ui->undoing().start();
        r.rec();
        r.to(1);
        r.with(Key::Glob, 0, true);
        r.to(3);
        const auto drums = [](const Rig& q, long from) {
            std::string v;
            for (const Heard::Hit& h : q.sink.hits)
                if (h.tick >= from && h.tick < 48 * cap::kTicksPerStep &&
                    CardTable::drumLane(*q.pj, q.pj->grounds[0], kSelLane, h.lane))
                    v += std::to_string(h.tick) + "/" + std::to_string(h.lane) + " ";
            return v;
        };
        r.to(16);
        int on = 0, off = 0;   // by whether the new phrase has one there
        for (const Heard::Hit& h : r.sink.hits) {
            // a hit may start before its line
            const int step = (int)(h.tick / cap::kTicksPerStep),
                      next = (int)((h.tick + cap::kTicksPerStep / 4) / cap::kTicksPerStep);
            if (step < 5 || step > 15 || !CardTable::drumLane(*r.pj, r.pj->grounds[0], r.ui->sel(), h.lane)) continue;
            const Phrase* p = phraseAt(*r.pj, r.pj->grounds[0].lanes[h.lane].phrase);
            (p && (stepOn(p->steps[step % p->len]) || stepOn(p->steps[next % p->len])) ? on : off)++;
        }
        ok(r.tp.cards.any() && on > 4 && !off,
           "the new drums play before the next bar line: " + std::to_string(on) + " hits of theirs, " +
               std::to_string(off) + " not");
        r.to(50);
        r.stop();
        const std::string made = drums(r, 5 * cap::kTicksPerStep);
        r.rest(100);
        ok(!r.tp.cards.any() && r.pj->nRowEvents == 1,
           "the take is the card, and it went home with it: " + lines(*r.pj));
        Rig q;
        *q.pj = *r.pj;
        q.ui->undoing().start();
        q.songPage();
        q.key(Key::Play);
        q.to(50);
        const std::string again = drums(q, 5 * cap::kTicksPerStep);
        ok(made.size() && made == again,
           "played back, the same beat: " + made.substr(0, 90) + "| " + again.substr(0, 90));
        q.stop();
        ok(!memcmp(q.pj->grounds, r.pj->grounds, sizeof q.pj->grounds), "and at STOP the old beat is back");
    }
    {   // what is older than the song being made stays: a slot put back under it would be another song
        Rig r;
        withSong(r, 2);
        r.shiftKey(Key::Clear);
        while (r.pj->rowLen) {
            r.sv.now += 2000;
            r.ui->tick();
            r.marked(Key::Clear);
        }
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(20);
        r.key(Key::SongK);
        r.key(Key::SongK);
        ok(has(r.toast(), "STOP FIRST") && !r.pj->rowLen && r.ui->draft() && r.tp.playing,
           "UNDO stops where the recording began: " + r.toast());
        r.to(40);
        r.stop();
        ok(r.pj->rowLen == 1, "and the song is made: " + slots(*r.pj));
    }
}

// A knob the hand takes from the pedal goes home at STOP to where the pedal had it from.
void takerig::testPedal() {
    Rig r;
    withSong(r, 4);
    r.home();
    r.ui->keyDown(Key::StepK);
    r.key(viewOf(Place::Colour).key);
    r.ui->turn(0, 6);
    r.ui->keyUp(Key::StepK);
    r.rest(300);
    r.songPage();
    const int lane = r.ui->sel();
    int knob = -1;
    const std::unique_ptr<Project> own(new Project(*r.pj));
    r.pedal(127);
    for (int i = 0; i < cap::kColourParams; ++i)
        if (r.pj->sounds[lane].colour[i] != own->sounds[lane].colour[i]) knob = i;
    ok(knob >= 0, "the pedal moves a knob of COLOUR");
    if (knob < 0) return;
    const auto at = [&](const Rig& q) { return (int)q.pj->sounds[lane].colour[knob]; };
    const int home = own->sounds[lane].colour[knob], away = at(r);
    r.pedal(0);
    r.rest(300);
    ok(at(r) == home, "and at its rest it is home");
    r.rec();
    r.to(8);
    r.pedal(127);
    r.to(20);
    r.pedal(0);
    r.to(40);
    r.stop();
    ok(at(r) == home && r.pj->moves.n >= 2, "a take of it: " + std::to_string(r.pj->moves.n) + " moves");
    Rig q;
    *q.pj = *r.pj;
    q.ui->undoing().start();
    q.songPage();
    q.key(Key::Play);
    q.to(16);
    const int down = at(q);
    q.to(30);
    const int up = at(q);
    ok(down == away && up == home,
       "played back it goes there and comes home: " + std::to_string(down) + ", " + std::to_string(up));
    q.stop();
    ok(at(q) == home, "and at STOP it is home");
    {   // the pedal parked on the knob the song has: neither value is an edit
        const std::unique_ptr<Project> clean(new Project(*q.pj));
        q.home();
        q.ui->keyDown(Key::StepK);
        q.key(viewOf(Place::Colour).key);
        q.ui->turn(0, -6);
        q.ui->keyUp(Key::StepK);
        q.rest(300);
        q.songPage();
        q.key(Key::Play);
        q.to(12);
        const int song = at(q);
        q.pedal(90);
        const int parked = at(q);
        ok(q.tp.knobs.n && parked != song,
           "the pedal over the song's value: " + std::to_string(song) + ", " + std::to_string(parked));
        q.with(Key::Mute, 2);
        q.to(18);
        q.key(Key::SongK);
        q.to(20);
        ok(at(q) == parked && !q.pj->sounds[1].mute,
           "UNDO takes the mute back and leaves the pedal where it is: " + std::to_string(at(q)));
        q.shiftKey(Key::SongK);
        q.to(22);
        q.key(Key::SongK);
        q.to(24);
        q.pedal(0);
        q.to(26);
        q.stop();
        q.rest(300);
        ok(!memcmp(q.pj->sounds, clean->sounds, sizeof q.pj->sounds),
           "and all is home at the end: " + std::to_string(at(q)) + ", not " + std::to_string(home));
        ok(!memcmp(q.pj->grounds, clean->grounds, sizeof q.pj->grounds), "the Grounds too");
    }
    r.rec();
    r.to(8);
    r.pedal(127);
    r.to(12);
    r.home();
    r.key(viewOf(Place::Colour).key);
    r.ui->turn(0, -1);
    r.to(16);
    r.pedal(0);
    r.to(20);
    ok(at(r) != home, "the hand has it now, and the pedal leaves it there");
    r.stop();
    ok(at(r) == home,
       "at STOP it is where the player had it: " + std::to_string(at(r)) + ", not " + std::to_string(away));
}

// A pedal left part way holds TEMP, and UNDO waits for it.
void takerig::testNothingLost() {
    const auto parked = [](Rig& r) {
        r.home();
        r.ui->keyDown(Key::StepK);
        for (int i = 0; i < 8; ++i) r.ui->turn(i, 6);
        r.ui->keyUp(Key::StepK);
        r.rest(300);
        r.songPage();
    };
    const std::string take = "0:0 " + M + "/1/0; 0:16 " + M + "/1/1; ";
    {
        Rig r;
        fresh(r);
        parked(r);
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(20);
        r.pedal(60);
        r.to(40);
        r.stop();
        ok(slots(*r.pj) == "G1x2 " && lines(*r.pj) == take,
           "the pedal half way, STOP: the song is made: " + slots(*r.pj) + lines(*r.pj));
        r.rec();
        r.to(8);
        r.pedal(0);
        r.to(12);
        r.stop();
        ok(lines(*r.pj) == take, "REC + PLAY again keeps it: " + lines(*r.pj));
    }
    {
        Rig r;
        withSong(r, 2);
        parked(r);
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(20);
        r.pedal(60);
        r.to(1000);
        ok(!r.tp.playing, "the song has ended");
        r.rec();
        r.to(8);
        r.pedal(0);
        r.stop();
        ok(lines(*r.pj) == take, "the take of the run before is in the song: " + lines(*r.pj));
    }
    for (const bool over : {false, true}) {
        Rig r;
        if (over) withSong(r, 4);
        else fresh(r);
        r.rec();
        r.to(3);
        r.with(Key::Mute, 1);
        r.to(40);
        r.key(Key::File);
        r.shiftKey(Key::Ok);
        const bool saved = has(r.toast(), "SAVED");
        ok(saved && lines(*r.pj) == take && r.pj->rowLen == 1,
           std::string(over ? "over a song" : "in the making") + ", a save: what is recorded is in it: " + r.toast() +
               " " + slots(*r.pj) + lines(*r.pj));
        ok(r.tp.playing, "and it plays on");
    }
}

namespace {

// hand: a bit a card (1: the one kept from TEMP)
enum : unsigned { kMutes = 1, kHand = 2, kChords = 4, kFill = 8, kGround = 16 };
struct Mix {
    const char* name;
    unsigned does, hand;
};
const Mix kMixes[] = {
    {"mutes", kMutes, 0},
    {"mutes, Grounds", kMutes | kGround, 0},
    {"FILL", kFill, 0},
    {"FILL, Grounds", kFill | kGround, 0},
    {"chords", kChords, 0},
    {"chords, Grounds", kChords | kGround, 0},
    {"M23", kHand, 2},
    {"M24", kHand, 4},
    {"M25", kHand, 8},
    {"M26", kHand, 16},
    {"M27", kHand, 32},
    {"M17", kHand, 64},
    {"M17, D07", kHand, 192},
    {"D07", kHand, 128},
    {"a card of one's own", kHand, 1},
    {"a card of one's own, Grounds", kHand | kGround, 1},
    {"harmony, Grounds", kHand | kGround, 62},
    {"harmony, chords", kHand | kChords, 62},
    {"harmony", kHand, 62},
    {"all cards", kHand, 255},
    {"everything", kMutes | kHand | kChords | kFill | kGround, 255},
};
const char* const kCards[] = {"M23", "M24", "M25", "M26", "M27", "M17", "D07"};

void perform(const Mix& mix, int starter, uint32_t dice, bool over) {
    const std::string name = std::string(mix.name) + (over ? ", over a song: " : ", a song made: ");
    const auto roll = [&](int n) {
        dice ^= dice << 13;
        dice ^= dice >> 17;
        dice ^= dice << 5;
        return (int)(dice % (uint32_t)n);
    };
    Rig r;
    makeFactoryProject(starter ? kNewRow - kDemoRow + starter - 1 : 0, *r.pj);
    while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
    for (int g = 1; g < 3; ++g) dealStarter(*r.pj, kStarters[roll(kStarterCount)].card, g, false);
    for (int g = 0; g < 3; ++g) {
        Ground& at = r.pj->grounds[g];
        at.bars = (uint8_t)clampi(at.bars + (roll(2) ? 1 : -1), 1, 4);
        if (roll(2)) at.bpm = (uint16_t)(90 + roll(60));
    }
    r.ui->undoing().start();
    r.home();
    r.ui->keyDown(Key::StepK);
    r.key(Key::Mixer);
    r.ui->turn(0, -9);
    r.ui->turn(1, 7);
    r.key(Key::Glob);
    r.key(Key::Ok);
    r.ui->keyUp(Key::StepK);
    r.rest(700);
    ok(r.pj->minted[0].id != 0, name + "a card is kept from TEMP");
    r.pj->hand[0] = r.pj->minted[0].id;
    for (int i = 0; i < 7; ++i) r.pj->hand[i + 1] = cardId(kCards[i]);
    if (over)
        for (int s = 0; s < 3; ++s) {
            rowSlotInsert(*r.pj, s, s);
            r.pj->row[s].times = (uint8_t)(s == 1 ? 1 : 2);
        }
    r.ui->undoing().start();
    r.songPage();
    for (int i = 0; i < 3; ++i) r.key(Key::Up);
    const std::unique_ptr<Project> home(new Project(*r.pj));
    int total = 0;
    for (int s = 0; s < r.pj->rowLen; ++s) total += (int)rowSlotSteps(*r.pj, s);

    if (!over && (mix.does & kHand) && roll(2)) r.with(Key::Glob, 1 + roll(7));
    r.sink.hits.clear();
    r.rec();
    const int end = over ? total - 40 : 220 + roll(100);   // what waits for a bar after the end is not the song's
    bool fill = false;
    int last = 0;
    for (int s = 2; s < end; s += 3 + roll(14)) {
        r.to(s);
        last = s;
        const int what = roll(9), lane = roll(10);
        const bool now = roll(3) == 0;
        if (what < 3) {
            if (mix.does & kMutes) r.with(Key::Mute, lane, now);
        } else if (what < 6) {
            if (mix.does & kHand && mix.hand >> (lane % 8) & 1) r.with(Key::Glob, lane % 8, now);
        } else if (what == 6) {
            if (mix.does & kChords) r.with(Key::Info, lane % 7, now);
        } else if (what == 7) {
            if (mix.does & kFill) {
                fill = !fill;
                if (fill) r.ui->keyDown(Key::Fill);
                else r.ui->keyUp(Key::Fill);
            }
        } else if (mix.does & kGround && !over) r.with(Key::Lane, lane % 3);
    }
    if (fill) r.ui->keyUp(Key::Fill);   // held into STOP it ends on its bar line: test_take.cpp
    r.to(last + 18);
    r.stop();
    r.rest(2000);
    std::vector<Heard::Hit> heard = r.sink.hits;
    const std::string song = slots(*r.pj) + lines(*r.pj);

    Rig q;
    const std::unique_ptr<Project> clean(new Project), scratch(new Project);
    copyClean(*r.pj, r.tp, r.sv, *clean);
    MemSink file;
    writeProject(*clean, file, r.lib.get());
    MemSource src(file.bytes);
    int missing = 0;
    ok(readProject(src, *scratch, *q.pj, q.lib.get(), &missing) && slots(*q.pj) + lines(*q.pj) == song,
       name + "the file has the song");
    q.ui->undoing().start();
    q.songPage();
    q.key(Key::Play);
    q.to(last + 1);
    q.stop();
    const auto again = [&](Rig& at) {
        at.sink.hits.clear();
        at.songPage();
        while (at.ui->rowCursor()) at.key(Key::Up);
        at.key(Key::Play);
        at.to(last + 1);
        at.stop();
        at.rest(2000);
        return at.sink.hits;
    };
    const auto cut = [&](std::vector<Heard::Hit> v) {
        v.erase(std::remove_if(v.begin(), v.end(),
                               [&](const Heard::Hit& h) { return h.tick >= (long)last * cap::kTicksPerStep; }),
                v.end());
        std::sort(v.begin(), v.end());
        return v;
    };
    heard = cut(heard);
    const auto same = [&](std::vector<Heard::Hit> back, const char* what) {
        std::vector<Heard::Hit> differ;
        back = cut(back);
        std::set_symmetric_difference(heard.begin(), heard.end(), back.begin(), back.end(), std::back_inserter(differ));
        ok(!heard.empty() && differ.empty(),
           name + what + " it is what was heard: " + std::to_string(differ.size()) + " notes differ" +
               (differ.empty() ? ""
                               : ", the first at step " + std::to_string(differ[0].tick / cap::kTicksPerStep) +
                        " on lane " + std::to_string(differ[0].lane + 1)) +
               "; " + song);
    };
    same(q.sink.hits, "saved, loaded and played");
    q.rest(2000);
    same(again(q), "played a second time after loading");
    same(again(r), "played again where it was recorded");
    same(again(r), "and a third time there");

    for (int n = 0; r.ui->undoing().undos() && n < 400; ++n) {
        r.key(Key::SongK);
        r.rest(30);
    }
    refreshIdle(*r.pj);
    refreshIdle(*home);
    r.pj->ampHeld = home->ampHeld;
    ok(slots(*r.pj) == slots(*home) && !r.pj->nRowEvents &&
           !memcmp(r.pj->grounds, home->grounds, sizeof home->grounds) &&
           !memcmp(r.pj->sounds, home->sounds, sizeof home->sounds) && r.pj->key == home->key &&
           r.pj->scale == home->scale,
       name + "UNDO gives back the project from before");
    for (int n = 0; r.ui->undoing().redos() && n < 400; ++n) {
        r.shiftKey(Key::SongK);
        r.rest(30);
    }
    ok(slots(*r.pj) + lines(*r.pj) == song, name + "REDO gives back the song");
}

}   // namespace

void takerig::testPerformances() {
    int i = 0;
    for (const Mix& m : kMixes)
        for (const bool over : {false, true}) {
            perform(m, 1 + i % kStarterCount, 77u + (uint32_t)i * 7919u, over);
            ++i;
        }
}
