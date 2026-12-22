// A song chosen while another plays (app/SongSwap.h, W35): the panel, a sequencer and a card that a test controls. The old song plays to the end
// of its bar, the new one starts on that bar line, and no step line passes without its hits. A binary of its own.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
#include "midi/ControlMap.h"
#include "app/Model.h"
#include "app/Row.h"
#include "app/Kit.h"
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
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// Which lanes started a note on which step line.
struct Heard : NoteSink {
    const Transport* tp = nullptr;
    std::vector<uint16_t> lanes = std::vector<uint16_t>(4096, 0);
    int32_t noteOn(const NoteStart& n, int) override {
        if (tp->gstep >= 0 && tp->gstep < (int)lanes.size()) lanes[(size_t)tp->gstep] |= (uint16_t)(1u << n.lane);
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

static constexpr int kOld = 0, kNew = 1;   // the lane each song plays on every step: which song a step line belongs to

// Song `which`: its lane hits every step of every Ground, and the rest of it is its own too (a name, a Ground further on, a row).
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
        ok(sv.loadSlot(3, *made, missing), "(and reads back)");   // (as a load gives it: what a file does not keep is not compared)
        makeSong(*pj, kOld);
        tp.song.other = other.get();   // (as main() does at start-up)
        sink.tp = &tp;
        ui.reset(new Ui(*pj, tp, *lib, sv));
        seq.reset(new Sequencer(*pj, tp, sink));
        ui->undoing().start();
    }
    std::string toast() { const char* t = ui->toast(); return t ? t : ""; }
    void block() { seq->process(32, sv.now); sv.now += 1; ui->tick(); }
    void play(int ground = 0) {
        tp.pat = (uint8_t)ground; tp.pstep = 0; tp.gstep = -1;
        tp.playGen = tp.playGen + 1;
        tp.playing = 1;
    }
    void to(int step) { for (int b = 0; b < 2000000 && tp.playing && tp.gstep < step; ++b) block(); }
    void load(int slot) { midi::Control c; c.what = midi::Ctl::LoadSlot; c.index = (uint8_t)slot; c.value = 0; ui->midiControl(c); }
    // Every step line in [from, to) played `which` song's lane and not the other's.
    bool all(int from, int to, int which) const {
        for (int g = from; g < to; ++g) if ((sink.lanes[(size_t)g] & 3u) != (1u << which)) { printf("   step %d heard lanes %x\n", g, sink.lanes[(size_t)g]); return false; }
        return true;
    }
    // The project is the new song, all of it: what the interrupt took and what the main loop brought after.
    bool isNew() const {
        const Project &a = *pj, &b = *made;
        return !strcmp(a.name, b.name) && a.key == b.key && a.bpm == b.bpm && !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
               !memcmp((const void*)&a.fx, (const void*)&b.fx, sizeof a.fx) && !memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof a.grounds) &&
               !memcmp((const void*)a.row, (const void*)b.row, sizeof a.row) && a.rowLen == b.rowLen && !memcmp((const void*)&a.moves, (const void*)&b.moves, sizeof a.moves);
    }
};

// The two halves together move every byte of a song but what the device works out by itself.
static void testHalves() {
    std::unique_ptr<Project> a(new Project), b(new Project), a0(new Project), b0(new Project);
    makeSong(*a, kOld); makeSong(*b, kNew);
    *a0 = *a; *b0 = *b;
    const size_t first = songswap::first(*a, *b);
    for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*a, *b, i);
    {   // with the row in the interrupt's half: still every byte once, whatever the two lists hold
        std::unique_ptr<Project> c(new Project), d(new Project);
        *c = *a0; *d = *b0;
        c->moves.n = 700; d->moves.n = 3; c->nRowEvents = 5; d->nRowEvents = 128;
        for (int i = 0; i < cap::kSongMoves; ++i) c->moves.v[i].step = (uint16_t)i, d->moves.v[i].step = (uint16_t)(i + 7);
        for (int i = 0; i < cap::kRowEvents; ++i) c->rowEvents[i].step = (uint16_t)i, d->rowEvents[i].step = (uint16_t)(i + 9);
        const std::unique_ptr<Project> c0(new Project(*c)), d0(new Project(*d));
        const size_t with = songswap::first(*c, *d, 2, true);
        for (int i = 0; i < songswap::kRestPieces; ++i) songswap::rest(*c, *d, i, 2, true);
        c->idle = d0->idle; c->ampHeld = d0->ampHeld; d->idle = c0->idle; d->ampHeld = c0->ampHeld;
        ok(!memcmp((const void*)c.get(), (const void*)d0.get(), sizeof(Project)) && !memcmp((const void*)d.get(), (const void*)c0.get(), sizeof(Project)), "and whole with the row in the interrupt's half");
        ok(with - first == sizeof c->row + 128 * sizeof(RowEvent) + sizeof c->rowKits + 4, "the row adds its slots, the changes in use, its kit names and its counts to the interrupt's half, and no knob move: " + std::to_string(with - first));
    }
    a->idle = b0->idle; a->ampHeld = b0->ampHeld; b->idle = a0->idle; b->ampHeld = a0->ampHeld;
    ok(!memcmp((const void*)a.get(), (const void*)b0.get(), sizeof(Project)) && !memcmp((const void*)b.get(), (const void*)a0.get(), sizeof(Project)), "the two halves exchange two songs whole");
    ok(first < 16 * 1024, "the interrupt's half of two ordinary songs is under 16 KB: " + std::to_string(first));
    printf("   the interrupt's half: %zu bytes of %zu\n", first, sizeof(Project));
}

