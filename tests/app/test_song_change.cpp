// A song chosen while another plays (app/SongSwap.h): the new one starts on the old one's bar line, no step line passes
// without its hits, and each song keeps what is its own.
#include <stdio.h>
#include <string.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
#include "ToRow.h"
#include "midi/ControlMap.h"
#include "app/SongNames.h"
#include "app/Deck.h"
#include "app/Model.h"
#include "app/Row.h"
#include "app/Kit.h"
#include "app/KitSwap.h"
#include "app/Deck.h"
#include "app/Performers.h"
#include "app/Starters.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/SongMoves.h"
#include "app/SongSwap.h"
#include "app/Ui.h"
#include "audio/Loudness.h"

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
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
// a name of its own (app/SongNames.h), not the firmware's
static bool madeUp(const std::string& name) { return has(name, " ") && !nameOfFirmware(name.c_str()); }

// Lanes that started a note, by step line.
struct Heard : NoteSink {
    const Transport* tp = nullptr;
    std::vector<uint16_t> lanes = std::vector<uint16_t>(4096, 0);
    int32_t noteOn(const NoteStart& n, int) override {
        if (tp->gstep >= 0 && tp->gstep < (int)lanes.size()) lanes[(size_t)tp->gstep] |= (uint16_t)(1u << n.lane);
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

static constexpr int kOld = 0, kNew = 1;   // the lane each song plays on every step

// Song `which`: its lane hits every step; its name, a Ground further on and its row differ too.
static void makeSong(Project& pj, int which) {
    makeNewProject(pj);
    snprintf(pj.name, sizeof pj.name, which == kOld ? "OLD ONE" : "NEW ONE");
    for (int g = 0; g < 4; ++g) {
        pj.grounds[g].bars = 2;
        auto a = laneEd(pj, g, which);
        for (auto s : a.st) s.ov = 1;
    }
    pj.sounds[which].engine = core::unit::Drum;
    pj.sounds[5].params[3] = (int16_t)(which == kOld ? 40 : 90);
    pj.key = which == kOld ? 0 : 7;
    pj.bpm = (uint16_t)(which == kOld ? 120 : 90);
    laneEd(pj, 9, 3).st[4].ov = 1;
    pj.grounds[9].bars = (uint8_t)(which == kOld ? 1 : 3);
    rowSlotInsert(pj, 0, which == kOld ? 1 : 2);
}

struct Rig {
    std::unique_ptr<Project> pj{new Project}, other{new Project}, made{new Project};
    Transport tp;
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    Heard sink;
    std::unique_ptr<Ui> ui;
    std::unique_ptr<Sequencer> seq;
    Rig() {
        makeSong(*made, kNew);
        ok(sv.saveSlot(3, *made), "(the new song is on the card)");
        int missing = 0;
        ok(sv.loadSlot(3, *made, missing), "(and reads back)");   // what a file does not keep is not compared
        makeSong(*pj, kOld);
        tp.song.other = other.get();
        sv.leftFrom = other.get();
        sv.leftEvery = 1;
        sink.tp = &tp;
        ui.reset(new Ui(*pj, tp, *lib, sv));
        seq.reset(new Sequencer(*pj, tp, sink));
        ui->undoing().start();
    }
    ~Rig() { ok(sv.leftTorn == 0, "a song that left is kept as it was at one moment"); }
    std::string toast() {
        const char* t = ui->toast();
        return t ? t : "";
    }
    void block() {
        seq->process(32, sv.now);
        sv.now += 1;
        ui->tick();
    }
    void play(int ground = 0) {
        tp.pat = (uint8_t)ground;
        tp.pstep = 0;
        tp.gstep = -1;
        tp.playGen = tp.playGen + 1;
        tp.playing = 1;
    }
    void to(int step) {
        for (int b = 0; b < 2000000 && tp.playing && tp.gstep < step; ++b) block();
    }
    void load(int slot) {
        tp.wires.set(app::Wire::SongChange, 1);
        midi::Control c;
        c.what = midi::Ctl::LoadSlot;
        c.index = (uint8_t)slot;
        c.value = 0;
        ui->midiControl(c);
    }
    void readsIn() {   // the chosen song, if it is read a part a pass
        for (int b = 0; b < 100 && HostServices::songParts && !sv.songWaiting; ++b) block();
    }
    bool all(int from, int to, int which) const {
        for (int g = from; g < to; ++g)
            if ((sink.lanes[(size_t)g] & 3u) != (1u << which)) {
                printf("   step %d heard lanes %x\n", g, sink.lanes[(size_t)g]);
                return false;
            }
        return true;
    }
    bool isNew() const {
        const Project &a = *pj, &b = *made;
        return !strcmp(a.name, b.name) && a.key == b.key && a.bpm == b.bpm &&
            !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
            !memcmp((const void*)&a.fx, (const void*)&b.fx, sizeof a.fx) &&
            !memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof a.grounds) &&
            !memcmp((const void*)a.row, (const void*)b.row, sizeof a.row) && a.rowLen == b.rowLen &&
            !memcmp((const void*)&a.moves, (const void*)&b.moves, sizeof a.moves);
    }
};

static void turnBack(Rig& r, bool playing, bool again);

static void testHalves() {
    std::unique_ptr<Project> a(new Project), b(new Project), a0(new Project), b0(new Project);
    makeSong(*a, kOld);
    makeSong(*b, kNew);
    *a0 = *a;
    *b0 = *b;
    const SongNeed line = songswap::needs(*a, *b, 0);
    const size_t first = songswap::first(*a, *b, 0, false, line);
    for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*a, *b, i, 0, false, line);
    {
        std::unique_ptr<Project> c(new Project), d(new Project);
        *c = *a0;
        *d = *b0;
        c->moves.n = 700;
        d->moves.n = 3;
        c->nRowEvents = 5;
        d->nRowEvents = 128;
        for (int i = 0; i < cap::kSongMoves; ++i)
            c->moves.v[i].step = (uint16_t)i, d->moves.v[i].step = (uint16_t)(i + 7);
        for (int i = 0; i < cap::kRowEvents; ++i)
            c->rowEvents[i].step = (uint16_t)i, d->rowEvents[i].step = (uint16_t)(i + 9);
        const std::unique_ptr<Project> c0(new Project(*c)), d0(new Project(*d));
        const SongNeed need = songswap::needs(*c, *d, 2);
        const size_t plain = songswap::first(*c, *d, 2, false, need);
        songswap::first(*c, *d, 2, false, need);
        const size_t with = songswap::first(*c, *d, 2, true, need);
        for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*c, *d, i, 2, true, need);
        c->idle = d0->idle;
        c->ampHeld = d0->ampHeld;
        d->idle = c0->idle;
        d->ampHeld = c0->ampHeld;
        ok(!memcmp((const void*)c.get(), (const void*)d0.get(), sizeof(Project)) &&
               !memcmp((const void*)d.get(), (const void*)c0.get(), sizeof(Project)),
           "and whole with the row in the interrupt's half");
        ok(with - plain == sizeof c->row + 128 * sizeof(RowEvent) + sizeof c->rowKits + 4,
           "the row adds its slots, the changes in use, its kit names and its counts to the interrupt's half, and no knob move: " +
               std::to_string(with - plain));
    }
    a->idle = b0->idle;
    a->ampHeld = b0->ampHeld;
    b->idle = a0->idle;
    b->ampHeld = a0->ampHeld;
    ok(!memcmp((const void*)a.get(), (const void*)b0.get(), sizeof(Project)) &&
           !memcmp((const void*)b.get(), (const void*)a0.get(), sizeof(Project)),
       "the two halves exchange two songs whole");
    {   // the line brings the phrases the first Ground plays, the main loop the rest
        std::unique_ptr<Project> c(new Project), d(new Project);
        *c = *a0;
        *d = *b0;
        for (int i = 0; i < cap::kProjectPhrases; ++i)
            c->phrases[i].id = (uint16_t)(100 + i), c->phrases[i].len = 16, d->phrases[i].id = (uint16_t)(200 + i),
            d->phrases[i].len = 8;
        for (int i = 0; i < kSliceMaps; ++i)
            c->slices[i].sample = (int16_t)(40 + i), d->slices[i].sample = (int16_t)(60 + i);
        for (int i = 0; i < kLoopFits; ++i)
            c->loops[i].sample = (int16_t)(40 + i), d->loops[i].sample = (int16_t)(60 + i / 2);
        for (int l = 0; l < cap::kLanes; ++l) d->grounds[0].lanes[l].phrase = d->grounds[1].lanes[l].phrase = 0;
        d->grounds[0].lanes[3].phrase = 205;
        d->grounds[1].lanes[3].phrase = 209;
        for (auto& s : d->sounds) s.engine = core::unit::Drum;
        d->sounds[1].engine = core::unit::Sampler;
        d->sounds[1].params[0] = 62;   // a step locks another sample
        d->grounds[0].nLocks = 1;
        d->grounds[0].locks[0] = {(uint16_t)(1 * cap::kMaxSteps + 4), lockKey(PG_SMP, 0), 0, 70};
        const std::unique_ptr<Project> c0(new Project(*c)), d0(new Project(*d));
        const SongNeed need = songswap::needs(*c, *d, 0);
        ok(need.phrases == 1u << 5, "the first Ground's own: the phrase a lane of it plays, and not another Ground's");
        const SongNeed whole = songswap::needs(*c, *d, 0, true);
        const size_t all = songswap::first(*c, *d, 0, false, whole);
        songswap::first(*c, *d, 0, false, whole);
        const size_t some = songswap::first(*c, *d, 0, false, need);
        ok(all - some == 15 * sizeof(Phrase),
           "and the line brings that one alone: " + std::to_string(all - some) + " bytes fewer");
        ok(c->phrases[5].id == 205 && c->slices[2].sample == 62 && c->phrases[9].id == 109,
           "it is there on the line with every slice map, the other phrases not yet");
        songswap::rest(*c, *d, 0, 0, false, need);
        ok(c->phrases[9].id == 209,
           "the others are in with the main loop's first piece, before a Ground that plays them can come");
        for (int i = 1; i < songswap::kRestPieces; ++i) songswap::rest(*c, *d, i, 0, false, need);
        c->idle = d0->idle;
        c->ampHeld = d0->ampHeld;
        d->idle = c0->idle;
        d->ampHeld = c0->ampHeld;
        ok(!memcmp((const void*)c.get(), (const void*)d0.get(), sizeof(Project)) &&
               !memcmp((const void*)d.get(), (const void*)c0.get(), sizeof(Project)),
           "and the two songs are whole");
    }
    for (const bool row : {false, true}) {
        std::unique_ptr<Project> c(new Project), d(new Project);
        *c = *a0;
        *d = *b0;
        for (int i = 0; i < cap::kProjectPhrases; i += 2)
            c->phrases[i].id = (uint16_t)(100 + i), d->phrases[i + 1].id = (uint16_t)(200 + i);
        for (int i = 0; i < kSliceMaps; i += 3)
            c->slices[i].sample = (int16_t)(40 + i), d->slices[kSliceMaps - 1 - i].sample = (int16_t)(60 + i);
        for (int i = 0; i < kLoopFits; i += 5) d->loops[i].sample = (int16_t)(40 + i);
        c->nRowEvents = 9;
        d->nRowEvents = 4;
        for (int i = 0; i < cap::kRowEvents; ++i)
            c->rowEvents[i].step = (uint16_t)i, d->rowEvents[i].step = (uint16_t)(i + 9);
        const std::unique_ptr<Project> c0(new Project(*c)), d0(new Project(*d));
        SongNeed need = songswap::needs(*c, *d, 2);
        need.phrases = 0x0F;
        ok(songswap::first(*c, *d, 2, row, need) > 0, "the line brings something");
        for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*c, *d, i, 2, row, need);
        c->idle = d0->idle;
        c->ampHeld = d0->ampHeld;
        d->idle = c0->idle;
        d->ampHeld = c0->ampHeld;
        ok(!memcmp((const void*)c.get(), (const void*)d0.get(), sizeof(Project)) &&
               !memcmp((const void*)d.get(), (const void*)c0.get(), sizeof(Project)),
           "and the two change places whole");
    }
    {
        Project& p = *a;
        p.rowLen = 0;
        p.row[0].ground = 3;
        ok(songswap::startOf(p).ground == 0 && !songswap::startOf(p).row,
           "a song with no row starts on its first Ground");
        p.rowLen = 1;
        ok(songswap::startOf(p).ground == 3 && songswap::startOf(p).row, "one with a row on its first slot's");
    }
    ok(first < 8 * 1024, "the interrupt's half of two ordinary songs is under 8 KB: " + std::to_string(first));
    {
        std::unique_ptr<Project> c(new Project(*a0)), d(new Project(*b0));
        Ground &was = c->grounds[1], &comes = d->grounds[1];
        for (int l = 0; l < cap::kLanes; ++l) {
            comes.lanes[l].len = (uint8_t)(4 + 6 * l);
            was.lanes[l].len = 16;
        }
        for (int i = 0; i < cap::kGroundSteps; ++i) was.steps[i].vel = 11, comes.steps[i].vel = 22;
        comes.nLocks = 0;
        for (int i = 0; i < 30; ++i) setLock(comes, stepPos(9, i), lockKey(PG_SMP, 0), (int16_t)(i + 1));
        const SongNeed need = songswap::needs(*c, *d, 1);
        songswap::first(*c, *d, 1, false, need);
        bool there = was.nLocks == 30, later = true;
        for (int l = 0; l < cap::kLanes; ++l)
            for (int i = 0; i < cap::kMaxSteps; ++i)
                (i < 4 + 6 * l ? there : later) &= stepAt(was, l, i).vel == (i < 4 + 6 * l ? 22 : 11);
        for (int i = 0; i < 30; ++i) there &= was.locks[i].value == i + 1;
        ok(there, "every step and lock a lane of the new Ground plays is there on the line");
        ok(later, "and the steps past a lane's length are not: those come with the main loop's pieces");
        setLock(was, stepPos(9, 40), lockKey(PG_SMP, 0), 99);
        for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*c, *d, i, 1, false, need);
        ok(was.nLocks == 31 && was.locks[30].value == 99, "a lock added between the two halves stays");
        ok(stepAt(was, 0, 63).vel == 22 && stepAt(comes, 0, 63).vel == 11, "and the rest of the Ground is in");
    }
    printf("   the interrupt's half: %zu bytes of %zu\n", first, sizeof(Project));
}

// The line brings only the first Ground's phrase. `twin`: the old song has a silent phrase of the same number (each
// song numbers a player's own from the start). `card`: a card is on the table when the song is chosen.
static void testPhraseOnTheLine(bool twin, bool card = false) {
    Rig r;
    Project& m = *r.made;
    makeSong(m, kNew);
    for (int i = 0; i < cap::kProjectPhrases; ++i) {
        m.phrases[i].id = (uint16_t)(60 + i);
        m.phrases[i].len = 16;
        snprintf(m.phrases[i].name, sizeof m.phrases[i].name, "P%d", i);
        for (auto& s : m.phrases[i].steps) s = StepCore{0, 0, 100, 16, 100, 0, (uint8_t)(3 << 2), COND_ALWAYS};
    }
    for (int i = 0; i < 16; ++i) setStepOn(m.phrases[11].steps[i], true);
    setSource(m.grounds[2].lanes[4], SRC_PHRASE);
    m.grounds[2].lanes[4].phrase = 71;
    setSource(m.grounds[5].lanes[4], SRC_PHRASE);
    m.grounds[5].lanes[4].phrase = 63;
    ok(r.sv.saveSlot(4, m), "(the song with phrases is on the card)");
    int missing = 0;
    ok(r.sv.loadSlot(4, m, missing) && m.phrases[11].id == 71, "(and reads back)");
    if (twin) {
        r.pj->phrases[2] = m.phrases[3];
        r.pj->phrases[2].id = 71;
    }
    r.play();
    r.to(3);
    if (card) {
        r.tp.landings.push({core::LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("M09")});   // Human Touch
        r.to(5);
        ok(r.tp.cards.any(), "(a card is on the table)");
    }
    r.to(5);
    r.load(4);
    r.to(15);
    ok(r.tp.song.waits() && r.tp.song.need.phrases == (1u << 11 | (twin ? 1u << 2 : 0u)),
       "the line is asked for the one phrase its Ground plays, and for the old song's of that number");
    if (card) ok(r.tp.cards.any(), "(the card is still down at the bar's end)");
    r.to(18);
    if (card) ok(!r.tp.cards.any(), "the card has gone home with the old song");
    ok(r.tp.song.need.phrases == (1u << 11 | (twin ? 1u << 2 : 0u)), "and brought no more than that");
    r.to(40);
    bool every = true;
    for (int g = 16; g < 40; ++g) every = every && (r.sink.lanes[(size_t)g] >> 4 & 1);
    ok(every && r.all(16, 40, kNew), "the phrase sounds on every step from the bar line");
    ok(r.pj->phrases[3].id == 63 && r.isNew(), "and the phrases other Grounds play are in too");
}

// NEXT (the footer) has the song `name`; `end`: for the end of the one that plays.
static bool comes(Rig& r, const char* name, bool end = false) {
    const WaitingView w = r.ui->waiting();
    return w.song && !w.round && w.name && !strcmp(w.name, name) && (w.songBars > 0) == end && !has(r.toast(), name);
}

static void testOnTheBar() {
    for (int ground = 0; ground < 3; ground += 2) {
        Rig r;
        r.play(ground);
        r.to(5);
        r.load(3);
        ok(comes(r, "NEW ONE"), "the press says the song waits for the bar: " + r.toast());
        ok(r.ui->waiting().song && !r.ui->waiting().round && r.ui->waiting().atBar(),
           "NEXT has the song, for the bar line");
        r.readsIn();
        ok(r.tp.playing && !strcmp(r.pj->name, "OLD ONE") && r.sv.songWaiting == r.other.get(),
           "what plays plays on, and the card is told which song waits");
        r.to(15);
        r.block();
        ok(!strcmp(r.pj->name, "OLD ONE") && r.pj->key == 0 && r.seq->bpm() == 120,
           "to the end of the bar it is the old song, at its tempo");
        r.to(16);
        r.block();
        r.block();
        ok(r.ui->loadedSlot() == 3 && has(r.toast(), "NEW ONE LOADED"), "the panel says it is in: " + r.toast());
        r.to(40);
        ok(r.all(0, 16, kOld), "every step of the old song's bar sounded");
        ok(r.all(16, 40, kNew), "and every step from the bar line is the new song's: none missed, none of the old one");
        ok(r.isNew(), "the project is the new song, the Grounds, row and moves the main loop brings too");
        ok(r.seq->bpm() == 90, "at its own tempo");
        ok(r.tp.playing && r.tp.songPlaying && r.tp.playRow == 0 && r.tp.pat == 2 && r.tp.nextPat < 0,
           "it plays on as a song: its row from the first slot, on that slot's Ground");
        ok(r.tp.gstep - 16 == r.tp.pstep - 1 || r.tp.gstep - 16 == r.tp.pstep - 1 + 32, "from its first step");
        ok(!strcmp(r.other->name, "OLD ONE") && r.sv.songsLanded == 1 && !r.sv.songWaiting,
           "the old song waits whole where the new one did");
        ok(!r.ui->edited(), "a song just loaded has nothing unsaved");
        std::unique_ptr<Project> old(new Project);
        makeSong(*old, kOld);
        const auto isOld = [&] {
            return !strcmp(r.pj->name, "OLD ONE") && r.pj->key == 0 &&
                !memcmp((const void*)r.pj->grounds, (const void*)old->grounds, sizeof old->grounds) &&
                r.pj->rowLen == old->rowLen &&
                !memcmp((const void*)r.pj->row, (const void*)old->row, sizeof old->row) &&
                !memcmp((const void*)r.pj->sounds, (const void*)old->sounds, sizeof old->sounds);
        };
        const auto undo = [&](bool again) {
            if (again) r.ui->keyDown(Key::Shift);
            r.ui->keyDown(Key::SongK);
            r.ui->keyUp(Key::SongK);
            if (again) r.ui->keyUp(Key::Shift);
        };
        undo(false);
        ok(r.tp.playing && comes(r, "OLD ONE") && r.isNew(),
           "UNDO asks nothing and stops nothing: the old song waits for the bar: " + r.toast());
        r.to(48);
        r.block();
        r.block();
        ok(has(r.toast(), "UNDONE: LOAD OF SLOT 4"), "on the bar line it says what went back: " + r.toast());
        r.to(70);
        ok(r.tp.playing && r.all(40, 48, kNew) && r.all(48, 70, kOld),
           "the new song to the end of its bar, the old one from the line, every step");
        ok(isOld() && r.tp.pat == ground && r.seq->bpm() == 120,
           "the old song whole, on the Ground it was left on, at its tempo");
        ok(r.ui->undoing().redos() == 1 && r.ui->loadedSlot() != 3, "and the journal stands before the load");
        undo(true);
        r.to(80);
        r.block();
        r.block();
        ok(has(r.toast(), "REDONE: LOAD OF SLOT 4"), "REDO the same way: " + r.toast());
        r.to(100);
        ok(r.tp.playing && r.all(70, 80, kOld) && r.all(80, 100, kNew) && r.isNew() && r.ui->loadedSlot() == 3,
           "the new song again from the next bar line, every step");
        undo(false);
        r.to(112);
        r.block();
        r.block();
        r.ui->keyDown(Key::Stop);
        r.ui->keyUp(Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
        ok(isOld() && has(r.toast(), "UNDONE"), "and back once more");
        undo(true);
        ok(!r.tp.playing && r.isNew() && has(r.toast(), "REDONE: LOAD"),
           "stopped, REDO is the journal's, and it has the same song: " + r.toast());
        undo(false);
        ok(isOld(), "as its UNDO has");
    }
}

// Before the main loop has brought the rest.
static void testHandAtOnce() {
    const auto landing = [](Rig& r) {
        r.load(3);
        for (int b = 0; b < 2000000 && r.tp.song.settled == r.tp.song.landed; ++b) {
            r.seq->process(32, r.sv.now);
            r.sv.now += 1;
            if (r.tp.song.settled == r.tp.song.landed) r.ui->tick();
        }
        ok(r.tp.song.settled != r.tp.song.landed, "(the song has landed, half in)");
    };
    {
        Rig r;
        constexpr int kLocks = 32;
        for (int i = 0; i < kLocks; ++i) setLock(r.pj->grounds[0], stepPos(4, i), lockKey(PG_SMP, 0), (int16_t)(i + 1));
        r.play();
        r.to(3);
        r.ui->layerDown(4);
        r.ui->layerUp(4);
        r.ui->keyDown(Key::Copy);
        r.ui->keyUp(Key::Copy);
        landing(r);
        r.ui->keyDown(Key::Paste);
        r.ui->keyUp(Key::Paste);
        const Ground& g = r.pj->grounds[r.tp.pat];
        int there = 0;
        for (int i = 0; i < g.nLocks; ++i) there += g.locks[i].value > 0 && g.locks[i].value <= kLocks;
        ok(there == kLocks,
           "PASTE as a song lands keeps every lock: " + std::to_string(there) + " of " + std::to_string(kLocks));
        const std::unique_ptr<Project> as(new Project(*r.pj));
        sanitize(*r.pj);
        ok(!memcmp((const void*)as.get(), (const void*)r.pj.get(), sizeof(Project)),
           "and the song is valid as it stands");
        r.ui->tick();
        there = 0;
        for (int i = 0; i < g.nLocks; ++i) there += g.locks[i].value > 0 && g.locks[i].value <= kLocks;
        ok(there == kLocks, "a pass later they are there still");
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        ok(!strcmp(r.pj->name, "NEW ONE") && r.isNew(), "UNDO takes back the paste alone: the song that came is whole");
    }
    const std::function<void(Ui&)> hands[] = {[](Ui& u) { u.layerDown(2); }, [](Ui& u) { u.turn(0, 1); },
                                              [](Ui& u) { u.keyDown(Key::Shift); }};
    for (const auto& hand : hands) {
        Rig r;
        r.play();
        r.to(3);
        landing(r);
        hand(*r.ui);
        ok(r.tp.song.settled == r.tp.song.landed, "a lane key, a knob or a key finds the song whole");
    }
    struct Up {
        const char* what;
        std::function<void(Ui&)> down, up;
    };
    const Up ups[] = {
        {"a key let go", [](Ui& u) { u.keyDown(Key::Mute); }, [](Ui& u) { u.keyUp(Key::Mute); }},
        {"a lane key let go", [](Ui& u) { u.layerDown(2); }, [](Ui& u) { u.layerUp(2); }},
        {"a controller's knob", [](Ui&) {}, [](Ui& u) { u.midiIn({midi::Type::ControlChange, 0, 20, 64}); }},
        {"the wires' pass", [](Ui&) {}, [](Ui& u) { u.midiKnobs(); }}};
    for (const Up& h : ups) {
        Rig r;
        r.play();
        r.to(3);
        h.down(*r.ui);
        landing(r);
        h.up(*r.ui);
        ok(r.tp.song.settled == r.tp.song.landed, std::string(h.what) + " finds the song whole");
    }
}

// Three bars held on REC as the song lands, and let go in the same pass: the take goes onto the song that came, all of
// it, and the song that left (which the card keeps) is as it left.
static void testKeepAtOnce() {
    constexpr int kLane = 2, kNotes = 2;
    const auto notes = [](const Project& p, int g) {
        int n = 0;
        for (int i = 0; i < cap::kStepsPerBar; ++i) n += stepOn(stepAt(p.grounds[g], kLane, i)) ? 1 : 0;
        return n;
    };
    const auto mapped = [](const Project& p, int sample) {
        for (const SliceMap& m : p.slices)
            if (m.sample == sample) return true;
        return false;
    };
    const auto recorded = [](Rig& r) {   // a take of two bars waits on REC, and the other song is chosen
        r.lib->count = 8;
        for (Project* p : {r.pj.get(), r.made.get()})
            for (int g = 0; g < 4; ++g) {
                auto a = laneEd(*p, g, kLane);
                a.st[1].ov = 1;
                a.st[9].ov = 1;
            }
        int missing = 0;
        ok(r.sv.saveSlot(3, *r.made) && r.sv.loadSlot(3, *r.made, missing),
           "(the new song is on the card, with notes on the lane)");
        r.ui->ps.sel = kLane;
        r.ui->ps.mode = Mode::Record;
        r.sv.recOn = true;
        r.sv.recNow.state = REC_DONE;
        r.sv.recNow.bars = 2;
        r.play();
        r.to(3);
        r.load(3);
    };
    int blocks = 0;
    {
        Rig r;
        recorded(r);
        for (const uint8_t was = r.tp.song.landed; blocks < 2000000 && r.tp.song.landed == was; ++blocks) r.block();
    }
    Rig r;
    recorded(r);
    for (int b = 0; b < blocks - 1; ++b) r.block();
    r.ui->keyDown(Key::Ok);
    r.seq->process(32, r.sv.now);
    r.sv.now += 1;
    ok(r.tp.song.settled != r.tp.song.landed, "(three bars is down, and the song has landed, half in)");
    r.ui->keyUp(Key::Ok);
    for (int b = 0; b < 8; ++b) r.block();
    const Project &plays = *r.pj, &left = *r.other;
    const Sound& so = plays.sounds[kLane];
    ok(so.engine == core::unit::Sampler && so.params[Panel::kSampleKey] == r.sv.recNext && mapped(plays, r.sv.recNext),
       "the take is on the lane of the song that came, with its slice map");
    bool none = true, all = true;
    for (int g = 0; g < 4; ++g) {
        none = none && !notes(plays, g);
        all = all && notes(left, g) == kNotes;
    }
    ok(none, "... and that lane's notes are out of every Ground of it");
    ok(all, "the song that left has the lane's notes in every Ground");
    ok(!mapped(left, r.sv.recNext) && left.sounds[kLane].engine != core::unit::Sampler,
       "... its own sound on the lane, and no map of the take");
}

// PATTERN takes a pattern 150 ms after the last click: a click still in the air as a song lands was for the old song's
// lane.
static void testSourceClick() {
    Rig r;
    r.play(2);
    r.to(3);   // the Ground the new song starts on: the knob's choice ends where the Ground changes
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.ui->keyDown(Key::Osc2);
    r.ui->keyUp(Key::Osc2);
    ok(r.ui->mode() == Mode::Notes &&
           !memcmp(&r.pj->grounds[2].lanes[2], &r.made->grounds[2].lanes[2], sizeof(LaneHead)),
       "(NOTES, on a lane that is the same in both songs)");
    r.load(3);
    const auto landed = r.tp.song.landed;
    for (int b = 0; b < 2000000 && r.tp.song.landed == landed; ++b) {
        r.ui->turn(0, 1);
        r.block();
    }
    ok(r.tp.song.landed != landed && r.tp.pat == 2, "(the song has landed, on the same Ground)");
    for (int b = 0; b < 400; ++b) r.block();
    ok(!strcmp(r.pj->name, "NEW ONE") && r.isNew(),
       "the click made before the line is not the new song's: lane 3's source " +
           std::to_string(r.pj->grounds[2].lanes[2].under));
}

// The same for the lists of Worlds and of effects, on a page that looks the same in both songs.
static void testListClick() {
    for (const Place at : {Place::World, Place::Fx}) {
        const std::string what = at == Place::World ? "a World" : "an effect";
        Rig r;
        r.play(2);
        r.to(3);
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.ui->keyDown(viewOf(at).key);
        r.ui->keyUp(viewOf(at).key);
        if (at == Place::Fx) r.ui->keyDown(Key::Spare);
        r.load(3);
        const auto landed = r.tp.song.landed;
        // a hand to and fro on the knob up to the line
        for (int b = 0; b < 2000000 && r.tp.song.landed == landed; ++b) {
            r.ui->turn(0, b % 2 || !b ? 1 : -1);
            r.block();
        }
        ok(r.ui->place() == at && r.tp.song.landed != landed && r.tp.pat == 2,
           "(" + what + " is being chosen as the song lands, on the same Ground)");
        for (int b = 0; b < 400; ++b) r.block();
        ok(!strcmp(r.pj->name, "NEW ONE") && r.isNew(), what + " chosen before the line is not the new song's");
    }
}

// PROJECTS gives way to HOME as the song lands. A knob that turns on is still the list's: its click in the very pass
// after leaves what it leaves a pass later, once the song is in.
static void testTurnRunsOn() {
    for (int enc = 0; enc < 8; ++enc) {
        std::unique_ptr<Project> later;
        for (const bool in : {true, false}) {
            Rig r;
            r.play();
            r.to(3);
            r.ui->keyDown(Key::File);
            r.ui->keyUp(Key::File);
            r.load(3);
            const auto landed = r.tp.song.landed;
            for (int b = 0; b < 2000000 && r.tp.song.landed == landed; ++b) {
                if (b % 8 == 0) r.ui->handTurn(enc, 1);
                r.seq->process(32, r.sv.now);
                r.sv.now += 1;
                if (r.tp.song.landed == landed || in) r.ui->tick();
            }
            r.ui->handTurn(enc, 1);
            for (int b = 0; b < 400; ++b) r.block();
            if (in) {
                later.reset(new Project(*r.pj));
                continue;
            }
            ok(!memcmp((const void*)later.get(), (const void*)r.pj.get(), sizeof(Project)),
               "knob " + std::to_string(enc) + " turning on as the song lands leaves what it leaves a pass later");
        }
    }
}

static void testNoRow() {
    Rig r;
    while (r.made->rowLen) rowSlotRemove(*r.made, 0);
    ok(r.sv.saveSlot(3, *r.made), "(a song with no row is on the card)");
    r.play(0);
    r.to(5);
    r.load(3);
    r.to(40);
    ok(r.all(16, 40, kNew) && r.tp.playing && !r.tp.songPlaying && r.tp.pat == 0,
       "a song with no row comes in on its first Ground and loops it");
}

// Knob moves come with the main loop's half: one on the row's first step is there within the bar.
static void testMoves() {
    Rig r;
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(core::unit::Drum, &n);
    const int p = 2, to = r.made->sounds[kNew].params[p] == d[p].hi ? d[p].lo : d[p].hi;
    ok(moveSet(r.made->moves,
               moveOf(0, 0, SongKnob{core::unit::Drum, MoveKind::Sound, (uint8_t)p, (uint8_t)kNew}, to, true)),
       "(the new song moves a knob on its first step)");
    ok(r.sv.saveSlot(3, *r.made), "(and is on the card)");
    r.play(0);
    r.to(5);
    r.load(3);
    r.to(20);
    ok(r.tp.songPlaying && r.pj->moves.n == 1 && r.tp.knobs.n == 1 && r.pj->sounds[kNew].params[p] == to,
       "a song that comes on the bar moves its knobs: " + std::to_string(r.pj->sounds[kNew].params[p]) + " for " +
           std::to_string(to));
    ok(r.all(16, 20, kNew), "and misses no step for it");
}

// As the emulator's cost row runs it (tests/qemu/kernels.cpp): no panel, so nothing brings the rest.
static void testAlone() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    makeStressProject(*a);
    makeStressProject(*b);
    for (Project* p : {a.get(), b.get()}) {
        p->grounds[0].bars = 1;
        p->rowLen = 0;
        p->nRowEvents = 0;
    }
    rowSlotInsert(*b, 0, 0);
    rowSlotInsert(*b, 1, 0);
    Transport tp;
    Heard sink;
    sink.tp = &tp;
    Sequencer seq(*a, tp, sink);
    tp.song.other = b.get();
    tp.playing = 1;
    tp.playGen = 1;
    int at = -1;
    for (int i = 0; i < 6000 && at < 0; ++i) {
        if (tp.gstep == 3 && !tp.song.waits() && !tp.song.landed) {
            tp.song.ground = 0;
            tp.song.row = 1;
            tp.song.posted = 1;
            tp.rowNext = RowNext::Loop;
            tp.rowNextAt = (uint8_t)kGrounds;
        }
        seq.process(32, 0);
        if (tp.song.landed) at = tp.gstep;
    }
    ok(at == 16 && tp.songPlaying && tp.playing && a->rowLen == 2,
       "with no panel the song lands on the bar and plays its row: step " + std::to_string(at) + ", song " +
           std::to_string(tp.songPlaying));
}

static void testAsLoud() {
    Rig r;
    makeSong(*r.made, kNew);
    r.made->loud = 0;
    ok(r.sv.saveSlot(4, *r.made), "(a song never measured is on the card)");
    r.made->loud = 120;
    ok(r.sv.saveSlot(5, *r.made), "(and a quiet one)");
    r.made->loud = 80;   // -20 dB, measured when it was saved
    ok(r.sv.saveSlot(3, *r.made), "(the new song is on the card)");
    r.pj->loud = 100;
    r.play();
    r.to(5);
    r.load(3);
    r.to(20);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.pj->loud == 80 && r.tp.song.match == 80 - 100,
       "a song 5 dB louder comes in 5 dB down: " + std::to_string(r.tp.song.match));
    ok(!r.ui->edited(), "and is as it was saved");
    r.tp.song.loud = 70;   // louder than its file says
    r.ui->keyDown(Key::SongK);
    r.ui->keyUp(Key::SongK);
    r.to(40);
    ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.song.match == 0 && r.tp.song.loud == 0,
       "UNDO brings the old one back at its own level: " + std::to_string(r.tp.song.match));
    r.tp.song.loud = 60;
    r.load(4);
    r.to(60);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.tp.song.match == 0,
       "a song nobody has measured comes in as it was saved: " + std::to_string(r.tp.song.match));
    r.tp.song.loud = 60;
    r.load(5);
    r.to(80);
    ok(r.tp.song.match == 120 - 100,
       "the next is turned to the first song's level, whatever came between: " + std::to_string(r.tp.song.match));
    SongSwapLog far;
    far.matches(100, 200);
    ok(far.match == SongSwapLog::kMostUp, "9 dB up at most: " + std::to_string(far.match));
    far.matches(200, 100);
    ok(far.match == 0, "and nothing of that is left on the next: " + std::to_string(far.match));
    r.tp.song.loud = 90;
    r.ui->keyDown(Key::File);
    r.ui->keyUp(Key::File);
    r.ui->keyDown(Key::Shift);
    r.ui->keyDown(Key::Ok);
    r.ui->keyUp(Key::Ok);
    r.ui->keyUp(Key::Shift);
    ok(r.pj->loud == 90 && !r.ui->edited(), "a save keeps how loud it plays, and is no edit");
    r.ui->keyDown(Key::Stop);
    r.ui->keyUp(Key::Stop);
    r.load(3);
    ok(r.tp.song.match == 0 && r.tp.song.loud == 0 && r.pj->loud == 80,
       "loaded while stopped it plays as it was saved");
}