static void testOnTheBar() {
    for (int ground = 0; ground < 3; ground += 2) {   // count-ok: the first Ground playing, and another
        Rig r;
        r.play(ground); r.to(5);
        r.load(3);
        ok(has(r.toast(), "NEW ONE AT BAR"), "the press says the song waits for the bar: " + r.toast());
        ok(r.tp.playing && !strcmp(r.pj->name, "OLD ONE") && r.sv.songWaiting == r.other.get(), "what plays plays on, and the card is told which song waits");
        r.to(15); r.block();
        ok(!strcmp(r.pj->name, "OLD ONE") && r.pj->key == 0 && r.seq->bpm() == 120, "to the end of the bar it is the old song, at its tempo");
        r.to(16); r.block(); r.block();
        ok(r.ui->loadedSlot() == 3 && has(r.toast(), "NEW ONE LOADED"), "the panel says it is in: " + r.toast());
        r.to(40);
        ok(r.all(0, 16, kOld), "every step of the old song's bar sounded");
        ok(r.all(16, 40, kNew), "and every step from the bar line is the new song's: none missed, none of the old one");
        ok(r.isNew(), "the project is the new song, the Grounds, row and moves the main loop brings too");
        ok(r.seq->bpm() == 90, "at its own tempo");
        ok(r.tp.playing && r.tp.songPlaying && r.tp.playRow == 0 && r.tp.pat == 2 && r.tp.nextPat < 0, "it plays on as a song: its row from the first slot, on that slot's Ground");
        ok(r.tp.gstep - 16 == r.tp.pstep - 1 || r.tp.gstep - 16 == r.tp.pstep - 1 + 32, "from its first step");
        ok(!strcmp(r.other->name, "OLD ONE") && r.sv.songsLanded == 1 && !r.sv.songWaiting, "the old song waits whole where the new one did");
        ok(!r.ui->edited(), "a song just loaded has nothing unsaved");
        // UNDO: no question and no stop. The old song is back on the next bar line, on the Ground it was left on, whole
        std::unique_ptr<Project> old(new Project);
        makeSong(*old, kOld);
        const auto isOld = [&] {
            return !strcmp(r.pj->name, "OLD ONE") && r.pj->key == 0 && !memcmp((const void*)r.pj->grounds, (const void*)old->grounds, sizeof old->grounds) &&
                   r.pj->rowLen == old->rowLen && !memcmp((const void*)r.pj->row, (const void*)old->row, sizeof old->row) &&
                   !memcmp((const void*)r.pj->sounds, (const void*)old->sounds, sizeof old->sounds);
        };
        const auto undo = [&](bool again) {
            if (again) r.ui->keyDown(Key::Shift);
            r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
            if (again) r.ui->keyUp(Key::Shift);
        };
        undo(false);
        ok(r.tp.playing && has(r.toast(), "OLD ONE AT BAR") && r.isNew(), "UNDO asks nothing and stops nothing: the old song waits for the bar: " + r.toast());
        r.to(48); r.block(); r.block();
        ok(has(r.toast(), "UNDONE: LOAD OF SLOT 4"), "on the bar line it says what went back: " + r.toast());
        r.to(70);
        ok(r.tp.playing && r.all(40, 48, kNew) && r.all(48, 70, kOld), "the new song to the end of its bar, the old one from the line, every step");
        ok(isOld() && r.tp.pat == ground && r.seq->bpm() == 120, "the old song whole, on the Ground it was left on, at its tempo");
        ok(r.ui->undoing().redos() == 1 && r.ui->loadedSlot() != 3, "and the journal stands before the load");
        undo(true);
        r.to(80); r.block(); r.block();
        ok(has(r.toast(), "REDONE: LOAD OF SLOT 4"), "REDO the same way: " + r.toast());
        r.to(100);
        ok(r.tp.playing && r.all(70, 80, kOld) && r.all(80, 100, kNew) && r.isNew() && r.ui->loadedSlot() == 3, "the new song again from the next bar line, every step");
        undo(false);
        r.to(112); r.block(); r.block();
        r.ui->keyDown(Key::Stop); r.ui->keyUp(Key::Stop);
        for (int b = 0; b < 8; ++b) r.block();
        ok(isOld() && has(r.toast(), "UNDONE"), "and back once more");
        undo(true);
        ok(!r.tp.playing && r.isNew() && has(r.toast(), "REDONE: LOAD"), "stopped, REDO is the journal's, and it has the same song: " + r.toast());
        undo(false);
        ok(isOld(), "as its UNDO has");
    }
}