// Every Starter, twice round: none drifts from the first one's level.
static void testSetHolds() {
    Rig r;
    makeFactoryProject(kNewRow - kDemoRow, *r.pj);
    const int first = r.pj->loud;
    ok(first > 0, "a song made from a Starter knows how loud it plays");
    r.play();
    r.to(5);
    int step = 5, off = 0;
    for (int i = 1; i <= 2 * kStarterCount; ++i) {
        makeFactoryProject(kNewRow - kDemoRow + i % kStarterCount, *r.made);
        ok(r.sv.saveSlot(7, *r.made), "(the next Starter is on the card)");
        r.tp.song.loud = (uint8_t)(r.pj->loud + (i % 3 ? 24 : -14));   // thinned out twice, at PEAK once
        r.load(7);
        r.to(step += 16);
        ok(r.tp.song.landed == i, "(it came in)");
        off = std::max(off, abs(r.pj->loud - r.tp.song.match - first));
    }
    ok(off == 0, "every Starter plays at the first one's level: " + std::to_string(off) + " quarter dB off at most");
}

static void testLoudness() {
    audio::Loudness m;
    m.prepare(44100.0f);
    float l[32], x[32];
    int t = 0;
    const auto play = [&](float amp, double seconds, float gain) {
        for (int b = 0; b < (int)(seconds * 44100 / 32); ++b) {
            for (int i = 0; i < 32; ++i, ++t) l[i] = x[i] = amp * gain * sinf(t * 2 * 3.14159265f * 1000 / 44100);
            m.take(l, x, 32, gain);
        }
    };
    play(0.1f, 4, 1.0f);
    ok(m.value() == 0, "four seconds are not enough to say");
    play(0.1f, 4, 1.0f);
    ok(abs(m.value() - 80) <= 1, "a tone of 0.1 on both sides is -20 dB: " + std::to_string(m.value()));
    play(0.01f, 20, 1.0f);
    ok(abs(m.value() - 80) <= 1, "a break doesn't count: " + std::to_string(m.value()));
    play(0.1f, 20, 2.0f);
    ok(abs(m.value() - 80) <= 1, "nor what the match put on it: " + std::to_string(m.value()));
    m.forget();
    ok(m.value() == 0, "another song is heard afresh");
    // Lanes held back: heard only while there is no better
    bool thin = true;
    const auto part = [&](float amp, double seconds) {
        for (int b = 0; b < (int)(seconds * 44100 / 32); ++b) {
            for (int i = 0; i < 32; ++i, ++t) l[i] = x[i] = amp * sinf(t * 2 * 3.14159265f * 1000 / 44100);
            m.take(l, x, 32, 1.0f, [&] { return thin; });
        }
    };
    part(0.07f, 10);
    ok(m.thin() && abs(m.value() - 92) <= 1,
       "with lanes muted from the start their level is all there is: " + std::to_string(m.value()));
    thin = false;
    part(0.1f, 4);
    ok(!m.thin() && m.value() == 0, "the lanes back, it is heard afresh");
    part(0.1f, 4);
    ok(abs(m.value() - 80) <= 1, "and says the whole song's level: " + std::to_string(m.value()));
    thin = true;
    part(0.07f, 40);
    ok(!m.thin() && abs(m.value() - 80) <= 1,
       "which half a minute with lanes muted doesn't change: " + std::to_string(m.value()));
}

static void testSamplesLate() {
    {
        Rig r;
        r.sv.songSamplesIn = false;
        r.play();
        r.to(5);
        r.load(3);
        r.to(20);
        ok(r.all(0, 20, kOld) && !strcmp(r.pj->name, "OLD ONE"),
           "its samples not in at the first bar line: the old song plays on");
        r.sv.songSamplesIn = true;
        r.to(50);
        ok(r.all(20, 32, kOld) && r.all(32, 50, kNew) && r.isNew(),
           "they come in: it lands on the next bar line, every step sounding");
    }
    {
        Rig r;
        r.sv.songSamplesIn = false;
        r.play();
        r.to(5);
        r.load(3);
        r.to(50);
        ok(r.all(0, 32, kOld) && r.all(32, 50, kNew) && r.isNew(),
           "they never come in: it lands on the second bar line with what it has, every step sounding");
    }
}

// In the last slot (twice a Ground of two bars, 64 steps) the song lands where the old one ends; chosen again, or
// earlier, on the bar line.
static void testLastSlot() {
    const auto rig = [](Rig& r, bool loop) {
        r.pj->row[0].times = 2;
        rowSlotInsert(*r.pj, 1, 2);
        r.pj->row[1].times = 2;
        r.pj->rowLoop = loop;
        r.tp.songPlaying = 1;
        r.play(1);
    };
    for (const bool loop : {false, true})
        for (const int at : {66, 81, 97, 111, 113, 126}) {
            Rig r;
            rig(r, loop);
            r.to(at);
            ok(r.tp.playRow == 1, "(the last slot plays)");
            r.load(3);
            ok(comes(r, "NEW ONE", at < 111),
               "chosen at step " + std::to_string(at) + " it says when it comes: " + r.toast());
            ok(r.ui->waiting().song && r.ui->waiting().songBars == (at < 111 ? (128 - at + 15) / 16 : 0),
               "chosen at step " + std::to_string(at) +
                   " NEXT counts the bars to the song's end: " + std::to_string(r.ui->waiting().songBars));
            r.to(150);
            ok(r.all(0, 128, kOld) && r.all(128, 150, kNew) && r.isNew() && r.tp.playing && r.tp.songPlaying,
               "chosen at step " + std::to_string(at) + " it follows the song's end, every step");
        }
    {
        Rig r;
        rig(r, false);
        r.to(70);
        r.load(3);
        r.to(74);
        r.load(3);
        ok(comes(r, "NEW ONE"), "chosen again it says it comes on the bar: " + r.toast());
        r.to(100);
        ok(r.all(64, 80, kOld) && r.all(80, 100, kNew) && r.isNew(), "and does");
    }
    {
        Rig r;
        rig(r, false);
        r.to(40);
        r.load(3);
        ok(comes(r, "NEW ONE"), "before the last slot it is the bar line: " + r.toast());
        r.to(60);
        ok(r.all(0, 48, kOld) && r.all(48, 60, kNew), "as ever");
    }
    {
        Rig r;
        rig(r, false);
        r.sv.songSamplesIn = false;
        r.to(120);
        r.load(3);
        r.to(140);
        ok(r.tp.playing && r.all(0, 128, kOld) && r.all(128, 140, kNew),
           "chosen in the last bar with its samples not in, it comes all the same: the music does not stop");
    }
    {
        Rig r;
        rig(r, false);
        ok(rowEventAdd(*r.pj, 1, 60, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 0, kOld, 1}),
           "(it mutes its lane four steps before its end)");
        r.to(70);
        r.load(3);
        r.to(140);
        ok(r.all(64, 124, kOld) && !(r.sink.lanes[125] & 3u) && r.all(128, 140, kNew),
           "a change in the old song's last bar still lands");
    }
}

static void testReadFails() {
    Rig r;
    r.sv.readFails = true;
    r.play();
    r.to(5);
    r.load(3);
    ok(has(r.toast(), "UNREADABLE") || has(r.toast(), "READ"), "a slot that cannot be read says so: " + r.toast());
    r.to(70);
    ok(r.tp.playing && r.all(0, 70, kOld) && !strcmp(r.pj->name, "OLD ONE"), "and the old song plays on, every step");
    ok(!r.tp.song.waits() && !r.sv.songWaiting && r.tp.rowNext == RowNext::None, "nothing waits");
    r.sv.readFails = false;
    r.load(3);
    r.to(90);
    ok(r.isNew() && r.all(80, 90, kNew), "a second try, once the card reads, lands as any");
}

static void testPulled() {
    Rig r;
    r.sv.songSamplesIn = false;
    r.play();
    r.to(5);
    r.load(3);
    r.to(9);
    r.sv.pulled = true;
    r.sv.cardFault = Toast::NoCard;
    r.to(70);
    ok(r.tp.playing && r.all(0, 70, kOld) && !strcmp(r.pj->name, "OLD ONE"),
       "pulled before its samples are in: the old song plays on, every step");
    ok(has(r.toast(), "THIS SONG PLAYS ON"), "and the screen says so: " + r.toast());
    ok(!r.tp.song.waits() && !r.sv.songWaiting && r.tp.rowNext == RowNext::None, "nothing waits");
    r.load(3);
    ok(has(r.toast(), "NO CARD IN THE SLOT") && !r.sv.songWaiting,
       "a load with no card says that, not that the song is damaged: " + r.toast());
    r.sv.pulled = false;
    r.sv.cardFault = Toast::None;
    r.sv.songSamplesIn = true;
    r.load(3);
    r.to(75);
    r.sv.pulled = true;
    r.to(90);
    ok(r.all(70, 80, kOld) && r.all(80, 90, kNew) && r.isNew(),
       "pulled with its samples in: it lands on the bar line, every step sounding");
}

static void testStopMeanwhile() {
    Rig r;
    r.sv.songSamplesIn = false;
    r.play();
    r.to(5);
    r.load(3);
    r.to(9);
    r.ui->keyDown(Key::Stop);
    r.ui->keyUp(Key::Stop);
    for (int b = 0; b < 8; ++b) r.block();
    ok(!r.tp.playing && r.isNew() && r.ui->loadedSlot() == 3,
       "STOP while it waits: the song loads as it does stopped: " + r.toast());
    ok(!r.tp.song.waits() && r.tp.rowNext == RowNext::None, "and nothing waits for a bar line");
    r.sink.lanes.assign(r.sink.lanes.size(), 0);
    r.play();
    r.to(8);
    ok(r.all(0, 8, kNew), "PLAY plays it");
}
// STOP loads the song that waits, another one is loaded after it, and later the first is chosen again.
static void testSongFile(bool playing);
static void testChosenAgainAfterStop() {
    for (const int wait : {0, 1, 40}) {
        Rig r;
        const auto stop = [&] {
            r.ui->keyDown(Key::Stop);
            r.ui->keyUp(Key::Stop);
            for (int b = 0; b < 8; ++b) r.block();
        };
        makeSong(*r.made, kNew);
        strcpy(r.made->name, "THIRD ONE");
        r.sv.saveSlot(4, *r.made);
        rowSlotInsert(*r.pj, 0, 0);
        r.pj->row[0].times = 4;
        r.tp.songPlaying = 1;
        r.play();
        r.to(5);
        r.load(3);
        for (int b = 0; b < wait; ++b) r.block();
        stop();
        ok(r.ui->loadedSlot() == 3, "(STOP loads it)");
        r.load(4);
        ok(r.ui->loadedSlot() == 4, "(another one after it)");
        r.play();
        r.to(5);
        r.load(3);
        r.to(5 + 16 * 9);
        ok(r.ui->loadedSlot() == 3, "chosen again, it comes: " + r.toast());
    }
}

// What the hand posts after PLAY is the new song's, and what waited in the old one goes with it.
static void testTapePlays() {
    const auto press = [](Rig& r, Key k) {
        r.ui->keyDown(k);
        r.ui->keyUp(k);
    };
    const std::unique_ptr<Kit> staged(new Kit), kit(new Kit);
    const uint16_t card = cardId("D07");
    const auto mute = [](Rig& r, int l) {
        r.tp.muteFlips[l] = (uint8_t)(r.tp.muteFlips[l] + 1);
        return postLanding(
            r.tp, core::Landing{core::LandKind::MuteFlip, core::LandGrid::Bar, (uint8_t)l, 0, r.tp.muteFlips[l]});
    };
    const auto tape = [&](Rig& r) {
        press(r, Key::File);
        toRow(*r.ui, 3);
        press(r, Key::Ok);
        if (r.ui->asking()) press(r, Key::Ok);
        press(r, Key::Play);
    };
    {
        Rig r;
        r.tp.kit.staged = staged.get();
        tape(r);
        ok(r.tp.playing && r.isNew(), "(three bars and PLAY: the new song is in and plays) " + r.toast());
        r.to(5);
        *kit = Kit{};
        kitOf(*r.pj, "OTHER", *kit);
        kit->sounds[5].params[3] = 11;
        r.ui->undoing().name("KIT OTHER", true);
        r.ui->undoing().lands("KIT OTHER", true);
        ok(postKitSwap(*r.pj, r.tp, r.sv, *kit) == KitPost::Posted && mute(r, 2) &&
               postLanding(r.tp, core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, card}),
           "(a kit, a mute and a card wait for the bar)");
        r.to(8);
        ok(kitPending(r.tp.kit) && !r.pj->sounds[2].mute && !r.tp.cards.any(), "(and none has landed)");
        press(r, Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
        ok(!kitPending(r.tp.kit) && r.pj->sounds[5].params[3] == 11, "STOP lands the kit");
        ok(r.pj->sounds[2].mute && r.tp.muteFlips[2] == r.tp.muteLanded[2], "and the mute");
        ok(r.tp.cards.any(), "and the card");
        press(r, Key::SongK);
        ok(!has(r.toast(), "KIT STILL"), "UNDO is not held for a kit: " + r.toast());
    }
    {
        Rig r;
        r.tp.kit.staged = staged.get();
        r.play();
        r.to(5);
        ok(mute(r, 2) && postLanding(r.tp, core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, card}),
           "(a mute and a card wait in the old song)");
        r.to(8);
        press(r, Key::Stop);
        tape(r);
        ok(r.tp.playing && r.isNew(), "(the new song plays) " + r.toast());
        r.to(40);
        ok(!r.pj->sounds[2].mute && !r.tp.cards.any(),
           "what waited in the song that left does not come over the new one");
    }
}

static void testSecondThoughts() {
    const auto third = [](Rig& r) {
        std::unique_ptr<Project> p(new Project);
        makeSong(*p, kNew);
        snprintf(p->name, sizeof p->name, "THIRD ONE");
        ok(r.sv.saveSlot(4, *p), "(a third song is on the card)");
    };
    {
        Rig r;
        third(r);
        r.play();
        r.to(5);
        r.load(4);
        r.to(9);
        r.load(3);
        ok(comes(r, "NEW ONE"), "the second choice says it is the one that comes: " + r.toast());
        r.to(40);
        ok(r.all(0, 16, kOld) && r.all(16, 40, kNew) && r.isNew() && r.ui->loadedSlot() == 3 && r.sv.songsLanded == 1,
           "and it comes, alone, on the first bar line");
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        r.to(60);
        ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.playing, "one UNDO goes back to the song that played: " + r.toast());
    }
    {
        Rig r;
        third(r);
        r.play();
        r.to(5);
        r.load(3);
        r.to(9);
        r.sv.readFails = true;
        r.load(4);
        r.sv.readFails = false;
        r.to(40);
        ok(r.isNew() && r.all(16, 40, kNew), "a second choice that cannot be read leaves the first to come");
    }
    {
        Rig r;
        third(r);
        r.play();
        r.to(5);
        r.load(4);
        r.to(20);
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        r.to(24);
        r.load(3);
        r.to(52);   // the third song is one slot of 32 steps from step 16: it ends at step 48
        ok(r.isNew() && r.tp.playing, "a song chosen while UNDO waits for the bar comes instead of it");
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        r.to(70);
        ok(!strcmp(r.pj->name, "THIRD ONE"), "and UNDO then goes back to the one that played: " + r.toast());
    }
    for (int at = 0; at < 1200; at += 7) {
        Rig r;
        third(r);
        r.play();
        r.to(5);
        r.load(4);
        r.to(14);
        for (int b = 0; b < at; ++b) r.block();
        r.load(3);
        const int from = r.tp.gstep;
        for (int b = 0; b < 200000 && r.tp.gstep < from + 34 && r.ui->loadedSlot() != 3; ++b) r.block();
        r.to(r.tp.gstep + 2);
        const int end = r.tp.gstep;
        if (!r.isNew() || r.ui->loadedSlot() != 3 || !r.tp.playing) {
            ok(false,
               "chosen " + std::to_string(at) + " blocks after step 14 it comes too: " + r.pj->name + ", slot " +
                   std::to_string(r.ui->loadedSlot()) + ", from " + std::to_string(from) + ", at " +
                   std::to_string(r.tp.gstep) + ", " + r.toast());
            break;
        }
        bool any = true;
        for (int g = 0; g < end; ++g) any = any && (r.sink.lanes[(size_t)g] & 3u);
        if (!any) {
            ok(false, "chosen " + std::to_string(at) + " blocks after step 14: a step went silent");
            break;
        }
    }
}

// The load is still one gesture.
static void testOnKit(bool stop) {
    Rig r;
    static Kit home, staged;
    static Project was, now;
    r.tp.songKit.home = &home;
    r.tp.kit.staged = &staged;
    r.pj->row[0].kit = 2;
    r.pj->row[0].ground = 0;
    r.ui->undoing().start();
    const auto song = [&](Project& o) { copyClean(*r.pj, r.tp, r.sv, o); };
    const auto tap = [&](bool again) {
        if (again) r.ui->keyDown(Key::Shift);
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        if (again) r.ui->keyUp(Key::Shift);
        const int bar = (r.tp.gstep / 16 + 1) * 16;
        if (r.tp.playing) {
            r.to(bar);
            r.block();
            r.block();
        }
    };
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    songKitStage(*r.pj, r.tp, 0);
    r.play();
    r.to(3);
    ok(r.tp.songKit.on == 2, "(the row's kit plays)");
    r.tp.landings.push(core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, cardId("D07")});
    r.to(20);
    ok(r.tp.cards.any(), "(a card is on the table)");
    song(was);
    r.load(3);
    r.to(32);
    r.block();
    r.block();
    ok(!strcmp(r.pj->name, "NEW ONE") && !r.tp.songKit.on, "the new song came");
    song(now);
    if (stop) {
        r.ui->keyDown(Key::Stop);
        r.ui->keyUp(Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
    }
    const std::string how = stop ? ", stopped" : ", playing";
    static Project back;
    for (int round = 0; round < 2; ++round) {
        tap(false);
        song(back);
        ok(!strcmp(back.name, "OLD ONE") &&
               !memcmp((const void*)back.sounds, (const void*)was.sounds, sizeof was.sounds) &&
               !memcmp((const void*)&back.fx, (const void*)&was.fx, sizeof was.fx) && back.kit == was.kit,
           "UNDO of a load that came over the song's kit has the player's own sounds" + how);
        tap(true);
        song(back);
        ok(!strcmp(back.name, "NEW ONE") &&
               !memcmp((const void*)back.sounds, (const void*)now.sounds, sizeof now.sounds) &&
               !memcmp((const void*)&back.fx, (const void*)&now.fx, sizeof now.fx) && back.kit == now.kit,
           "and REDO the new song's" + how);
    }
}

// `past`: UNDO comes after the new song's first slot, when its kit is off again.
static void testKitOfTheNewSong(bool past, bool card) {
    const std::string how =
        std::string(past ? ", its kit gone since" : ", on its kit") + (card ? ", a card on the first line" : "");
    Rig r;
    static Kit home, staged, kit;
    static Project was, now, back;
    r.tp.songKit.home = &home;
    r.tp.kit.staged = &staged;
    ok(factoryKitInto(1, kit), "(a kit)");
    putKitPart(*r.pj, kit);
    r.pj->sounds[2].params[1] = (int16_t)(r.pj->sounds[2].params[1] + 1);
    r.pj->rowLen = 0;
    makeSong(*r.made, kNew);
    ok(factoryKitInto(4, kit), "(another)");
    putKitPart(*r.made, kit);
    r.made->rowLen = 2;
    r.made->row[0] = r.made->row[1] = RowSlot{};
    r.made->row[0].kit = 2;
    r.made->row[0].times = r.made->row[1].times = 1;
    if (card) {
        r.made->nRowEvents = 1;
        r.made->rowEvents[0] = RowEvent{};
        r.made->rowEvents[0].what = core::Landing{core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, cardId("D07")};
    }
    r.sv.saveSlot(3, *r.made);
    r.ui->refreshCard();
    r.ui->undoing().start();
    const auto own = [&](Project& o) { copyClean(*r.pj, r.tp, r.sv, o); };
    const auto same = [&](const Project& a, const Project& b) {
        return !strcmp(a.name, b.name) && a.kit == b.kit &&
            !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
            !memcmp((const void*)&a.fx, (const void*)&b.fx, sizeof a.fx);
    };
    r.play();
    r.to(3);
    own(was);
    r.load(3);
    r.to(18);
    for (int b = 0; b < 200; ++b) r.block();
    own(now);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.tp.songKit.on == 2 && r.tp.cards.any() == card,
       "(the new song plays on its slot's kit, " + std::to_string(r.tp.songKit.on) + ")" + how);
    if (past) {
        for (int b = 0; b < 400000 && r.tp.songKit.on; ++b) r.block();
        for (int b = 0; b < 200; ++b) r.block();
        ok(r.tp.playing && !r.tp.songKit.on, "(its second slot plays on its own sounds)");
    }
    for (int round = 0; round < 2; ++round) {
        for (const bool again : {false, true}) {
            const std::string from = r.pj->name;
            turnBack(r, r.tp.playing, again);
            if (from == r.pj->name) turnBack(r, r.tp.playing, again);   // it asks before it stops the music
            for (int b = 0; b < 200; ++b) r.block();
            own(back);
            ok(same(back, again ? now : was),
               std::string(again ? "REDO has the new song's own sounds"
                                 : "UNDO of a load that brought a kit has the old song's own sounds") +
                   how + ", round " + std::to_string(round) + ": " + back.name + ", " + r.toast());
        }
    }
}

// A mute on the line the song leaves on is in no gesture of its own.
static void testSameLine() {
    Rig r;
    r.play();
    r.to(5);
    r.tp.landings.push(core::Landing{core::LandKind::MuteFlip, core::LandGrid::Bar, 7, 0, 0});
    r.load(3);
    r.to(20);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.other->sounds[7].mute, "(the mute landed on the song that left)");
    r.ui->keyDown(Key::SongK);
    r.ui->keyUp(Key::SongK);
    r.to(40);
    ok(!strcmp(r.pj->name, "OLD ONE") && !r.pj->sounds[7].mute && r.ui->undoing().redos() == 1,
       "a mute on the line of the change goes with it, and REDO is kept: " + std::to_string(r.ui->undoing().redos()));
}

static void testFirmwareRows() {
    const auto withCardKits = [](Rig& r) {
        r.sv.withKits();
        for (int i = 0; i < kStarterCount; ++i) {
            if (!kStarters[i].cardKit || r.sv.kitBank.find(kStarters[i].cardKit) >= 0) continue;
            Kit* k = r.sv.kitBank.next();
            if (!k) break;
            kitOf(*r.made, kStarters[i].cardKit, *k);
            for (int l = 0; l < cap::kLanes; ++l) k->sounds[l].colour[engines::colour::PAN] = (int16_t)(100 + i);
            r.sv.kitBank.add();
        }
    };
    const auto choose = [](Rig& r, int row) {
        r.ui->keyDown(Key::File);
        r.ui->keyUp(Key::File);
        for (int n = 0; n < 64 && r.ui->slot() != row; ++n) r.ui->turn(4, row < r.ui->slot() ? -1 : 1);
        for (int n = 0; n < 2 && (!n || r.ui->asking()); ++n) {
            r.sv.now += 160;
            r.ui->keyDown(Key::Ok);
            r.ui->keyUp(Key::Ok);
        }
    };
    int onCard = 0;
    for (int row = kDemoRow; row < 0; ++row) {
        const std::string name = factoryProjectName(row - kDemoRow);
        Rig still, playing;
        withCardKits(still);
        withCardKits(playing);
        choose(still, row);
        playing.play();
        playing.to(5);
        choose(playing, row);
        ok(playing.tp.playing && !strcmp(playing.pj->name, "OLD ONE"), name + " waits for the bar");
        playing.to(16);
        playing.block();
        playing.block();
        const Project &a = *still.pj, &b = *playing.pj;
        ok(playing.tp.playing && playing.ui->loadedSlot() == row && still.ui->loadedSlot() == row,
           name + " is in, stopped and playing");
        ok(!strcmp(a.name, b.name) && a.kit == b.kit && a.key == b.key && a.bpm == b.bpm &&
               !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
               !memcmp((const void*)&a.fx, (const void*)&b.fx, sizeof a.fx) &&
               !memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof a.grounds),
           name + " chosen while music plays is the song it is stopped");
        const int s = row - kNewRow;
        if (s < 0 || !kStarters[s].cardKit) continue;
        ++onCard;
        ok(b.sounds[0].colour[engines::colour::PAN] >= 100 && b.kit == 0,
           name + " plays the card's " + kStarters[s].cardKit);
    }
    ok(onCard > 0, "(some Starters play a card kit: " + std::to_string(onCard) + ")");
}

static Panel& panel(Rig& r) { return *r.ui; }
static void tapKey(Rig& r, Key k) {
    r.ui->keyDown(k);
    r.ui->keyUp(k);
}
static void bringIn(Rig& r, bool playing) {
    if (playing && !r.tp.playing) {
        r.play(r.tp.pat);
        r.to(5);
    }
    r.load(3);
    if (playing) {
        r.to(16);
        r.block();
        r.block();
    }
}

static void testPanelForgets(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    {
        Rig r;
        r.made->sounds[2].preset = 41;
        ok(r.sv.saveSlot(3, *r.made), "(the new song is on the card)");
        r.tp.pat = 3;
        r.ui->exportSession().setSong(3);
        r.ui->ps.sel = 5;
        panel(r).setMode(Mode::Sound, PG_SMP);
        r.pj->sounds[5].engine = core::unit::Sampler;
        r.ui->settle();
        r.ui->ps.openLock(3, 5, 0);
        const int stops = r.sv.stops, looks = r.sv.waveLooks, fresh = r.tp.song.fresh;
        bringIn(r, playing);
        ok(r.isNew() && r.ui->loadedSlot() == 3 && !r.ui->edited(), "(the new song is in, nothing unsaved)" + how);
        ok(!r.ui->ps.lockOn, "the open lock is closed" + how);
        const int page = r.ui->ps.page;
        panel(r).ensurePage();
        ok(r.ui->ps.page == page && page != PG_SMP, "the page is one the lane has in the new song" + how);
        ok(r.ui->browseLoaded(2) == 41, "BROWSE's tags are the new song's" + how);
        ok(r.ui->exportSession().song() == kRowSong, "EXPORT makes the new song, which has a row" + how);
        if (playing) ok(r.sv.waveLooks > looks, "the new song's waves are looked for at once");
        else
            ok(r.sv.stops > stops && r.tp.song.fresh != fresh && r.tp.pat == 0,
               "what rang is let go, the set's level starts again, and it is on its first Ground");
        r.ui->ps.openLock(r.tp.pat, 5, 0);
        tapKey(r, Key::SongK);
        if (playing) {
            r.to(r.tp.gstep / 16 * 16 + 16);
            r.block();
            r.block();
        }
        ok(!r.ui->ps.lockOn, "the lock opened in it is closed as UNDO brings the old one back" + how);
        ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.pat == 3,
           "UNDO is back on the Ground it was left on: " + std::to_string(r.tp.pat) + how);
        ok(r.ui->browseLoaded(2) == r.pj->sounds[2].preset && r.ui->loadedSlot() != 3,
           "with its own tags and slot" + how);
        if (playing)
            ok(r.sv.songsLanded == 2 && r.sv.waveLooks > looks + 1, "and its samples and waves are asked for again");
    }
    {
        Rig r;
        r.made->rowLen = 0;
        ok(r.sv.saveSlot(3, *r.made), "(a song with no row: it starts on its first Ground)");
        r.tp.pat = 3;
        bringIn(r, playing);
        ok(r.ui->rowCursor() == 0, "SONG starts at its first slot" + how);
        if (r.tp.playing) {
            tapKey(r, Key::Stop);
            for (int b = 0; b < 8; ++b) r.block();
        }
        tapKey(r, Key::SongK);
        ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.pat == 3,
           "UNDO, stopped: the Ground it was left on: " + std::to_string(r.tp.pat) + how);
        r.ui->keyDown(Key::Shift);
        tapKey(r, Key::SongK);
        r.ui->keyUp(Key::Shift);
        ok(!strcmp(r.pj->name, "NEW ONE") && r.tp.pat == 0,
           "REDO: the new song on its first: " + std::to_string(r.tp.pat) + how);
    }
    {
        Rig r;
        if (playing) {
            r.play();
            r.to(5);
        }
        tapKey(r, Key::File);
        toRow(*r.ui, 3);
        tapKey(r, Key::Ok);
        if (playing) {
            r.to(16);
            r.block();
            r.block();
        }
        ok(r.isNew() && r.ui->mode() == Mode::Play, "HOME is next, where PLAY is the next press" + how);
    }
    {
        Rig r;
        r.ui->ps.sel = 1;
        panel(r).setMode(Mode::Sound);
        r.ui->keyDown(Key::StepK);
        for (int i = 0; i < 12; ++i) r.ui->turn(0, 1);
        r.ui->keyUp(Key::StepK);
        const auto pedal = [&](int cc) {
            r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
            r.ui->midiKnobs();
        };
        pedal(0);
        pedal(64);
        ok(r.ui->tempHeld(), "(MORPH has a knob in the old song) " + r.toast());
        pedal(0);
        for (int b = 0; b < 8; ++b) r.block();
        bringIn(r, playing);
        ok(r.isNew(), "(the new song is in)" + how);
        pedal(64);
        ok(!r.ui->tempHeld() && has(r.toast(), "TURN KNOBS WITH TEMP"),
           "MORPH has nothing of the old one's to move: " + r.toast() + how);
    }
}

// The worst first.
static void testLoadSays(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    const auto second = [](Rig& r) {
        for (int b = 0; b < 4000 && !has(r.toast(), "NO KIT"); ++b) {
            r.sv.now += 20;
            r.ui->tick();
        }
        return r.toast();
    };
    {
        Rig r;
        r.sv.fellBack = true;
        bringIn(r, playing);
        ok(has(r.toast(), "OLDER SAVE LOADED"), "the save before the damaged one: " + r.toast() + how);
    }
    {
        Rig r;
        r.sv.peekMissing = 2;
        bringIn(r, playing);
        ok(has(r.toast(), "SAMPLES MISSING: 2"), "samples that are not on the card: " + r.toast() + how);
    }
    {
        Rig r;
        r.sv.lastBusy = kNoToast;
        bringIn(r, playing);
        ok((r.sv.lastBusy == Toast::Loading || (playing && HostServices::songParts)) &&
               has(r.toast(), "NEW ONE LOADED"),
           "LOADING while the card is read, then its name: " + r.toast() + how);
    }
    {   // a song from before a step stored its pitch
        Rig r;
        std::vector<uint8_t>& file = r.sv.card[3];
        file.resize(1u << 20);
        FILE* f = fopen(DBOY_STORAGE_FIXTURES "/before_pitch_song.nmpj", "rb");
        file.resize(f ? fread(file.data(), 1, file.size(), f) : 0);
        if (f) fclose(f);
        bringIn(r, playing);
        ok(has(r.toast(), "SLOT 4 UNREADABLE") && !r.isNew(), "a song this build refuses: " + r.toast() + how);
    }
    {
        Rig r;
        rowKitSet(*r.made, 0, "NOT THERE");
        ok(r.sv.saveSlot(3, *r.made), "(a song whose row names a kit)");
        bringIn(r, playing);
        const std::string said = second(r);
        ok(has(said, "NO KIT NOT THERE"), "a kit the card has none of is told second: " + said + how);
    }
}

static void testDotOnTheBar() {
    Rig r;
    r.pj->rowLoop = r.made->rowLoop = 1;   // neither comes to its end
    ok(r.sv.saveSlot(6, *r.pj) && r.sv.saveSlot(3, *r.made), "(both are on the card)");
    r.ui->refreshCard();
    r.load(6);
    r.ui->turn(1, 1);   // HOME's TEMPO
    bringIn(r, true);
    r.to(r.tp.gstep / 16 * 16 + 17);
    ok(r.isNew() && !r.ui->unsaved(), "(the new song has no changes)");
    for (const bool again : {false, true, false}) {
        r.to(r.tp.gstep / 16 * 16 + 17);
        const std::string from = r.pj->name;
        if (again) r.ui->keyDown(Key::Shift);
        tapKey(r, Key::SongK);
        if (again) r.ui->keyUp(Key::Shift);
        for (int b = 0; b < 20000 && from == r.pj->name; ++b) r.block();
        for (int b = 0; b < 3; ++b) r.block();
        ok(r.tp.playing && from != r.pj->name && r.ui->unsaved() == !again && r.ui->unsaved() == r.ui->edited(),
           std::string(again ? "REDO brings the song with no changes, and the dot goes"
                             : "UNDO brings the song with a changed TEMPO, and its dot") +
               " on the line: " + r.pj->name + ", dot " + std::to_string(r.ui->unsaved()) + ", changes " +
               std::to_string(r.ui->edited()) + ", at step " + std::to_string(r.tp.gstep));
    }
}

// Load B, UNDO, load C before the bar has turned back. The copy UNDO takes when the hands have rested may be under way
// as C lands.
static void testLoadOverUndo() {
    int turns = 0, asB = 0;
    for (int wait = 0; wait < 4000; wait += 25) {
        Rig r;
        r.pj->rowLen = r.made->rowLen = 0;   // no end: C comes on the next line
        strcpy(r.made->name, "SONG B");
        ok(r.sv.saveSlot(3, *r.made), "(B is on the card)");
        strcpy(r.made->name, "SONG C");
        ok(r.sv.saveSlot(4, *r.made), "(and C)");
        r.ui->refreshCard();
        const auto lands = [&](const char* name) {
            for (int b = 0; b < 8000 && strcmp(r.pj->name, name); ++b) r.block();
            for (int b = 0; b < 200; ++b) r.block();
        };
        r.play();
        r.to(5);
        r.load(3);
        lands("SONG B");
        r.to(17);
        tapKey(r, Key::SongK);
        for (int b = 0; b < wait; ++b) r.block();
        if (strcmp(r.pj->name, "SONG B")) break;
        r.load(4);
        lands("SONG C");
        ++turns;
        tapKey(r, Key::SongK);
        lands("SONG B");
        asB += !strcmp(r.pj->name, "SONG B") && r.ui->undoing().undos() == 1;
    }
    ok(turns > 100 && asB == turns,
       "a song asked for over an UNDO that waits goes back to the one that played: " + std::to_string(asB) + " of " +
           std::to_string(turns));
}

static void testUndoOnTheBar() {
    Rig r;
    r.pj->loud = 80;
    r.made->loud = 60;
    ok(r.sv.saveSlot(3, *r.made) && r.sv.saveSlot(6, *r.pj), "(both on the card)");
    r.load(6);
    r.tp.song.set = 90;
    r.tp.song.match = 5;
    bringIn(r, true);
    ok(r.isNew() && r.tp.song.match == -30,
       "(the new song is turned to the set's level) " + std::to_string(r.tp.song.match));
    ok(r.sv.deleteSlot(6), "(the old one's slot is emptied)");
    r.ui->refreshCard();
    tapKey(r, Key::SongK);
    r.to(32);
    r.block();
    r.block();
    ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.song.match == 5,
       "the old song is as loud as it was, not matched anew: " + std::to_string(r.tp.song.match));
    ok(r.ui->loadedSlot() == kNoSlot, "and is from no slot now: " + std::to_string(r.ui->loadedSlot()));
    for (const bool playing : {false, true}) {
        Rig f;
        if (playing) {
            f.play();
            f.to(5);
        }
        tapKey(f, Key::File);
        toRow(*f.ui, kDemoRow);
        tapKey(f, Key::Ok);
        if (playing) {
            f.to(16);
            f.block();
            f.block();
        }
        const std::string name = f.pj->name;
        tapKey(f, Key::SongK);
        if (playing) {
            f.to(f.tp.gstep / 16 * 16 + 16);
            f.block();
            f.block();
        }
        ok(name != "OLD ONE" && !strcmp(f.pj->name, "OLD ONE") && has(f.toast(), ("LOAD OF " + name).c_str()),
           "UNDO names the firmware's own song: " + f.toast());
    }
}