// CLOCK stays as the stage has it: a song kept with CLOCK on MIDI goes on playing where nobody sends a clock, one kept on INT keeps following.
static void testClockStays() {
    for (const uint8_t stage : {(uint8_t)0, (uint8_t)1}) {
        Rig r;
        makeSong(*r.made, kNew);
        r.made->clock = stage ? 0 : 1;
        ok(r.sv.saveSlot(3, *r.made), "(the new song is on the card)");
        r.pj->clock = stage;
        r.play(); r.to(5);
        r.load(3);
        r.to(40);
        ok(!strcmp(r.pj->name, "NEW ONE") && r.pj->clock == stage && !r.ui->edited(), stage ? "a song kept on INT goes on following the clock that leads" : "a song kept on MIDI goes on by itself");
        r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
        r.to(60);
        ok(!strcmp(r.pj->name, "OLD ONE") && r.pj->clock == stage, "and so does the old one, after UNDO");
    }
}

// A song with no row loops its first Ground, as before.
static void testNoRow() {
    Rig r;
    while (r.made->rowLen) rowSlotRemove(*r.made, 0);
    ok(r.sv.saveSlot(3, *r.made), "(a song with no row is on the card)");
    r.play(0); r.to(5);
    r.load(3);
    r.to(40);
    ok(r.all(16, 40, kNew) && r.tp.playing && !r.tp.songPlaying && r.tp.pat == 0, "a song with no row comes in on its first Ground and loops it");
}

// The song's knob moves come with the main loop's half: the row plays from the line, and a move on its first step is there within the bar.
static void testMoves() {
    Rig r;
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(core::unit::Drum, &n);
    const int p = 2, to = r.made->sounds[kNew].params[p] == d[p].hi ? d[p].lo : d[p].hi;
    ok(moveSet(r.made->moves, moveOf(0, 0, SongKnob{core::unit::Drum, MoveKind::Sound, (uint8_t)p, (uint8_t)kNew}, to, true)), "(the new song moves a knob on its first step)");
    ok(r.sv.saveSlot(3, *r.made), "(and is on the card)");
    r.play(0); r.to(5);
    r.load(3);
    r.to(20);
    ok(r.tp.songPlaying && r.pj->moves.n == 1 && r.tp.knobs.n == 1 && r.pj->sounds[kNew].params[p] == to, "a song that comes on the bar moves its knobs: " + std::to_string(r.pj->sounds[kNew].params[p]) + " for " + std::to_string(to));
    ok(r.all(16, 20, kNew), "and misses no step for it");
}

// The sequencer alone, as the emulator's cost row runs it (tests/qemu/kernels.cpp, stress.song): no panel, so nothing brings the rest.
static void testAlone() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    makeStressProject(*a); makeStressProject(*b);
    for (Project* p : {a.get(), b.get()}) { p->grounds[0].bars = 1; p->rowLen = 0; p->nRowEvents = 0; }
    rowSlotInsert(*b, 0, 0); rowSlotInsert(*b, 1, 0);
    Transport tp;
    Heard sink;
    sink.tp = &tp;
    Sequencer seq(*a, tp, sink);
    tp.song.other = b.get();
    tp.playing = 1; tp.playGen = 1;
    int at = -1;
    for (int i = 0; i < 6000 && at < 0; ++i) {
        if (tp.gstep == 3 && !tp.song.waits() && !tp.song.landed) { tp.song.ground = 0; tp.song.row = 1; tp.song.posted = 1; tp.rowNext = RowNext::Loop; tp.rowNextAt = (uint8_t)kGrounds; }
        seq.process(32, 0);
        if (tp.song.landed) at = tp.gstep;
    }
    ok(at == 16 && tp.songPlaying && tp.playing && a->rowLen == 2, "with no panel the song lands on the bar and plays its row: step " + std::to_string(at) + ", song " + std::to_string(tp.songPlaying));
}