// One song in two slots, the first one deleted: never half of one number and half of the other. A kept work file that
// names a row there is not is from no slot.
static void testRedoToASlot(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    Rig r;
    ok(r.sv.saveSlot(4, *r.made) && r.sv.saveSlot(6, *r.made) && r.sv.saveSlot(7, *r.pj),
       "(two slots with one song, and another)");
    r.load(4);
    if (playing) {
        r.play();
        r.to(5);
    }
    r.load(6);
    if (playing) {
        r.to(32);
        r.block();
        r.block();
    }
    ok(r.ui->loadedSlot() == 6, "(the second is in) " + std::to_string(r.ui->loadedSlot()) + how);
    ok(r.sv.deleteSlot(4), "(the first one's slot is emptied)");
    r.ui->refreshCard();
    const auto tap = [&](bool again) {
        if (again) r.ui->keyDown(Key::Shift);
        tapKey(r, Key::SongK);
        if (again) r.ui->keyUp(Key::Shift);
        if (playing) {
            r.to(r.tp.gstep / 16 * 16 + 16);
            r.block();
            r.block();
        }
    };
    tap(false);
    ok(r.ui->loadedSlot() == kNoSlot, "UNDO: from no slot, it has gone: " + std::to_string(r.ui->loadedSlot()) + how);
    tap(true);
    ok(r.ui->loadedSlot() == 6, "REDO: from the second slot: " + std::to_string(r.ui->loadedSlot()) + how);
    if (playing) return;
    r.ui->startedOn({-250, false});
    ok(r.ui->loadedSlot() == kNoSlot,
       "a kept work file with a row there is not: from no slot, " + std::to_string(r.ui->loadedSlot()));
}

// A take lies where a load while stopped puts the new song's samples, so no song comes until it is kept or dropped.
static void testTakeIsOpen(uint8_t state, bool waited) {
    const std::string how = std::string(state == REC_ARMED        ? ", waiting for a sound"
                                            : state == REC_TAKING ? ", running"
                                                                  : ", not kept yet") +
        (waited ? ", STOP with the song waiting" : "");
    Rig r;
    r.sv.recOn = true;
    if (waited) {
        r.play();
        r.to(5);
        r.load(3);
        r.to(7);
    }
    r.ui->keyDown(Key::Shift);
    tapKey(r, Key::Rec);
    r.ui->keyUp(Key::Shift);
    ok(r.ui->mode() == Mode::Record, "(the REC screen)");
    tapKey(r, Key::Rec);
    r.sv.recNow.state = state;
    for (int b = 0; b < 50; ++b) {
        r.sv.now += 1;
        r.ui->tick();
    }   // until it has said RECORDING
    // the leader's STOP, or the end of the song: the panel's key is another way
    if (waited) r.tp.playing = 0;
    else r.load(3);
    for (int b = 0; b < 100; ++b) r.block();
    ok(!strcmp(r.pj->name, "OLD ONE") && r.sv.recNow.state == state && r.ui->mode() == Mode::Record,
       "no song is loaded over a recording" + how + ": " + r.pj->name);
    ok(r.toast() == "SONG NOT LOADED: A TAKE IS OPEN" && !r.sv.songWaiting && !r.ui->undoing().undos(),
       "the screen says so, nothing waits and there is nothing to undo" + how + ": " + r.toast());
    r.sv.recNow.state = REC_DONE;
    const int kept = r.sv.recKeeps;
    tapKey(r, Key::Play);
    tapKey(r, Key::Stop);
    ok(r.sv.recNow.state == REC_DONE && r.sv.recKeeps == kept, "(the take is there still)" + how);
    r.sv.recNow.state = REC_IDLE;
    r.load(3);
    for (int b = 0; b < 100; ++b) r.block();
    ok(r.isNew(), "with no take open the song loads" + how + ": " + r.toast());
}

// STOP between the press and the bar line, with the change posted already: it is made as stopped.
static void testStopOnTheWay() {
    {
        Rig r;
        r.play();
        r.to(5);
        r.load(3);
        r.to(9);
        ok(r.tp.song.waits(), "(the song has its bar line)");
        tapKey(r, Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
        ok(!r.tp.playing && r.isNew() && r.ui->loadedSlot() == 3 && !r.sv.songWaiting && r.ui->slot() == 3,
           "STOP with the change posted: it loads as it does stopped: " + r.toast());
        ok(!r.tp.song.waits() && r.tp.rowNext == RowNext::None && r.sv.songsLanded == 0,
           "and nothing is left for a bar line");
        r.sink.lanes.assign(r.sink.lanes.size(), 0);
        r.play();
        r.to(40);
        ok(r.all(0, 40, kNew) && r.isNew(), "PLAY plays it, over the next bar line too");
    }
    for (const bool again : {false, true}) {
        Rig r;
        bringIn(r, true);
        const auto back = [&](bool redo) {
            if (redo) r.ui->keyDown(Key::Shift);
            tapKey(r, Key::SongK);
            if (redo) r.ui->keyUp(Key::Shift);
        };
        if (again) {
            back(false);
            r.to(32);
            r.block();
            r.block();
        }   // UNDO has landed: REDO is what goes back now
        const std::string what = again ? "REDO" : "UNDO", from = r.pj->name;
        r.to(r.tp.gstep + 3);
        back(again);
        ok(r.tp.song.waits() && from == r.pj->name, "(" + what + " waits for its line) " + r.toast());
        tapKey(r, Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
        ok(!r.tp.song.waits() && r.tp.rowNext == RowNext::None && from != r.pj->name &&
               has(r.toast(), again ? "REDONE" : "UNDONE"),
           what + ", then STOP before the line: made as stopped: " + r.toast());
        const int undos = r.ui->undoing().undos();
        ok(undos == (again ? 1 : 0) && r.ui->undoing().redos() == (again ? 0 : 1), "once");
        r.sink.lanes.assign(r.sink.lanes.size(), 0);
        r.play();
        r.to(20);
        ok(r.all(0, 20, again ? kNew : kOld), "and that song plays on over the bar line");
        r.ui->turn(0, 1);
        for (int b = 0; b < 8; ++b) r.block();
        ok(r.ui->undoing().undos() == undos + 1, "the journal has the next turn of a knob");
    }
}

static std::vector<uint8_t> bytesOf(Rig& r, const Project& song) {
    MemSink sink;
    ok(writeProject(song, sink, r.sv.lib), "(it can be written)");
    return sink.bytes;
}
static std::vector<uint8_t> leftIn(const Rig& r, int slot) {
    const std::vector<uint8_t>& l = r.sv.left[slot];
    return l.size() < 4 ? std::vector<uint8_t>() : std::vector<uint8_t>(l.begin() + 4, l.end());
}
static std::string saidIn(Rig& r, int ms) {
    std::string out, last;
    for (int t = 0; t < ms; t += 20) {
        for (int i = 0; i < 20; ++i) r.block();
        if (const std::string s = r.toast(); !s.empty() && s != last) out += "[" + s + "]", last = s;
    }
    return out;
}
static void lands(Rig& r) {
    const auto was = r.tp.song.landed;
    for (int bar = 0; bar < 8 && r.tp.song.landed == was; ++bar) r.to(r.tp.gstep / 16 * 16 + 16);
    r.block();
    r.block();
}
static void turnBack(Rig& r, bool playing, bool again) {
    if (again) r.ui->keyDown(Key::Shift);
    tapKey(r, Key::SongK);
    if (again) r.ui->keyUp(Key::Shift);
    if (playing) lands(r);
}
// PROJECTS and OK: a load by MIDI is not the same (SongLoads::load)
static void bring(Rig& r, bool playing, int slot) {
    if (playing && !r.tp.playing) {
        r.play();
        r.to(2);
    }
    if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
    toRow(*r.ui, slot);
    tapKey(r, Key::Ok);
    if (playing) lands(r);
}
static void change(Rig& r) { r.ui->turn(1, 1); }   // HOME's TEMPO

// The card goes again before its slots were read once more: the song is still of its slot.
static void testCardOutAgain() {
    for (const bool walked : {false, true}) {
        Rig r;
        r.load(3);
        for (int i = 0; i < 400; ++i) r.block();
        const int was = r.ui->loadedSlot();
        change(r);
        r.ui->refreshCard();
        r.sv.pulled = true;
        while (walked && r.ui->readSlot()) {}
        turnBack(r, false, false);
        ok(was >= 0 && r.ui->loadedSlot() == was, "the card out: an UNDO does not take the song off its slot");
        r.sv.pulled = false;
        r.ui->refreshCard();
        while (r.ui->readSlot()) {}
        turnBack(r, false, true);
        ok(r.ui->loadedSlot() == was, "and nor does a REDO with the card back in");
    }
}

// A song of a slot keeps its changes on its own tape when another takes its place; no slot is taken for it.
static void testTapesRemember(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    const auto started = [&](Rig& r) {
        snprintf(r.pj->name, sizeof r.pj->name, "OLD ONE");
        int missing = 0;
        ok(r.sv.saveSlot(0, *r.pj) && r.sv.loadSlot(0, *r.pj, missing), "(saved, and as a load gives it)");
        ok(r.sv.saveSlot(0, *r.pj) && r.sv.loadSlot(0, *r.pj, missing),
           "(this one was made by hand: saved as a load gives it)");
        r.sv.canKeepPlaying = true;
        r.ui->startedOn({0, false});
        if (playing) {
            r.play();
            r.to(2);
        }
    };
    {
        Rig r;
        started(r);
        const std::vector<uint8_t> saved = r.sv.card[0];
        bring(r, playing, 3);
        ok(!has(saidIn(r, 6000), "CHANGES") && !r.sv.leftWrites,
           "a song that was only listened to is left without a word" + how);
        bring(r, playing, 0);
        change(r);
        const std::vector<uint8_t> old = bytesOf(r, r.ui->clean());
        ok(r.ui->edited() && old != saved, "(it has a change)");
        r.sv.leftLate = true;
        bring(r, playing, 3);
        ok(r.isNew(), "(the new song is in: " + std::string(r.pj->name) + r.toast() + ")" + how);
        ok(has(saidIn(r, 3000), "NEW ONE LOADED") && !r.sv.leftWrites, "(the card is not done with the other)");
        r.sv.leftLate = false;
        const std::string words = saidIn(r, 3000);
        ok(has(words, "OLD ONE CHANGES KEPT"), "it says that the other's changes are kept: " + words + how);
        ok(leftIn(r, 0) == old && r.sv.card[0] == saved && r.sv.card[1].empty(),
           "beside its own slot, whole, and no slot is taken" + how);
        SlotInfo si;
        ok(r.ui->slotInfo(0, si) && si.left, "PROJECTS knows" + how);
        change(r);
        saidIn(r, 25000);
        bring(r, playing, 0);
        const std::string back = r.toast();
        ok(has(back, "OLD ONE WITH YOUR CHANGES") && bytesOf(r, r.ui->clean()) == old,
           "its tape brings it with them: " + back + how);
        ok(r.ui->edited() && r.ui->unsaved() && r.ui->loadedSlot() == 0, "and no save has them yet" + how);
        saidIn(r, 6000);
        const int writes = r.sv.leftWrites;
        bring(r, playing, 0);
        ok(has(r.toast(), "OLD ONE AS SAVED") && bytesOf(r, r.ui->clean()) == saved && !r.ui->edited(),
           "once more is the save: " + r.toast() + how);
        ok(!has(saidIn(r, 6000), "KEPT") && r.sv.leftWrites == writes && leftIn(r, 0) == old,
           "with the other face as it was, not written again" + how);
        bring(r, playing, 0);
        ok(has(r.toast(), "WITH YOUR CHANGES") && bytesOf(r, r.ui->clean()) == old, "and round again" + how);
        saidIn(r, 6000);
        turnBack(r, playing, false);
        ok(bytesOf(r, r.ui->clean()) == saved && !r.ui->edited(), "UNDO of that is the saved one" + how);
        turnBack(r, playing, true);
        ok(bytesOf(r, r.ui->clean()) == old && r.ui->edited() && r.ui->loadedSlot() == 0, "REDO the changed one" + how);
        if (playing) {
            tapKey(r, Key::Stop);
            r.block();
        }
        tapKey(r, Key::File);
        toRow(*r.ui, 0);
        r.ui->keyDown(Key::Shift);
        tapKey(r, Key::Ok);
        r.ui->keyUp(Key::Shift);
        ok(!r.ui->asking() && r.sv.before[0] == saved, "over the save it came from: that is the save before" + how);
        ok(r.sv.card[0] == old && r.ui->slotInfo(0, si) && !si.left, "a save makes one of the two: " + r.toast() + how);
        bring(r, false, 3);
        bring(r, false, 0);
        ok(has(r.toast(), "OLD ONE LOADED"), "and the tape says so: " + r.toast() + how);
    }
    {
        Rig r;
        started(r);
        if (playing) {
            r.load(3);
            change(r);
            r.to(16);
            r.block();
            r.block();
            ok(r.isNew() && has(saidIn(r, 6000), "OLD ONE CHANGES KEPT"),
               "a change made while a load waits for its bar counts");
        }
    }
    {
        Rig r;
        started(r);
        change(r);
        r.sv.saveFails = true;
        bring(r, playing, 3);
        const std::string words = saidIn(r, 6000);
        ok(has(words, "OLD ONE NOT SAVED"), "a card that takes nothing: " + words + how);
        r.sv.saveFails = false;
        saidIn(r, 3000);
        turnBack(r, playing, false);
        saidIn(r, 3000);
        turnBack(r, playing, true);
        ok(has(saidIn(r, 6000), "OLD ONE CHANGES KEPT"),
           "REDO takes it away as a load does, and this time it is kept" + how);
        ok(r.sv.saveSlot(4, *r.pj), "");
        r.ui->refreshCard();
        tapKey(r, Key::File);
        toRow(*r.ui, kDemoRow);
        tapKey(r, Key::Ok);
        if (playing) lands(r);
        ok(r.ui->loadedSlot() == kDemoRow, "(the demo)");
        change(r);
        const int writes = r.sv.leftWrites;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "NOT SAVED") && r.sv.leftWrites == writes,
           "a song of the firmware's own: as ever" + how);
    }
    {
        Rig r;
        started(r);
        change(r);
        const std::vector<uint8_t> old = bytesOf(r, r.ui->clean());
        bring(r, playing, 3);
        saidIn(r, 3000);
        ok(r.sv.saveSlot(0, *r.made), "(another song goes to slot 1)");
        r.ui->refreshCard();
        while (r.ui->readSlot()) {}
        SlotInfo si;
        ok(r.ui->slotInfo(0, si) && !si.left, "what the old one was left with is not that song's" + how);
        turnBack(r, playing, false);
        ok(bytesOf(r, r.ui->clean()) == old && r.ui->loadedSlot() == kNoSlot, "UNDO brings it back, of no slot" + how);
        const int writes = r.sv.leftWrites;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "OLD ONE NOT SAVED") && r.sv.leftWrites == writes,
           "and it is not put beside a song that is not it" + how);
    }
    {
        Rig r;
        started(r);
        for (int i = 0; i < 5; ++i) change(r);
        const std::vector<uint8_t> evening = bytesOf(r, r.ui->clean());
        bring(r, playing, 3);
        saidIn(r, 6000);
        bring(r, playing, 0);
        saidIn(r, 6000);
        bring(r, playing, 0);
        ok(has(r.toast(), "AS SAVED"), "(the saved one)");
        saidIn(r, 6000);
        r.ui->turn(1, -1);
        const std::vector<uint8_t> brushed = bytesOf(r, r.ui->clean());
        const int writes = r.sv.leftWrites;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "OLD ONE NOT SAVED") && r.sv.leftWrites == writes && leftIn(r, 0) == evening,
           "the changes the tape has are not written over, and it says so" + how);
        turnBack(r, playing, false);
        ok(bytesOf(r, r.ui->clean()) == brushed, "UNDO has the brushed one" + how);
        saidIn(r, 6000);
        if (playing) {
            tapKey(r, Key::Stop);
            r.block();
        }
        saidIn(r, 3000);
        ok(r.sv.workAt.slot == 0 && r.sv.workAt.edited && r.sv.workAt.apart,
           "the kept work says which of the two it came of" + how);
        r.ui->startedOn(r.sv.workAt);
        bring(r, false, 3);
        ok(has(saidIn(r, 6000), "OLD ONE NOT SAVED") && leftIn(r, 0) == evening,
           "so after a start they are as safe" + how);
        bring(r, false, 0);
        ok(has(r.toast(), "WITH YOUR CHANGES") && bytesOf(r, r.ui->clean()) == evening,
           "and its tape brings them" + how);
        change(r);
        const std::vector<uint8_t> more = bytesOf(r, r.ui->clean());
        bring(r, false, 3);
        ok(has(saidIn(r, 6000), "CHANGES KEPT") && leftIn(r, 0) == more,
           "one that goes on from them takes their place" + how);
        bring(r, false, 0);
        saidIn(r, 6000);
        bring(r, false, 0);
        saidIn(r, 6000);
        change(r);
        tapKey(r, Key::File);
        toRow(*r.ui, 0);
        r.ui->keyDown(Key::Shift);
        tapKey(r, Key::Ok);
        r.ui->keyUp(Key::Shift);
        if (r.ui->asking()) {
            r.sv.now += 500;
            tapKey(r, Key::Ok);
        }
        tapKey(r, Key::File);
        change(r);
        bring(r, false, 3);
        ok(has(saidIn(r, 6000), "CHANGES KEPT"), "and once the saved one is saved over, there is one song again" + how);
    }
    {
        Rig r;
        started(r);
        change(r);
        const std::vector<uint8_t> old = bytesOf(r, r.ui->clean());
        const auto wire = [&](int slot) {
            r.load(slot);
            if (playing) lands(r);
        };
        wire(3);
        saidIn(r, 6000);
        for (int i = 0; i < 3; ++i) {
            wire(0);
            ok(has(r.toast(), "WITH YOUR CHANGES") && bytesOf(r, r.ui->clean()) == old,
               "a Program Change brings the same song every time" + how);
            saidIn(r, 6000);
        }
        bring(r, playing, 0);
        ok(has(r.toast(), "AS SAVED"), "(a press again brings the other)");
        saidIn(r, 6000);
        wire(0);
        ok(has(r.toast(), "WITH YOUR CHANGES") && bytesOf(r, r.ui->clean()) == old,
           "the one with changes, whatever a press has chosen" + how);
        saidIn(r, 6000);
        change(r);
        const std::vector<uint8_t> more = bytesOf(r, r.ui->clean());
        if (playing && !r.tp.playing) {
            r.play();
            r.to(2);
        }
        const auto landed = r.tp.song.landed;
        if (playing) r.load(3);
        for (int i = 0; i < 2; ++i) {
            r.load(0);
            ok(has(r.toast(), "WITH YOUR CHANGES"), "and with those made since: " + r.toast() + how);
            const bool on = r.tp.playing;
            if (playing) r.to(r.tp.gstep + 20);
            ok(bytesOf(r, r.ui->clean()) == more && r.tp.song.landed == landed && (!playing || (on && r.tp.playing)),
               "which plays on" + how);
        }
        change(r);
        const std::vector<uint8_t> last = bytesOf(r, r.ui->clean());
        bring(r, playing, 3);
        saidIn(r, 6000);
        ok(leftIn(r, 0) == last, "and all of them are on the tape once another comes" + how);
    }
    {
        Rig r;
        started(r);
        change(r);
        ok(r.sv.saveSlot(0, *r.made), "(the card that went in)");
        r.ui->refreshCard();
        const int writes = r.sv.leftWrites;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "OLD ONE NOT SAVED") && r.sv.leftWrites == writes,
           "the song of the card that went is not put beside another" + how);
        bring(r, playing, 0);
        ok(has(r.toast(), "NEW ONE LOADED"), "whose tape brings its own: " + r.toast() + how);
    }
    if (!playing) {
        Rig r;
        started(r);
        change(r);
        const std::vector<uint8_t> old = bytesOf(r, r.ui->clean());
        bring(r, false, 3);
        saidIn(r, 6000);
        tapKey(r, Key::File);
        toRow(*r.ui, 0);
        for (int i = 0; i < 2; ++i) {
            r.ui->keyDown(Key::Clear);
            tapKey(r, Key::Ok);
            r.ui->keyUp(Key::Clear);
            saidIn(r, 500);
        }
        SlotInfo si;
        ok(!r.ui->slotInfo(0, si) && r.sv.card[0].empty(), "deleted, both of it: " + r.toast());
        tapKey(r, Key::SongK);
        ok(r.ui->slotInfo(0, si) && si.left, "UNDO brings back both");
        bring(r, false, 0);
        ok(bytesOf(r, r.ui->clean()) == old, "with its changes");
    }
}
// A tape of the firmware's own takes the first free slot if the player wrote notes into it, never if it was only played
// with.
static void writes(Rig& r, int step = 3) {
    change(r);
    StepCore& s = r.pj->grounds[0].steps[step];
    setStepOn(s, !stepOn(s));
    r.ui->undoing().more();
    for (int i = 0; i < 40; ++i) r.block();
}
// A song file outside the slots, opened from FILES: it lands like a slot's, changed it gets a tape, and after the power
// went it is still nobody's slot.
static void testSongFile(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    Rig r;
    r.sv.canKeepPlaying = true;
    r.sv.songFiles["PACK/ONE.DBP"] = r.sv.card[3];
    strcpy(r.other->name, "SECOND");
    makeSong(*r.other, kNew);
    strcpy(r.other->name, "SECOND");
    ok(r.sv.writeSong("PACK/TWO.DBP", *r.other), "(another file)");
    r.ui->startedOn({0, false});
    if (playing) {
        r.play();
        r.to(2);
    }
    const auto waits = [&] {
        for (int b = 0; playing && b < 200000 && r.ui->loadedSlot() != kFileRow; ++b) r.block();
        for (int b = 0; b < 100; ++b) r.block();
    };
    static_cast<Panel&>(*r.ui).openSong("PACK/TWO.DBP");   // another one before it lands: the last one chosen comes
    if (playing) {
        ok(strcmp(r.pj->name, "SECOND"), "it waits for its bar");
        r.ui->exportSession().setKind(app::EXPORT_PACK);
        static_cast<Panel&>(*r.ui).exportSong();
        ok(!r.ui->exporting() && has(r.toast(), "NEXT SONG COMES IN FIRST"),
           "no pack of a song that leaves: " + r.toast());
    }
    for (int b = 0; b < 3; ++b) r.block();
    static_cast<Panel&>(*r.ui).openSong("PACK/ONE.DBP");
    waits();
    ok(r.ui->loadedSlot() == kFileRow && r.isNew() && !r.ui->edited() && r.tp.playing == playing,
       "a song file comes: " + r.toast() + how);
    static_cast<Panel&>(*r.ui).openSong("PACK/NONE.DBP");
    ok(has(r.toast(), "UNREADABLE") && r.isNew(), "one that is not there: " + r.toast() + how);
    ok(r.sv.workAt.slot != kNoSlot, "");
    int tapes = 0;
    for (const auto& c : r.sv.card) tapes += !c.empty();
    writes(r);
    ok(r.ui->edited(), "(changed)");
    const std::string name = r.pj->name;
    bring(r, playing, 3);
    const std::string words = saidIn(r, 6000);
    int now = 0;
    for (const auto& c : r.sv.card) now += !c.empty();
    ok(now == tapes + 1, "changed, it gets a tape of its own: " + words + how);
    // the power went
    r.ui->startedOn({kFileRow, true});
    ok(r.ui->loadedSlot() == kFileRow && r.ui->edited(), "it is known after a start" + how);
}