// The song that comes in plays as loud as the one that leaves, UNDO brings the old level back, and a song loaded while stopped is as it was saved.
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
    r.play(); r.to(5);
    r.load(3); r.to(20);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.pj->loud == 80 && r.tp.song.match == 80 - 100, "a song 5 dB louder comes in 5 dB down: " + std::to_string(r.tp.song.match));
    ok(!r.ui->edited(), "and is as it was saved");
    r.tp.song.loud = 70;   // (heard meanwhile: it is louder than its file says)
    r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
    r.to(40);
    ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.song.match == 0 && r.tp.song.loud == 0, "UNDO brings the old one back at its own level: " + std::to_string(r.tp.song.match));
    r.tp.song.loud = 60;
    r.load(4); r.to(60);
    ok(!strcmp(r.pj->name, "NEW ONE") && r.tp.song.match == 0, "a song nobody has measured comes in as it was saved: " + std::to_string(r.tp.song.match));
    r.tp.song.loud = 60;
    r.load(5); r.to(80);
    ok(r.tp.song.match == SongSwapLog::kMostUp, "9 dB up at most: " + std::to_string(r.tp.song.match));
    r.tp.song.loud = 90;
    r.ui->keyDown(Key::File); r.ui->keyUp(Key::File);
    r.ui->keyDown(Key::Shift); r.ui->keyDown(Key::Ok); r.ui->keyUp(Key::Ok); r.ui->keyUp(Key::Shift);
    ok(r.pj->loud == 90 && !r.ui->edited(), "a save keeps how loud it plays, and is no edit");
    r.ui->keyDown(Key::Stop); r.ui->keyUp(Key::Stop);
    r.load(3);
    ok(r.tp.song.match == 0 && r.tp.song.loud == 0 && r.pj->loud == 80, "loaded while stopped it plays as it was saved");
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
}

static void testSamplesLate() {
    {
        Rig r;
        r.sv.songSamplesIn = false;
        r.play(); r.to(5);
        r.load(3);
        r.to(20);
        ok(r.all(0, 20, kOld) && !strcmp(r.pj->name, "OLD ONE"), "its samples not in at the first bar line: the old song plays on");
        r.sv.songSamplesIn = true;
        r.to(50);
        ok(r.all(20, 32, kOld) && r.all(32, 50, kNew) && r.isNew(), "they come in: it lands on the next bar line, every step sounding");
    }
    {
        Rig r;
        r.sv.songSamplesIn = false;
        r.play(); r.to(5);
        r.load(3);
        r.to(50);
        ok(r.all(0, 32, kOld) && r.all(32, 50, kNew) && r.isNew(), "they never come in: it lands on the second bar line with what it has, every step sounding");
    }
}

// Chosen in the last slot of the song that plays (two times a Ground of two bars, 64 steps): it lands where that song ends, whenever in the slot it was
// chosen; chosen again it comes on the bar line. Before the last slot it is the bar line, as ever.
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
        for (const int at : {66, 81, 97, 111, 113, 126}) {   // count-ok: the slot is steps 64 to 127
            Rig r;
            rig(r, loop);
            r.to(at);
            ok(r.tp.playRow == 1, "(the last slot plays)");
            r.load(3);
            ok(has(r.toast(), at < 111 ? "NEW ONE AT SONG END" : "NEW ONE AT BAR"), "chosen at step " + std::to_string(at) + " it says when it comes: " + r.toast());
            r.to(150);
            ok(r.all(0, 128, kOld) && r.all(128, 150, kNew) && r.isNew() && r.tp.playing && r.tp.songPlaying, "chosen at step " + std::to_string(at) + " it follows the song's end, every step");
        }
    {
        Rig r;
        rig(r, false);
        r.to(70); r.load(3); r.to(74); r.load(3);
        ok(has(r.toast(), "NEW ONE AT BAR"), "chosen again it says it comes on the bar: " + r.toast());
        r.to(100);
        ok(r.all(64, 80, kOld) && r.all(80, 100, kNew) && r.isNew(), "and does");
    }
    {
        Rig r;
        rig(r, false);
        r.to(40); r.load(3);
        ok(has(r.toast(), "NEW ONE AT BAR"), "before the last slot it is the bar line: " + r.toast());
        r.to(60);
        ok(r.all(0, 48, kOld) && r.all(48, 60, kNew), "as ever");
    }
    {
        Rig r;
        rig(r, false);
        r.sv.songSamplesIn = false;
        r.to(120); r.load(3); r.to(140);
        ok(r.tp.playing && r.all(0, 128, kOld) && r.all(128, 140, kNew), "chosen in the last bar with its samples not in, it comes all the same: the music does not stop");
    }
    {   // the old song's own changes go on to its last step
        Rig r;
        rig(r, false);
        ok(rowEventAdd(*r.pj, 1, 60, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 0, kOld, 1}), "(it mutes its lane four steps before its end)");
        r.to(70); r.load(3); r.to(140);
        ok(r.all(64, 124, kOld) && !(r.sink.lanes[125] & 3u) && r.all(128, 140, kNew), "a change in the old song's last bar still lands");
    }
}

static void testReadFails() {
    Rig r;
    r.sv.readFails = true;
    r.play(); r.to(5);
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

// The card is pulled while a song waits for the bar line: before its samples are in, what plays goes on; after, the change comes as it would have
static void testPulled() {
    Rig r;
    r.sv.songSamplesIn = false;
    r.play(); r.to(5);
    r.load(3);
    r.to(9);
    r.sv.pulled = true;
    r.sv.cardFault = Toast::NoCard;
    r.to(70);
    ok(r.tp.playing && r.all(0, 70, kOld) && !strcmp(r.pj->name, "OLD ONE"), "pulled before its samples are in: the old song plays on, every step");
    ok(has(r.toast(), "THIS SONG PLAYS ON"), "and the screen says so: " + r.toast());
    ok(!r.tp.song.waits() && !r.sv.songWaiting && r.tp.rowNext == RowNext::None, "nothing waits");
    r.load(3);
    ok(has(r.toast(), "NO CARD IN THE SLOT") && !r.sv.songWaiting, "a load with no card says that, not that the song is damaged: " + r.toast());
    r.sv.pulled = false;
    r.sv.cardFault = Toast::None;
    r.sv.songSamplesIn = true;
    r.load(3);
    r.to(75);
    r.sv.pulled = true;
    r.to(90);
    ok(r.all(70, 80, kOld) && r.all(80, 90, kNew) && r.isNew(), "pulled with its samples in: it lands on the bar line, every step sounding");
}

static void testStopMeanwhile() {
    Rig r;
    r.sv.songSamplesIn = false;
    r.play(); r.to(5);
    r.load(3);
    r.to(9);
    r.ui->keyDown(Key::Stop); r.ui->keyUp(Key::Stop);
    for (int b = 0; b < 8; ++b) r.block();
    ok(!r.tp.playing && r.isNew() && r.ui->loadedSlot() == 3, "STOP while it waits: the song loads as it does stopped: " + r.toast());
    ok(!r.tp.song.waits() && r.tp.rowNext == RowNext::None, "and nothing waits for a bar line");
    r.sink.lanes.assign(r.sink.lanes.size(), 0);
    r.play(); r.to(8);
    ok(r.all(0, 8, kNew), "PLAY plays it");
}

// A second song chosen while the first waits: the last one chosen comes, on the same bar line.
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
        r.play(); r.to(5); r.load(4); r.to(9); r.load(3);
        ok(has(r.toast(), "NEW ONE AT BAR"), "the second choice says it is the one that comes: " + r.toast());
        r.to(40);
        ok(r.all(0, 16, kOld) && r.all(16, 40, kNew) && r.isNew() && r.ui->loadedSlot() == 3 && r.sv.songsLanded == 1, "and it comes, alone, on the first bar line");
        r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
        r.to(60);
        ok(!strcmp(r.pj->name, "OLD ONE") && r.tp.playing, "one UNDO goes back to the song that played: " + r.toast());
    }
    {
        Rig r;
        third(r);
        r.play(); r.to(5); r.load(3); r.to(9);
        r.sv.readFails = true;
        r.load(4);
        r.sv.readFails = false;
        r.to(40);
        ok(r.isNew() && r.all(16, 40, kNew), "a second choice that cannot be read leaves the first to come");
    }
    {
        Rig r;
        third(r);
        r.play(); r.to(5); r.load(4); r.to(20);
        r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
        r.to(24); r.load(3); r.to(52);   // (the third song is one slot of 32 steps, from step 16: its end is step 48)
        ok(r.isNew() && r.tp.playing, "a song chosen while UNDO waits for the bar comes instead of it");
        r.ui->keyDown(Key::SongK); r.ui->keyUp(Key::SongK);
        r.to(70);
        ok(!strcmp(r.pj->name, "THIRD ONE"), "and UNDO then goes back to the one that played: " + r.toast());
    }
    for (int at = 0; at < 1200; at += 7) {   // whichever block around the bar line it is chosen in
        Rig r;
        third(r);
        r.play(); r.to(5); r.load(4); r.to(14);
        for (int b = 0; b < at; ++b) r.block();
        r.load(3);
        const int from = r.tp.gstep;
        for (int b = 0; b < 200000 && r.tp.gstep < from + 34 && r.ui->loadedSlot() != 3; ++b) r.block();
        r.to(r.tp.gstep + 2);
        const int end = r.tp.gstep;
        if (!r.isNew() || r.ui->loadedSlot() != 3 || !r.tp.playing) { ok(false, "chosen " + std::to_string(at) + " blocks after step 14 it comes too: " + r.pj->name + ", slot " + std::to_string(r.ui->loadedSlot()) + ", from " + std::to_string(from) + ", at " + std::to_string(r.tp.gstep) + ", " + r.toast()); break; }
        bool any = true;
        for (int g = 0; g < end; ++g) any = any && (r.sink.lanes[(size_t)g] & 3u);
        if (!any) { ok(false, "chosen " + std::to_string(at) + " blocks after step 14: a step went silent"); break; }
    }
}