static void testWrittenTape(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    const auto started = [&](Rig& r, int row) {
        ok(r.sv.saveSlot(0, *r.pj), "");
        r.sv.canKeepPlaying = true;
        r.ui->refreshCard();
        r.ui->startedOn({0, false});
        tapKey(r, Key::File);
        toRow(*r.ui, row);
        tapKey(r, Key::Ok);
        if (playing) {
            r.play();
            r.to(2);
        }
        ok(r.ui->loadedSlot() == row && !r.ui->edited(), "(the tape is in)");
        saidIn(r, 3000);
    };
    const auto shelf = [](Rig& r) {
        int n = 0;
        for (const auto& c : r.sv.card) n += !c.empty();
        return n;
    };
    {
        for (int row = kDemoRow; row < 0; ++row) {
            Rig r;
            started(r, row);
            const int had = shelf(r);
            change(r);
            r.ui->turn(0, 5);
            r.pj->sounds[2].mute ^= 1;
            r.pj->sounds[1].params[0] += 1;
            r.pj->grounds[1].lanes[0].len = 7;
            ok(r.ui->edited(), "(changed)");
            bring(r, playing, 3);
            const std::string words = saidIn(r, 6000);
            ok(has(words, "NOT SAVED") && shelf(r) == had,
               "a tape that was played with takes no slot: " + std::string(factoryProjectName(row - kDemoRow)) + " " +
                   words + how);
            if (row == kDemoRow + 3) row = -2;   // a sample of them
        }
    }
    for (const bool off : {false, true}) {   // a brushed knob is not kept, notes take a slot
        const std::string with = off ? how + ", over a power-off" : how;
        Rig r;
        started(r, kNewRow);
        bring(r, playing, 0);
        saidIn(r, 6000);
        change(r);
        const std::vector<uint8_t> evening = bytesOf(r, r.ui->clean());
        bring(r, playing, 3);
        saidIn(r, 6000);
        const auto apart = [&] {
            if (r.ui->loadedSlot() != 0) {
                bring(r, playing, 0);
                saidIn(r, 6000);
            }
            bring(r, playing, 0);
            ok(has(r.toast(), "AS SAVED"), "(the saved one: " + r.toast() + ")");
            saidIn(r, 6000);
        };
        const auto sleeps = [&] {
            if (!off) return;
            if (r.tp.playing) {
                tapKey(r, Key::Stop);
                r.block();
            }
            saidIn(r, 3000);
            r.ui->startedOn(r.sv.workAt);
            if (playing) {
                r.play();
                r.to(2);
            }
        };
        apart();
        r.ui->turn(1, -1);
        sleeps();
        const int had = shelf(r);
        bring(r, playing, 3);
        std::string words = saidIn(r, 6000);
        ok(has(words, "NOT SAVED") && shelf(r) == had && leftIn(r, 0) == evening,
           "a knob brushed on it takes no slot: " + words + with);
        apart();
        writes(r);
        const std::vector<uint8_t> mine = bytesOf(r, r.ui->clean());
        sleeps();
        bring(r, playing, 3);
        words = saidIn(r, 6000);
        ok(has(words, "KEPT: SLOT 2") && shelf(r) == had + 1 && r.sv.card[1] != mine && leftIn(r, 0) == evening,
           "notes do: " + words + with);
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == 1 && !r.ui->edited() && bytesOf(r, r.ui->clean()) == r.sv.card[1],
           "UNDO brings it as the song of that slot" + with);
        saidIn(r, 3000);
        for (auto& c : r.sv.card)
            if (c.empty()) c = r.sv.card[1];
        r.ui->refreshCard();
        apart();
        writes(r, 6);
        bring(r, playing, 3);
        words = saidIn(r, 6000);
        ok(has(words, "NO EMPTY SLOT") && leftIn(r, 0) == evening, "with every slot taken it says so: " + words + with);
    }
    {
        Rig r;
        started(r, kNewRow);
        bring(r, playing, 0);
        saidIn(r, 6000);
        change(r);
        bring(r, playing, 3);
        saidIn(r, 6000);
        bring(r, playing, 0);
        saidIn(r, 6000);
        bring(r, playing, 0);
        saidIn(r, 6000);
        writes(r);
        const int had = shelf(r);
        r.sv.saveFails = true;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "NOT SAVED") && shelf(r) == had, "a card that takes nothing" + how);
        r.sv.saveFails = false;
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == 0 && r.ui->edited(), "UNDO has it, of its own tape again" + how);
        saidIn(r, 3000);
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "KEPT: SLOT 2") && shelf(r) == had + 1, "and this time it gets its slot" + how);
    }
    {
        Rig r;
        started(r, kNewRow);
        const int had = shelf(r);
        writes(r);
        r.sv.leftLate = true;
        bring(r, playing, 3);
        ok(shelf(r) == had, "(not on the card yet)");
        SlotInfo si;
        ok(r.ui->slotInfo(1, si) && madeUp(si.name),
           "PROJECTS has it in the first free slot at once, under a name of its own" + how);
        const std::string name = si.name;
        r.sv.leftLate = false;
        const std::string words = saidIn(r, 3000);
        ok(has(words, (name + " KEPT: SLOT 2").c_str()), "and it is said: " + words + how);
        const std::vector<uint8_t> mine = r.sv.card[1];
        ok(shelf(r) == had + 1, "one tape more" + how);
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == 1 && !r.ui->edited() && r.pj->name == name && bytesOf(r, r.ui->clean()) == mine,
           "UNDO brings it back as the song of that slot" + how);
        turnBack(r, playing, true);
        ok(!has(saidIn(r, 6000), "KEPT") && shelf(r) == had + 1, "left again it takes no second one" + how);
        turnBack(r, playing, false);
        writes(r);
        const std::vector<uint8_t> more = bytesOf(r, r.ui->clean());
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "CHANGES KEPT") && shelf(r) == had + 1 && leftIn(r, 1) == more && r.sv.card[1] == mine,
           "changed and left again: beside that slot, as any song of one" + how);
        if (playing) {
            tapKey(r, Key::Stop);
            r.block();
        }
        tapKey(r, Key::File);
        toRow(*r.ui, kNewRow);
        tapKey(r, Key::Ok);
        ok(r.ui->loadedSlot() == kNewRow, "(the same tape once more)");
        writes(r, 5);
        if (playing) {
            r.play();
            r.to(2);
        }
        bring(r, playing, 3);
        const std::string second = saidIn(r, 6000);
        ok(has(second, " KEPT: SLOT 3") && !has(second, name.c_str()) && shelf(r) == had + 2,
           "a second song from one tape has another name: " + second + how);
    }
    {   // the device started with it, so nobody has seen the tape as it was dealt
        Rig r;
        started(r, kNewRow);
        r.ui->startedOn({(int16_t)kNewRow, true});
        change(r);
        const int had = shelf(r);
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "NOT SAVED") && shelf(r) == had,
           "over a power-off, a tape that was played with is that tape" + how);
        Rig q;
        started(q, kNewRow);
        q.ui->startedOn({(int16_t)kNewRow, true});
        q.load(3);
        if (playing) {
            writes(q);
            q.to(16);
            q.block();
            q.block();
            ok(has(saidIn(q, 6000), "KEPT: SLOT 2"), "a note while the next one waits counts");
        }
    }
    {
        Rig r;
        started(r, kNewRow);
        writes(r);
        ok(r.sv.saveSlot(5, r.ui->clean()), "(it got its slot)");
        r.ui->refreshCard();
        const int had = shelf(r);
        r.ui->startedOn({(int16_t)kNewRow, true});
        bring(r, playing, 3);
        ok(!has(saidIn(r, 6000), "KEPT") && shelf(r) == had,
           "a song that a slot has just so takes no second one" + how);
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == 5, "and it is that slot's" + how);
    }
    {
        Rig r;
        started(r, kNewRow);
        writes(r);
        const int had = shelf(r);
        r.sv.saveFails = true;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), "NOT SAVED") && shelf(r) == had, "a card that takes nothing" + how);
        r.sv.saveFails = false;
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == kNewRow && r.ui->edited(), "UNDO: from its tape, and no slot has it" + how);
        saidIn(r, 3000);
        turnBack(r, playing, true);
        ok(has(saidIn(r, 6000), "KEPT: SLOT 2"), "REDO keeps it" + how);
    }
    {   // another firmware's file is no free slot
        Rig r;
        for (int i = 1; i < kCardSlots; ++i) ok(r.sv.saveSlot(i, i == 3 ? *r.made : *r.pj), "");
        started(r, kNewRow);
        writes(r);
        const auto had = r.sv.card[7];
        bring(r, playing, 3);
        const std::string words = saidIn(r, 6000);
        ok(has(words, "NO EMPTY SLOT: RIGHT S BRINGS BACK") && r.sv.card[7] == had,
           "a full shelf keeps nothing and says so: " + words + how);
        turnBack(r, playing, false);
        ok(r.ui->loadedSlot() == kNewRow && r.ui->edited(), "UNDO still has it" + how);
    }
}
// The one that left is out of the second project before that is read over.
static void testKeepsInTime() {
    Rig r;
    ok(r.sv.saveSlot(0, *r.pj) && r.sv.saveSlot(6, *r.made), "(three songs on the card)");
    r.ui->startedOn({0, false});
    change(r);
    const std::vector<uint8_t> old = bytesOf(r, r.ui->clean());
    r.play();
    r.to(5);
    r.load(3);
    while (r.tp.song.settled == r.tp.song.landed && r.tp.gstep < 40) {
        r.seq->process(32, r.sv.now);
        ++r.sv.now;
        if (r.tp.song.landed == r.tp.song.settled) r.ui->tick();
    }
    ok(r.tp.song.settled != r.tp.song.landed, "(half in)");
    r.load(6);
    saidIn(r, 3000);
    ok(leftIn(r, 0) == old, "a second load at once loses nothing");
}

// Packed a part a pass while it plays: the card gets the song of the moment it was copied.
static void testKeptOfOneMoment() {
    struct Hand {
        const char* does;
        void (*fn)(Rig&);
    };
    const Hand hands[] = {
        {"a knob", [](Rig& r) { change(r); }},
        {"notes", [](Rig& r) { writes(r); }},
        {"another Ground",
         [](Rig& r) {
             midi::Control c;
             c.what = midi::Ctl::Ground;
             c.index = 1;
             r.ui->midiControl(c);
         }},
        {"a take",
         [](Rig& r) {
             tapKey(r, Key::Rec);
             r.to(r.tp.gstep + 2);
             change(r);
             r.to(r.tp.gstep + 2);
             change(r);
             tapKey(r, Key::Rec);
         }},
        {"another song", [](Rig& r) { r.load(3); }},
        {"a changed song left, and UNDO",
         [](Rig& r) {
             change(r);
             r.load(3);
             lands(r);
             tapKey(r, Key::SongK);
             lands(r);
         }},
        {"a change and a save",
         [](Rig& r) {
             writes(r);
             change(r);
             tapKey(r, Key::File);
             r.ui->keyDown(Key::Shift);
             tapKey(r, Key::Ok);
             r.ui->keyUp(Key::Shift);
         }},
    };
    for (const Hand& h : hands)
        for (int at = 1; at < 20; at += 3) {
            Rig r;
            ok(r.sv.saveSlot(0, *r.pj), "");
            r.ui->startedOn({0, false});
            r.pj->rowLoop = 1;
            r.sv.canKeepPlaying = true;
            r.sv.packEvery = 1;
            r.play();
            r.to(2);
            change(r);
            for (int i = 0; i < 400000 && !r.sv.packing; ++i) r.block();
            ok(r.sv.packing, "(a keep has begun)");
            const std::vector<uint8_t> moment = r.sv.packMoment;
            for (int i = 0; i < at; ++i) r.ui->tick();
            const bool half = r.sv.packing;
            h.fn(r);
            saidIn(r, 1000);
            ok(half && !r.sv.packTorn && r.sv.packed,
               std::string("a song half packed, then ") + h.does + ": what the card gets is one moment's, after " +
                   std::to_string(at) + " parts");
        }
}