// The firmware's own songs, chosen on PROJECTS stopped and playing: the same song, on the card's kit where a Starter names one.
static void testFirmwareRows() {
    const auto withCardKits = [](Rig& r) {   // a kit of each name a Starter asks for, told from every factory kit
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
        r.ui->keyDown(Key::File); r.ui->keyUp(Key::File);
        for (int n = 0; n < 64 && r.ui->slot() != row; ++n) r.ui->turn(4, row < r.ui->slot() ? -1 : 1);
        for (int n = 0; n < 2 && (!n || r.ui->asking()); ++n) { r.sv.now += 160; r.ui->keyDown(Key::Ok); r.ui->keyUp(Key::Ok); }
    };
    int onCard = 0;
    for (int row = kDemoRow; row < 0; ++row) {
        const std::string name = factoryProjectName(row - kDemoRow);
        Rig still, playing;
        withCardKits(still);
        withCardKits(playing);
        choose(still, row);
        playing.play(); playing.to(5);
        choose(playing, row);
        ok(playing.tp.playing && !strcmp(playing.pj->name, "OLD ONE"), name + " waits for the bar");
        playing.to(16); playing.block(); playing.block();
        const Project &a = *still.pj, &b = *playing.pj;
        ok(playing.tp.playing && playing.ui->loadedSlot() == row && still.ui->loadedSlot() == row, name + " is in, stopped and playing");
        ok(!strcmp(a.name, b.name) && a.kit == b.kit && a.key == b.key && a.bpm == b.bpm && !memcmp((const void*)a.sounds, (const void*)b.sounds, sizeof a.sounds) &&
           !memcmp((const void*)&a.fx, (const void*)&b.fx, sizeof a.fx) && !memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof a.grounds),
           name + " chosen while music plays is the song it is stopped");
        const int s = row - kNewRow;
        if (s < 0 || !kStarters[s].cardKit) continue;
        ++onCard;
        ok(b.sounds[0].colour[engines::colour::PAN] >= 100 && b.kit == 0, name + " plays the card's " + kStarters[s].cardKit);
    }
    ok(onCard > 0, "(some Starters play a card kit: " + std::to_string(onCard) + ")");
}

int main() {
    testSecondThoughts();
    testFirmwareRows();
    testNoRow();
    testMoves();
    testAlone();
    testHalves();
    testOnTheBar();
    testAsLoud();
    testLoudness();
    testClockStays();
    testSamplesLate();
    testLastSlot();
    testReadFails();
    testPulled();
    testStopMeanwhile();
    printf("song change: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