// The same, read from where the next song will wait.
static void testLeftOfOneMoment() {
    struct Hand {
        const char* does;
        void (*fn)(Rig&);
    };
    const Hand hands[] = {
        {"a knob", [](Rig& r) { change(r); }},
        {"another tape", [](Rig& r) { r.load(5); }},
        {"one of the firmware's",
         [](Rig& r) {
             tapKey(r, Key::File);
             toRow(*r.ui, kNewRow);
             tapKey(r, Key::Ok);
         }},
        {"UNDO on the bar",
         [](Rig& r) {
             tapKey(r, Key::SongK);
             lands(r);
         }},
        {"UNDO, REDO and a change",
         [](Rig& r) {
             tapKey(r, Key::SongK);
             lands(r);
             r.ui->keyDown(Key::Shift);
             tapKey(r, Key::SongK);
             r.ui->keyUp(Key::Shift);
             lands(r);
             change(r);
         }},
        {"STOP and a load",
         [](Rig& r) {
             tapKey(r, Key::Stop);
             r.load(5);
         }},
    };
    for (const Hand& h : hands)
        for (int at = 1; at < 20; at += 3) {
            Rig r;
            ok(r.sv.saveSlot(0, *r.pj) && r.sv.saveSlot(5, *r.pj), "");
            r.ui->refreshCard();
            r.ui->startedOn({0, false});
            r.pj->rowLoop = 1;
            r.play();
            r.to(2);
            change(r);
            r.load(3);
            for (int i = 0; i < 400000 && !r.sv.leftPacking; ++i) r.block();
            ok(r.sv.leftPacking, "(a song left with changes is on its way)");
            for (int i = 1; i < at; ++i) r.ui->tick();
            const bool half = r.sv.leftPacking;
            const std::vector<uint8_t> moment = r.sv.leftMoment;
            h.fn(r);
            saidIn(r, 1000);
            const std::vector<uint8_t>& l = r.sv.left[0];
            ok(half && !r.sv.leftTorn && l.size() > 4 && std::vector<uint8_t>(l.begin() + 4, l.end()) == moment,
               std::string("a song that left half packed, then ") + h.does + ": the card has it as it left, after " +
                   std::to_string(at) + " parts");
        }
}

static void onTheTape(Rig& r, int row, bool playing) {
    r.ui->refreshCard();
    r.ui->startedOn({0, false});
    tapKey(r, Key::File);
    toRow(*r.ui, row);
    tapKey(r, Key::Ok);
    writes(r);
    if (playing) {
        r.play();
        r.to(2);
    }
    saidIn(r, 3000);
}

// The song that leaves gets its slot and numbered name only as REDO takes it (the card failed the first time).
static void testNameStaysBehind(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    for (const int row : {kDemoRow, kNewRow}) {
        Rig r;
        onTheTape(r, row, playing);
        r.sv.saveFails = true;
        bring(r, playing, row);
        saidIn(r, 6000);
        const std::string name = r.pj->name;
        const int from = r.ui->loadedSlot();
        r.sv.saveFails = false;
        snprintf(r.made->name, sizeof r.made->name, "%s", name.c_str());
        ok(r.sv.saveSlot(1, *r.made), "(another song of that name comes to the card)");
        r.ui->refreshCard();
        turnBack(r, playing, false);
        saidIn(r, 6000);
        ok(r.ui->edited(), "(UNDO: the written one)" + how);
        turnBack(r, playing, true);
        saidIn(r, 6000);
        SlotInfo si;
        ok(r.sv.slotInfo(0, si) && madeUp(si.name),
           "REDO: the written one is on the card, " + std::string(si.name) + how);
        ok(r.pj->name == name && r.ui->loadedSlot() == from && !r.ui->edited(),
           "and the tape is itself: '" + std::string(r.pj->name) + "' of " + std::to_string(r.ui->loadedSlot()) +
               ", not '" + name + "' of " + std::to_string(from) + how);
        turnBack(r, playing, false);
        saidIn(r, 6000);
        ok(std::string(r.pj->name) == si.name && r.ui->loadedSlot() == 0 && !r.ui->edited() &&
               bytesOf(r, r.ui->clean()) == r.sv.card[0],
           "UNDO: the written one is of its slot, '" + std::string(r.pj->name) + "' of " +
               std::to_string(r.ui->loadedSlot()) + how);
    }
}

// The slot has what STOP would have kept.
static void testTakeGoesAlong() {
    std::vector<uint8_t> kept[2];
    for (const bool loads : {false, true}) {
        Rig r;
        onTheTape(r, kNewRow, false);
        r.ui->keyDown(Key::Shift);
        tapKey(r, Key::Lane);
        r.ui->keyUp(Key::Shift);
        tapKey(r, Key::Rec);
        tapKey(r, Key::Play);
        ok(!r.pj->rowLen && r.ui->recKeeps(), "(a song is being made)");
        r.to(40);
        if (!loads) tapKey(r, Key::Stop);
        bring(r, false, 3);
        saidIn(r, 6000);
        kept[loads] = r.sv.card[0];
        static Project back;
        int missing = 0;
        ok(r.sv.loadSlot(0, back, missing) && back.rowLen,
           "the song made is on the card" + std::string(loads ? ", left by a load" : ""));
    }
    ok(kept[0] == kept[1], "a load keeps of a recording what STOP does");
}

// `swapped`: the promised slot was empty, and the card that comes back has a song there.
static void testPromiseNotKept(bool playing, bool swapped) {
    const std::string how = std::string(swapped ? ", another card" : "") + (playing ? ", playing" : ", stopped");
    Rig r;
    if (!swapped) {
        r.sv.saveSlot(0, *r.pj);
        r.ui->refreshCard();
        r.ui->startedOn({0, false});
        change(r);
    } else {
        onTheTape(r, kNewRow, false);
    }
    if (playing) {
        r.play();
        r.to(2);
    }
    saidIn(r, 1500);
    r.sv.pulled = true;
    r.ui->cardNews(Toast::NoCard);
    if (!swapped) {
        bring(r, playing, kNewRow);
        ok(has(saidIn(r, 4000), "NOT SAVED"), "(the first says so)" + how);
        SlotInfo si;
        ok(r.ui->slotInfo(0, si), "a card that does not answer empties no slot" + how);
        writes(r);
        saidIn(r, 1500);
    }
    bring(r, playing, kDemoRow);
    ok(has(saidIn(r, 4000), "NOT SAVED"), "(the one with notes too)" + how);
    if (swapped) {
        SlotInfo si;
        ok(!r.ui->slotInfo(0, si), "the slot it did not reach is empty still" + how);
    }
    r.sv.pulled = false;
    if (swapped) r.sv.saveSlot(0, *r.made);
    r.ui->refreshCard();
    r.ui->cardNews(Toast::None);
    saidIn(r, 3000);
    turnBack(r, playing, false);
    saidIn(r, 4000);
    ok(r.ui->loadedSlot() != 0 && r.ui->edited(),
       "UNDO: it is not called saved in a slot it never reached, " + std::to_string(r.ui->loadedSlot()) + how);
    if (playing) tapKey(r, Key::Stop);
    const std::vector<uint8_t> was = r.sv.card[0];
    if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
    toRow(*r.ui, 0);
    r.ui->keyDown(Key::Shift);
    tapKey(r, Key::Ok);
    r.ui->keyUp(Key::Shift);
    ok(!was.empty() && r.sv.card[0] == was && has(r.toast(), " REPLACES "),
       "and a SAVE there asks: " + r.toast() + how);
}

static void testOtherCard(bool playing, bool same, bool loaded) {
    const std::string how = std::string(same ? ", the same card" : ", another card") +
        (loaded ? ", a song loaded" : ", a song started with") + (playing ? ", playing" : ", stopped");
    for (const int rests : {0, 5000}) {
        Rig r;
        if (loaded) bring(r, false, 3);
        else {
            r.sv.saveSlot(3, *r.pj);
            r.ui->refreshCard();
            r.ui->startedOn({3, false});
        }
        saidIn(r, 1500);
        ok(r.ui->loadedSlot() == 3, "(the song of slot 4)" + how);
        if (playing) {
            r.play();
            r.to(2);
        }
        r.sv.pulled = true;
        r.ui->cardNews(Toast::NoCard);
        saidIn(r, 3000);
        r.sv.pulled = false;
        if (!same) {
            makeFactoryProject(5, *r.made);
            r.sv.saveSlot(3, *r.made);
        }
        r.ui->refreshCard();   // main.cpp, cardStartedAgain
        r.ui->cardNews(Toast::None);
        saidIn(r, rests);
        ok(r.ui->rowLoaded(3) == same, "slot 4 is the song's own on its own card alone" + how);
        const std::vector<uint8_t> was = r.sv.card[3];
        if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
        toRow(*r.ui, 3);
        const auto save = [&] {
            r.ui->keyDown(Key::Shift);
            tapKey(r, Key::Ok);
            r.ui->keyUp(Key::Shift);
        };
        save();
        ok(has(r.toast(), " REPLACES ") != same,
           "SAVE asks before it writes over another card's song, and not on its own: " + r.toast() + how);
        ok(same || r.sv.card[3] == was, "and has written nothing" + how);
        if (same) continue;
        saidIn(r, 500);
        save();
        ok(r.sv.card[3] != was && r.ui->rowLoaded(3), "again, and it is there: " + r.toast() + how);
    }
}

// The card does not answer the moment it is back.
static void testOtherCardLate(bool same) {
    const std::string how = same ? ", the same card" : ", another card";
    const auto other = [&](Rig& r) {
        r.sv.pulled = false;
        if (!same) {
            makeFactoryProject(5, *r.made);
            r.sv.saveSlot(3, *r.made);
        }
    };
    const auto saves = [&](Rig& r) {
        const std::vector<uint8_t> was = r.sv.card[3];
        if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
        toRow(*r.ui, 3);
        r.ui->keyDown(Key::Shift);
        tapKey(r, Key::Ok);
        r.ui->keyUp(Key::Shift);
        ok(has(r.toast(), " REPLACES ") != same && (same || r.sv.card[3] == was),
           "SAVE asks on another card alone: " + r.toast() + how);
    };
    {
        Rig r;
        r.play();
        r.to(3);
        r.load(3);
        ok(comes(r, "NEW ONE"), "(it waits for the bar)" + how);
        r.readsIn();
        r.sv.pulled = true;
        r.ui->cardNews(Toast::NoCard);
        r.to(6);
        other(r);
        r.ui->refreshCard();
        r.ui->cardNews(Toast::None);
        r.to(20);
        ok(!strcmp(r.pj->name, "NEW ONE") && r.ui->rowLoaded(3) == same,
           "it lands, and slot 4 is its own only on the card it was read from" + how);
        saves(r);
    }
    {
        Rig r;
        bring(r, false, 3);
        saidIn(r, 1500);
        r.sv.pulled = true;
        r.ui->cardNews(Toast::NoCard);
        r.ui->refreshCard();
        r.ui->cardNews(Toast::None);
        saidIn(r, 300);
        other(r);
        saves(r);
    }
}

// A SAVE before the card was looked through waits for that, and nothing that takes the song away gets ahead of it.
static void testSaveWaits(bool playing) {
    enum { Rests, Loads, Undoes, Deletes, Elsewhere, Twice, Out, Swapped, kWays };
    for (int way = 0; way < kWays; ++way) {
        const std::string how = " (way " + std::to_string(way) + (playing ? ", playing)" : ", stopped)");
        Rig r;
        makeFactoryProject(5, *r.made);
        r.sv.saveSlot(4, *r.made);
        r.ui->refreshCard();
        bring(r, false, 3);
        if (playing) {
            r.play();
            r.to(2);
        }
        change(r);
        saidIn(r, 1500);
        const int kept = r.sv.keeps;
        r.sv.cardChecks = true;
        const std::vector<uint8_t> was = r.sv.card[3];
        const auto save = [&](int slot) {
            if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
            toRow(*r.ui, slot);
            for (int k = 0; k < 2; ++k) {   // it asks
                r.ui->keyDown(Key::Shift);
                tapKey(r, Key::Ok);
                r.ui->keyUp(Key::Shift);
                saidIn(r, 500);
            }
        };
        save(3);
        ++r.pj->bpm;
        saidIn(r, 3000);
        ok(r.sv.card[3] == was && r.ui->saveWaits() && has(r.toast(), "CHECKS CARD"),
           "it says what it waits for: " + r.toast() + how);
        ok(r.sv.keeps == kept, "and the kept work holds nobody up either" + how);
        const auto tempo = [&](int slot) {
            static Project back;
            int missing = 0;
            return r.sv.loadSlot(slot, back, missing) ? back.bpm : 0;
        };
        const int now = r.pj->bpm;
        if (way == Rests) toRow(*r.ui, 7);
        if (way == Loads) r.load(4);
        if (way == Undoes)
            for (int k = 0; k < 2; ++k) tapKey(r, Key::SongK);
        if (way == Deletes) {
            toRow(*r.ui, 3);
            for (int k = 0; k < 2; ++k) {
                r.ui->keyDown(Key::Clear);
                tapKey(r, Key::Ok);
                r.ui->keyUp(Key::Clear);
                saidIn(r, 500);
            }
        }
        if (way == Elsewhere) save(8);
        if (way == Twice) save(3);
        if (way == Out || way == Swapped) {
            r.sv.pulled = true;
            r.ui->cardNews(Toast::NoCard);
            if (way == Out) saidIn(r, 100);
            r.sv.pulled = false;
            r.ui->refreshCard();
            r.ui->cardNews(Toast::None);
        }
        if (way == Loads || way == Elsewhere) ok(tempo(3) == now, "what takes its place lets it go first" + how);
        else if (way == Deletes) ok(r.sv.card[3].empty() && !r.ui->saveWaits(), "deleted, it does not come back" + how);
        else ok(r.sv.card[3] == was, "it waits on" + how);
        r.sv.cardChecks = false;
        saidIn(r, 1500);
        ok(!r.ui->saveWaits(), "nothing waits" + how);
        if (way == Out || way == Swapped) {
            ok(r.sv.card[3] == was && r.ui->edited(), "a card that was out gets nothing unasked" + how);
            continue;
        }
        if (way == Deletes) {
            ok(r.sv.card[3].empty(), "deleted" + how);
            continue;
        }
        ok(tempo(3) == (way == Undoes ? r.pj->bpm : now), "saved as it is by then" + how);
        if (way == Rests)
            ok(r.ui->slot() == 7 && r.ui->rowLoaded(3) && !r.ui->edited(), "PROJECTS stays where it was" + how);
        if (way == Elsewhere) ok(tempo(8) == now && r.ui->rowLoaded(8), "and the second" + how);
        if (!playing) ok(way == Loads || r.sv.keeps > kept, "the work is kept" + how);
    }
}

static void testSaveOverComing() {
    Rig r;
    onTheTape(r, kNewRow, false);
    r.sv.leftLate = true;
    bring(r, false, 3);
    saidIn(r, 200);
    SlotInfo si;
    ok(r.ui->slotInfo(0, si), "(it is shown in slot 1 meanwhile)");
    const std::string name = si.name;
    if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
    toRow(*r.ui, 0);
    r.ui->keyDown(Key::Shift);
    tapKey(r, Key::Ok);
    r.ui->keyUp(Key::Shift);
    ok(has(r.toast(), " REPLACES "), "SAVE asks: " + r.toast());
    r.sv.leftLate = false;
    saidIn(r, 3000);
    int missing = 0;
    static Project back;
    ok(r.sv.loadSlot(0, back, missing) && name == back.name && !r.ui->rowLoaded(0),
       "slot 1 has the song that was on its way: " + std::string(back.name));
}

static void testLeftovers(bool playing) {
    const std::string how = playing ? ", playing" : ", stopped";
    const auto toTape = [&](Rig& r, int row) {
        r.sv.saveSlot(0, *r.pj);
        r.ui->refreshCard();
        r.ui->startedOn({0, false});
        bring(r, false, row);
        saidIn(r, 3000);
        if (playing) {
            r.play();
            r.to(2);
        }
    };
    {
        Rig r;
        toTape(r, kNewRow);
        change(r);
        bring(r, playing, 3);
        change(r);
        bring(r, false, kDemoRow);   // playing: it lands while the words are read
        const std::string words = saidIn(r, 9000);
        ok(has(words, "PORCH LIGHT NOT SAVED") && has(words, "NEW ONE CHANGES KEPT"),
           "both songs that left have their word: " + words + how);
    }
    {
        Rig r;
        toTape(r, kNewRow);
        writes(r);
        for (int i = 1; i < kCardSlots; ++i)
            if (r.sv.card[i].empty()) r.sv.saveSlot(i, *r.made);
        r.ui->refreshCard();
        bring(r, playing, 3);
        r.sv.readFails = true;
        bring(r, false, 5);
        r.sv.readFails = false;
        const std::string words = saidIn(r, 300) + (tapKey(r, Key::Lane), saidIn(r, 6000));
        ok(has(words, "NO EMPTY SLOT"), "NO EMPTY SLOT outlives a slot that cannot be read: " + words + how);
    }
    {
        Rig r;
        toTape(r, kNewRow);
        writes(r);
        bring(r, playing, kNewRow);
        saidIn(r, 6000);
        writes(r, 5);
        const Project second = *r.pj;
        bring(r, playing, 3);
        ok(has(saidIn(r, 6000), " KEPT"), "(the second song has a slot)" + how);
        const auto shelf = [&] {
            int n = 0;
            for (const auto& c : r.sv.card) n += !c.empty();
            return n;
        };
        const int had = shelf();
        if (r.tp.playing) tapKey(r, Key::Stop);
        *r.pj = second;
        r.ui->startedOn({(int16_t)kNewRow, true});
        if (playing) {
            r.play();
            r.to(2);
        }
        bring(r, playing, 3);
        const std::string words = saidIn(r, 6000);
        ok(!has(words, "KEPT") && shelf() == had, "and that is its slot after a power cut: " + words + how);
        turnBack(r, playing, false);
        ok(madeUp(r.pj->name) && !r.ui->edited() && r.ui->loadedSlot() >= 0,
           "under the name it has there: " + std::string(r.pj->name) + how);
    }
    {
        Rig r;
        toTape(r, kNewRow);
        bring(r, playing, 3);
        saidIn(r, 3000);
        bring(r, playing, kDemoRow);
        saidIn(r, 3000);
        makeFactoryProject(5, *r.made);
        r.sv.saveSlot(3, *r.made);
        r.ui->refreshCard();
        turnBack(r, playing, false);
        saidIn(r, 3000);
        ok(!strcmp(r.pj->name, "NEW ONE") && r.ui->edited() && r.ui->loadedSlot() == kNoSlot,
           "UNDO to a song no slot has any more: it counts as changed" + how);
        bring(r, playing, kDemoRow);
        const std::string words = saidIn(r, 6000);
        ok(has(words, "NEW ONE NOT SAVED"), "and leaves with a word: " + words + how);
    }
    {
        Rig r;
        toTape(r, kNewRow);
        r.sv.saveSlot(2, *r.pj);
        r.ui->refreshCard();
        const std::string was = r.pj->name;
        if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
        toRow(*r.ui, 5);
        r.sv.saveFails = true;
        const auto save = [&] {
            r.ui->keyDown(Key::Shift);
            tapKey(r, Key::Ok);
            r.ui->keyUp(Key::Shift);
        };
        save();
        ok(r.pj->name == was, "a refused save: " + std::string(r.pj->name) + how);
        r.sv.saveFails = false;
        save();
        ok(madeUp(r.pj->name), "one the card takes has a name of its own: " + std::string(r.pj->name) + how);
    }
}
static void testPlayedWith() {
    Rig r;
    r.sv.canKeepPlaying = true;
    makeFactoryProject(kNewRow + kFactoryProjects, *r.pj);
    r.pj->bpm += 3;
    r.ui->startedOn({(int16_t)kNewRow, true});
    r.play();
    r.to(2);
    change(r);
    saidIn(r, 60000);
    ok(r.sv.playKeeps > 0 && r.sv.workAt.edited && r.sv.workAt.nudged,
       "kept while playing, it is a tape that was played with: " + std::to_string(r.sv.playKeeps));
}

// It has the memory for minutes: what plays now goes to the card before it, whatever the card does.
static void testShowUnderCheck() {
    for (const bool save : {false, true}) {
        Rig r;
        bring(r, false, 3);
        change(r);
        r.sv.cardChecks = true;
        if (save) {
            tapKey(r, Key::File);
            for (int k = 0; k < 2; ++k) {   // it asks
                r.ui->keyDown(Key::Shift);
                tapKey(r, Key::Ok);
                r.ui->keyUp(Key::Shift);
                saidIn(r, 500);
            }
            ok(r.ui->saveWaits(), "(a save waits)");
        }
        const int kept = r.sv.keeps;
        const auto was = r.sv.card[3];
        ok(r.ui->startShow() && r.sv.keeps == kept + 1, "the work is kept as a show starts, check or not");
        ok((r.sv.card[3] != was) == save && r.sv.workAt.edited == !save, "after the save that waited");
    }
}

// A slot's two saves and the song with changes: none comes in another's place, whatever is pressed around them.
static void testLastSave() {
    for (const bool playing : {false, true}) {
        const std::string how = playing ? ", playing" : ", stopped";
        std::vector<uint8_t> first, second;
        const auto edit = [](Rig& r) {
            tapKey(r, Key::Lane);
            change(r);
        };
        const auto begins = [&](Rig& r) {
            makeFactoryProject(5, *r.made);
            r.sv.saveSlot(4, *r.made);
            r.ui->refreshCard();
            bring(r, false, 3);
            edit(r);
            tapKey(r, Key::File);
            toRow(*r.ui, 3);
        };
        const auto save = [&](Rig& r) {
            if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
            toRow(*r.ui, 3);
            r.ui->keyDown(Key::Shift);
            tapKey(r, Key::Ok);
            r.ui->keyUp(Key::Shift);
        };
        const auto plays = [&](Rig& r) {
            if (!playing) return;
            r.play();
            r.to(2);
        };
        const auto picks = [&](Rig& r) {   // LAST SAVE, not yet pressed
            if (r.ui->mode() != Mode::ProjectM) tapKey(r, Key::File);
            toRow(*r.ui, 3);
            saidIn(r, 1100);
            r.ui->turn(2, -1);
            ok(r.ui->saveBefore() != nullptr, "(LAST SAVE is there)" + how);
        };
        const auto now = [](Rig& r) { return bytesOf(r, r.ui->clean()); };
        const auto ready = [&](Rig& r) {
            begins(r);
            save(r);
            saidIn(r, 1100);
            edit(r);
            save(r);
            first = r.sv.before[3];
            second = r.sv.card[3];
            ok(!first.empty() && first != second && now(r) == second, "(two saves)" + how);
            saidIn(r, 1100);
            plays(r);
        };
        const auto brings = [&](Rig& r) {
            picks(r);
            tapKey(r, Key::Ok);
            if (playing) lands(r);
        };
        {
            Rig r;
            ready(r);
            brings(r);
            ok(now(r) == first, "LAST SAVE brings it" + how);
            saidIn(r, 1500);
            bring(r, playing, 4);
            saidIn(r, 3000);
            ok(r.sv.left[3].empty(), "only listened to, it is no song with changes" + how);
            bring(r, playing, 3);
            ok(now(r) == second, "and the slot brings the newest" + how);
            brings(r);
            edit(r);
            const auto changed = now(r);
            bring(r, playing, 4);
            saidIn(r, 3000);
            ok(leftIn(r, 3) == changed, "changed, it is kept" + how);
        }
        {
            Rig r;
            ready(r);
            edit(r);
            bring(r, playing, 4);
            saidIn(r, 3000);
            bring(r, playing, 3);
            saidIn(r, 3000);
            bring(r, playing, 3);
            ok(now(r) == second && !r.sv.left[3].empty(), "(as saved, with changes beside it)" + how);
            saidIn(r, 3000);
            save(r);
            ok(r.ui->asking() && !r.sv.left[3].empty(), "a save asks before it drops them" + how);
            saidIn(r, 500);
            save(r);
            ok(r.sv.left[3].empty() && r.sv.card[3] == second && r.sv.before[3] == first,
               "and drops them, though the song is saved already: " + r.toast() + how);
            bring(r, playing, 4);
            bring(r, playing, 3);
            ok(now(r) == second, "so the song just saved is what comes" + how);
        }
        {
            Rig r;
            ready(r);
            r.sv.leftLate = true;
            edit(r);
            brings(r);
            saidIn(r, 200);
            save(r);
            ok(r.ui->asking() && r.sv.card[3] == second, "changes on their way to the card count: it asks" + how);
        }
        {
            Rig r;
            ready(r);
            edit(r);
            const auto changed = now(r);
            r.sv.cardChecks = true;
            save(r);
            saidIn(r, 500);
            ok(r.ui->saveWaits(), "(a save waits)" + how);
            brings(r);
            r.sv.cardChecks = false;
            saidIn(r, 3000);
            ok(now(r) == first && r.sv.card[3] == second && r.sv.before[3] == first && leftIn(r, 3) == changed,
               "a save that waits doesn't write over the one asked for; the song stays beside the slot" + how);
        }
        {
            Rig r;
            ready(r);
            edit(r);
            r.sv.cardChecks = true;
            save(r);
            saidIn(r, 500);
            r.sv.cardChecks = false;
            for (int i = 0; i < 100 && r.ui->saveWaits(); ++i) r.block();
            tapKey(r, Key::Ok);
            if (playing) lands(r);
            ok(!has(r.toast(), "SAVED: "), "a save that waited swallows no key: " + r.toast() + how);
        }
        {
            Rig r;
            ready(r);
            for (int k = 0; k < 8 && now(r) != first; ++k) tapKey(r, Key::SongK);
            ok(now(r) != second && r.ui->edited(), "(a saved change, undone)" + how);
            const auto undone = now(r);
            bring(r, playing, 4);
            saidIn(r, 3000);
            ok(leftIn(r, 3) == undone, "an UNDO back to what the save before has is kept as changes" + how);
            bring(r, playing, 3);
            ok(now(r) == undone, "and the slot brings it" + how);
        }
        {
            Rig r;
            ready(r);
            edit(r);
            const auto changed = now(r);
            r.sv.cardChecks = true;
            save(r);
            saidIn(r, 500);
            picks(r);
            midi::Control c;
            c.what = midi::Ctl::LoadSlot;
            c.index = 3;
            c.value = 0;
            r.ui->midiControl(c);
            r.sv.cardChecks = false;
            saidIn(r, 3000);
            ok(r.sv.card[3] == changed && now(r) == changed,
               "a Program Change for its own slot leaves a save waiting" + how);
        }
        if (!playing) continue;
        {
            Rig r;
            ready(r);
            picks(r);
            tapKey(r, Key::Ok);
            save(r);
            ok(has(r.toast(), "LAST SAVE IS COMING") && r.sv.before[3] == first,
               "a save doesn't write over the one that waits for its bar: " + r.toast());
            lands(r);
            ok(now(r) == first && r.ui->loadedSlot() == 3, "which lands, of its slot");
        }
        {
            Rig r;
            ready(r);
            picks(r);
            tapKey(r, Key::Ok);
            tapKey(r, Key::Stop);
            for (int i = 0; i < 50; ++i) r.block();
            ok(now(r) == first, "STOP before its bar: LAST SAVE comes all the same");
        }
    }
}

// The show has the player's song in the card's room: the first touch brings it back, whatever the card did.
static void testCardUnderShow() {
    enum { Same, Other, Empty, Unkept };
    for (const int card : {Same, Other, Empty, Unkept}) {
        const std::string how = card == Same ? ", the same card"
            : card == Other                  ? ", another card"
            : card == Empty                  ? ", a card with that slot empty"
                                             : ", the song never kept";
        Rig r;
        if (card == Unkept) {
            onTheTape(r, kNewRow, false);
            r.sv.leftLate = true;
            bring(r, false, kDemoRow);
            turnBack(r, false, false);
            ok(r.ui->loadedSlot() == 0 && r.sv.leftHow == Left::OnItsWay, "(on its way to slot 1, and UNDO)");
        } else {
            bring(r, false, 3);
            saidIn(r, 1500);
        }
        const std::vector<uint8_t> was = bytesOf(r, *r.pj);
        ok(r.ui->startShow(), "(the show starts)" + how);
        saidIn(r, 1500);
        if (card == Unkept) {
            r.sv.saveFails = true;
            r.sv.leftLate = false;
            saidIn(r, 1500);
            ok(r.sv.leftHow == Left::Failed, "(it did not get there)");
        } else {
            r.sv.pulled = true;
            r.ui->cardNews(Toast::NoCard);
            saidIn(r, 500);
            r.sv.pulled = false;
            if (card == Other) {
                makeFactoryProject(5, *r.made);
                r.sv.saveSlot(3, *r.made);
            }
            if (card == Empty) r.sv.card[3].clear();
            r.ui->refreshCard();
            r.ui->cardNews(Toast::None);
            saidIn(r, 1500);
        }
        ok(r.ui->showing(), "(it plays on)" + how);
        tapKey(r, Key::Stop);
        ok(bytesOf(r, *r.pj) == was, "the song is back as it was, not " + std::string(r.pj->name) + how);
        ok(card == Unkept ? r.ui->loadedSlot() != 0 && r.ui->edited()
                          : r.ui->rowLoaded(3) == (card == Same) && r.ui->edited() == (card != Same),
           "and of its slot only if the card has it" + how);
    }
}

static void pedalTo(Rig& r, int cc) {
    r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
    r.ui->midiKnobs();
}

// MORPH's pedal moves its knobs one by one, each with the audio held for itself: a song that lands between two of them
// keeps its own sounds, and the hold is over.
static void testPedalAcross() {
    constexpr int kKnobs = 12;
    const auto lay = [&](Rig& r) {
        r.play(0);
        r.to(3);
        r.ui->keyDown(Key::StepK);
        int got = 0;
        r.ui->temp().edit(*r.pj, r.tp.pat, [&] {
            for (int i = 0; i < 8; ++i)
                for (int l = 0; l < kLanes && got < kKnobs; ++l) {
                    LearnedSpot s;
                    const KnobRef knob{KnobRef::Value, (uint8_t)l, (uint8_t)i, r.pj->sounds[l].engine};
                    if (!knobSpot(*r.pj, r.tp.pat, knob, s) || s.wide != 2 || s.hi - s.lo < 100) continue;
                    int16_t& v = *(int16_t*)s.at;
                    v = (int16_t)(v > (s.lo + s.hi) / 2 ? s.lo : s.hi);
                    ++got;
                }
        });
        r.ui->keyUp(Key::StepK);
        for (int b = 0; b < 30000 && (tempPending(r.tp.temp) || r.tp.temp.gliding); ++b) r.block();
        pedalTo(r, 40);
        r.load(3);
    };
    int blocks = 0;
    {
        Rig r;
        lay(r);
        ok(r.tp.temp.pedal && r.tp.temp.n == kKnobs, "(the pedal has its knobs)");
        for (const uint8_t was = r.tp.song.landed; blocks < 400000 && r.tp.song.landed == was; ++blocks) r.block();
    }
    int inside = 0;
    for (int at = 0; at < kKnobs + 4; ++at) {
        Rig r;
        lay(r);
        for (int b = 0; b < blocks - 1; ++b) r.block();
        const uint8_t was = r.tp.song.landed;
        static int left;
        static Rig* on;
        left = at;
        on = &r;
        r.sv.onHold = [](bool h) {
            if (h || left-- != 0) return;
            on->seq->process(32, on->sv.now);
        };
        pedalTo(r, 90);
        r.sv.onHold = nullptr;
        if (r.tp.song.landed == was) continue;
        ++inside;
        for (int b = 0; b < 40; ++b) r.block();
        pedalTo(r, 0);
        for (int b = 0; b < 40; ++b) r.block();
        ok(r.isNew(), "a song that lands after hold " + std::to_string(at) + " of the pedal's move has none of it");
    }
    ok(inside >= kKnobs, "(it landed between the knobs: " + std::to_string(inside) + ")");
}

// Something happens between any two parts of the read.
static void testReadDisturbed() {
    enum { Nothing, Stop, Again, Another, Undo, Broken, Gone, Deleted, SavedTwice, Halved, Changed, kWays };
    int at = 1, landed = 0, kept = 0;
    for (bool within = true; within; ++at)
        for (int way = 0; way < kWays; ++way) {
            Rig r;
            makeSong(*r.made, kNew);
            strcpy(r.made->name, "THIRD ONE");
            r.sv.saveSlot(4, *r.made);
            r.play();
            r.to(20);
            change(r);
            r.to(22);
            r.load(3);
            for (int b = 1; b < at; ++b) r.block();
            within = !r.sv.songWaiting;
            if (!within) break;
            const std::string how = " (way " + std::to_string(way) + ", after part " + std::to_string(at) + ")";
            ok(comes(r, "NEW ONE"), "NEXT names it from the press" + how);
            const char* want = "NEW ONE";
            const auto press = [&](Key k) {
                r.ui->keyDown(k);
                r.ui->keyUp(k);
            };
            if (way == Stop) press(Key::Stop);
            if (way == Again) r.load(3);
            if (way == Another) r.load(4), want = "THIRD ONE";
            if (way == Undo) press(Key::SongK), want = nullptr;
            if (way == Broken) r.sv.readFails = true, want = "OLD ONE";
            if (way == Gone) r.sv.pulled = true, want = "OLD ONE";
            if (way == Deleted) r.sv.card[3].clear(), want = nullptr;
            if (way == SavedTwice) r.sv.card[3] = r.sv.card[4], want = nullptr;
            if (way == Halved) r.sv.card[3].resize(r.sv.card[3].size() / 2), want = nullptr;
            if (way == Changed) r.sv.card[3][r.sv.card[3].size() - 5] ^= 1, want = nullptr;
            for (int b = 0; b < 60; ++b) r.block();
            r.to(50);
            const std::string name = r.pj->name;
            ok(want ? name == want : name == "OLD ONE" || name == "NEW ONE" || name == "THIRD ONE",
               "it ends with a whole song: " + name + how);
            ok(!r.tp.song.waits() && !r.sv.songWaiting && !r.ui->waiting().song, "nothing waits" + how);
            ok(way == Stop || r.tp.playing, "and the music goes on" + how);
            if (name == "NEW ONE") {
                ++landed;
                makeSong(*r.made, kNew);
                ok(!memcmp((const void*)r.pj->grounds, (const void*)r.made->grounds, sizeof r.pj->grounds),
                   "all of it" + how);
                continue;
            }
            if (name != "OLD ONE") continue;
            ++kept;
            ok(r.all(24, 50, kOld), "every step of the song that plays sounds" + how);
            // what the read wrote over is no song to go back to
            press(Key::SongK);
            for (int b = 0; b < 200; ++b) r.block();
            ok(!strcmp(r.pj->name, "OLD ONE"), "UNDO stays in this song" + how);
        }
    ok(at > 12 && landed > 20 && kept > 40, "(it was read in parts, " + std::to_string(at) + ")");
}

static void everything() {
    testPedalAcross();
    for (const bool past : {false, true})
        for (const bool card : {false, true}) testKitOfTheNewSong(past, card);
    testCardUnderShow();
    testShowUnderCheck();
    for (const bool playing : {false, true}) testLeftovers(playing);
    testPlayedWith();
    testSaveOverComing();
    for (const bool playing : {false, true}) testSaveWaits(playing);
    for (const bool same : {false, true}) testOtherCardLate(same);
    for (const bool playing : {false, true})
        for (const bool same : {false, true})
            for (const bool loaded : {false, true}) testOtherCard(playing, same, loaded);
    for (const bool playing : {false, true})
        for (const bool swapped : {false, true}) testPromiseNotKept(playing, swapped);
    testKeptOfOneMoment();
    testLeftOfOneMoment();
    testNameStaysBehind(false);
    testNameStaysBehind(true);
    testTakeGoesAlong();
    testTapesRemember(false);
    testTapesRemember(true);
    testWrittenTape(false);
    testWrittenTape(true);
    testKeepsInTime();
    testPanelForgets(false);
    testPanelForgets(true);
    testLoadSays(false);
    testLoadSays(true);
    testStopOnTheWay();
    for (const uint8_t state : {REC_ARMED, REC_TAKING, REC_DONE})
        for (const bool waited : {false, true}) testTakeIsOpen(state, waited);
    testUndoOnTheBar();
    testLoadOverUndo();
    testDotOnTheBar();
    testRedoToASlot(false);
    testRedoToASlot(true);
    testSecondThoughts();
    testFirmwareRows();
    testOnKit(true);
    testOnKit(false);
    testSameLine();
    testSourceClick();
    testListClick();
    testTurnRunsOn();
    testNoRow();
    testMoves();
    testAlone();
    testHalves();
    testOnTheBar();
    testPhraseOnTheLine(false);
    testPhraseOnTheLine(true);
    testPhraseOnTheLine(false, true);
    testAsLoud();
    testSetHolds();
    testLoudness();
    testHandAtOnce();
    testKeepAtOnce();
    testSamplesLate();
    testLastSlot();
    testReadFails();
    testPulled();
    testCardOutAgain();
    testStopMeanwhile();
    testChosenAgainAfterStop();
    testLastSave();
    testTapePlays();
    testSongFile(false);
    testSongFile(true);
}

int main() {
    for (const int parts : {0, 1}) {
        HostServices::songParts = parts;
        everything();
    }
    testReadDisturbed();
    printf("song change: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
