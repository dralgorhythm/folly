// Folly beside another machine on a MIDI cable, measured by the bytes on it: a follower knows only START, the ticks and
// the notes.
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "LaneEd.h"
#include "app/Cards.h"
#include "app/Deck.h"
#include "app/FactoryKits.h"
#include "app/KitSwap.h"
#include "app/MidiExport.h"
#include "app/Model.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/SongSwap.h"
#include "app/Ui.h"
#include "audio/Instrument.h"
#include "audio/Sounds.h"
#include "board/CableCount.h"
#include "board/SessionParts.h"
#include "midi/ControlMap.h"
#include "midi/MidiParser.h"
#include "../play/WorldProjects.h"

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

static constexpr double kRate = 44100.0;
static constexpr int kBlock = 32, kFrom = 60;   // the lane's lowest note

// As a machine that follows the cable counts it.
struct Follower {
    // `ticks`: the clocks since START when it came (the first is the first step)
    struct Note {
        double at;
        int ticks, ch, note;
    };
    std::vector<Note> notes;
    std::vector<double> clocks;   // when each came
    int ticks = 0, starts = 0, stops = 0, out[16][128] = {}, pedal[16] = {};
    bool running = false;
    std::vector<std::pair<int, int>> patches;   // a program change: its channel and its number, from 0
    size_t patchedAt = 0;   // the notes there were at the last one
    void bytes(const uint8_t* b, int n, double now) {
        if (n == 2 && b[0] >> 4 == 12) {
            patches.push_back({b[0] & 15, b[1]});
            patchedAt = notes.size();
            return;
        }
        if (n == 1) {
            if (*b == 0xFA) ++starts, ticks = 0, running = true;
            if (*b == 0xFC) ++stops, running = false;
            if (*b == 0xF8) ++ticks, clocks.push_back(now);
            return;
        }
        for (; n >= 3; b += 3, n -= 3) {
            const int ch = b[0] & 15, what = b[0] >> 4;
            if (what == 9 && b[2]) {
                ++out[ch][b[1]];
                notes.push_back({now, ticks, ch, b[1]});
            } else if (what == 8 || what == 9) out[ch][b[1]] = 0;
            else if (what == 11 && b[1] == 64) pedal[ch] = b[2];
        }
    }
    int hanging() const {
        int n = 0;
        for (auto& c : out)
            for (int k : c) n += k != 0;
        return n;
    }
};
static Follower* gFollower = nullptr;
static double gNow = 0;

static int gLeader = 0;   // who may lead the next Rig (HostServices.h)
// A song whose lane 1 plays every step on channel `ch`.
static void makeSong(Project& pj, const char* name, int ch, int bpm, int clock = 0) {
    makeNewProject(pj);
    snprintf(pj.name, sizeof pj.name, "%s", name);
    for (int g = 0; g < 4; ++g) {
        pj.grounds[g].bars = 1;
        for (auto s : laneEd(pj, g, 0).st) s.ov = 1;
    }
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].midiCh = 0;
    pj.sounds[0].midiCh = (uint8_t)ch;
    pj.bpm = (uint16_t)bpm;
    gLeader = clock;
}

struct Rig {
    std::unique_ptr<Project> pj{new Project}, other{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    midi::SpscQueue<64> in, control;
    std::unique_ptr<audio::Instrument> inst{new audio::Instrument};
    std::unique_ptr<Ui> ui;
    Follower f;
    uint64_t samples = 0;
    double tickEvery = 0, tickIn = 0;   // the leader: samples from one clock to the next, 0: it sends none
    explicit Rig(const Project& song) {
        static std::vector<int16_t> store(kFactoryFrames);
        buildFactorySamples(*lib, store.data(), store.size());
        *pj = song;
        gFollower = &f;
        gNow = 0;
        tp->song.other = other.get();
        inst->init(kRate, *pj, *tp, *lib);
        inst->setMidi(&in, [](const uint8_t* b, int n) {
            gFollower->bytes(b, n, gNow);
            return true;
        });
        inst->setControlOut(&control);
        inst->setClockInput(true);
        leader(*tp, gLeader);
        tp->wires.set(Wire::KeysPlay, 1);   // the leader plays the lanes by their channels, and picks the songs
        tp->wires.set(Wire::SongChange, 1);
        ui.reset(new Ui(*pj, *tp, *lib, sv));
        ui->undoing().start();
        blocks(4);
    }
    void blocks(int n) {
        for (int i = 0; i < n; ++i, samples += kBlock) {
            gNow = (double)samples / kRate;
            sv.now = 1000 + (uint32_t)(gNow * 1000);
            for (midi::Event e; control.pop(e);) ui->midiIn(e);
            ui->midiKnobs();
            ui->tick();
            inst->setLivePart(ui->part());   // as main.cpp does
            if (tickEvery > 0)
                for (tickIn -= kBlock; tickIn <= 0; tickIn += tickEvery) send(midi::Type::Clock);
            float l[kBlock], r[kBlock];
            inst->beginBlock();
            inst->render(l, r, kBlock);
        }
    }
    void missed(int n) {   // the audio goes on and the main loop does not come round
        for (int i = 0; i < n; ++i, samples += kBlock) {
            gNow = (double)samples / kRate;
            sv.now = 1000 + (uint32_t)(gNow * 1000);
            if (tickEvery > 0)
                for (tickIn -= kBlock; tickIn <= 0; tickIn += tickEvery) send(midi::Type::Clock);
            float l[kBlock], r[kBlock];
            inst->beginBlock();
            inst->render(l, r, kBlock);
        }
    }
    void seconds(double s) { blocks((int)(s * kRate / kBlock)); }
    void send(midi::Type t, int ch = 0, int a = 0, int b = 0) { in.push({t, (uint8_t)ch, (uint8_t)a, (uint8_t)b}); }
    void lead(double bpm) { tickEvery = bpm > 0 ? kRate * 60 / bpm / 24 : 0; }
    void key(Key k) {
        ui->keyDown(k);
        blocks(1);
        ui->keyUp(k);
        blocks(1);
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
    }   // held, and three bars
    void to(int step) {
        for (int i = 0; i < 400000 && tp->playing && tp->gstep < step; ++i) blocks(1);
    }
    void load(int slot) {
        midi::Control c;
        c.what = midi::Ctl::LoadSlot;
        c.index = (uint8_t)slot;
        c.value = 0;
        ui->midiControl(c);
    }
};

// Each note against the follower's own grid: step n is at tick 6n + 1, a tick either way.
// `swung`: the odd steps are late on purpose
static int off(const Follower& f, size_t from, int step, bool swung = false) {
    int bad = 0;
    for (size_t i = from; i < f.notes.size(); ++i, ++step) {
        if (swung && step % 2) continue;
        const int d = f.notes[i].ticks - (step * 6 + 1);
        if (d < -1 || d > 1) {
            if (bad < 4)
                printf("   note %zu at %.3f s is step %d, and the follower is %d ticks from it\n", i, f.notes[i].at,
                       step, d);
            ++bad;
        }
    }
    return bad;
}
static int bursts(const Follower& f, double fastest) {   // clocks closer than any tempo of the song sends them
    int bad = 0;
    for (size_t i = 1; i < f.clocks.size(); ++i) {
        const double gap = f.clocks[i] - f.clocks[i - 1];
        if (gap < 60 / fastest / 24 * 0.6) {
            if (bad < 4) printf("   clocks %.2f ms apart at %.3f s\n", gap * 1000, f.clocks[i]);
            ++bad;
        }
    }
    return bad;
}

static void leading() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    for (const int swing : {0, 60}) {
        const std::string sw = " (swing " + std::to_string(swing) + ")";
        makeSong(*a, "OLD ONE", 1, 120);
        makeSong(*b, "NEW ONE", 1, 87);
        a->swing = b->swing = (uint8_t)swing;
        {
            Rig r(*a);
            r.sv.saveSlot(3, *b);
            r.key(Key::Play);
            r.to(20);
            r.load(3);
            r.to(100);
            ok(!strcmp(r.pj->name, "NEW ONE"), "(the second song is in)" + sw);
            ok(off(r.f, 0, 0, swing > 0) == 0, "a follower stays on the step through a song change on the bar" + sw);
            ok(bursts(r.f, 120) == 0 && r.f.starts == 1 && r.f.stops == 0,
               "with no burst, no second START and no STOP" + sw);
            r.key(Key::Stop);
            r.seconds(0.5);
            ok(r.f.stops == 1 && !r.f.running && r.f.hanging() == 0, "STOP goes out, and no note hangs" + sw);
            const size_t n = r.f.notes.size();
            r.key(Key::Play);
            r.to(r.tp->gstep + 40);
            ok(r.f.starts == 2 && off(r.f, n, 0, swing > 0) == 0, "PLAY starts it from the top again" + sw);
        }
        for (const int gb : {60, 97, 240}) {
            a->grounds[1].bpm = (uint16_t)gb;
            Rig r(*a);
            r.key(Key::Play);
            r.to(5);
            for (int k = 0; k < 6; ++k) {
                r.tp->nextPat = (int8_t)(k % 2 ? 0 : 1);
                r.to((k + 1) * 16 + 4);
            }
            ok(off(r.f, 0, 0, swing > 0) == 0, "it stays on the step with a Ground at " + std::to_string(gb) + sw);
            ok(bursts(r.f, gb > 120 ? gb : 120) == 0, "with no burst, a Ground at " + std::to_string(gb) + sw);
        }
    }
    {
        makeSong(*a, "SWEEP", 1, 120);
        Rig r(*a);
        r.key(Key::Play);
        for (int i = 0; i < 1200; ++i) {
            r.pj->bpm = (uint16_t)(40 + abs((i * 7) % 400 - 200));
            r.blocks(40);
        }
        ok(r.f.notes.size() > 100 && off(r.f, 0, 0) == 0, "it stays on the step with TEMPO swept end to end");
    }
}

static void cablePulled() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "ALONE", 1, 120, 1);
    // so many blocks of ticks into the step: every tick of it is the last one once
    for (int more = -1; more < 6; ++more) {
        const bool begun = more >= 0;
        Rig r(*a);
        if (begun) {
            r.lead(100);
            r.send(midi::Type::Start);
            r.blocks(2);
            r.to(20);
            r.seconds(more * 0.025);
            r.lead(0);
        } else {
            r.send(midi::Type::Clock);
            r.blocks(1);
            r.key(Key::Play);
        }
        r.seconds(5);
        const int at = r.tp->gstep;
        const size_t n = r.f.notes.size(), c = r.f.clocks.size();
        leader(*r.tp, 0);
        r.blocks(3);
        const std::string how = begun ? " (pulled while it played)" : " (PLAY waited for a clock)";
        ok(r.f.notes.size() - n <= 1 && r.f.clocks.size() - c <= 2 && r.tp->gstep <= at + 1,
           "CLOCK IN on IGNORE: the steps that never came are not played at once, " +
               std::to_string(r.f.notes.size() - n) + " notes" + how);
        r.seconds(2);
        ok(r.tp->gstep > at + 14 && off(r.f, 0, 0) == 0 && bursts(r.f, 120) == 0,
           "it goes on alone, a follower still on its step" + how);
    }
}

static void following() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    makeSong(*a, "OLD ONE", 1, 120, 1);
    makeSong(*b, "NEW ONE", 1, 87, 1);
    a->grounds[1].bpm = 200;
    Rig r(*a);
    r.sv.saveSlot(3, *b);
    r.lead(100);
    r.seconds(1);
    ok(r.f.notes.empty() && !r.tp->playing, "a leader that only ticks starts nothing");
    r.send(midi::Type::Start);
    r.blocks(2);
    r.to(20);
    r.tp->nextPat = 1;
    r.to(40);
    ok(r.tp->pat == 1 && tempoHeard(*r.pj, *r.tp, r.pj->grounds[1].bpm) == 100,
       "a Ground's own tempo gives way to the leader's: " +
           std::to_string(tempoHeard(*r.pj, *r.tp, r.pj->grounds[1].bpm)));
    r.load(3);
    r.to(80);
    ok(!strcmp(r.pj->name, "NEW ONE"), "(the second song is in)");
    ok(off(r.f, 0, 0) == 0, "following, every note falls on the leader's step through a Ground and a song");
    for (int k = 0; k < 5; ++k) {
        const size_t n = r.f.notes.size();
        const int at = r.tp->gstep;
        r.seconds(0.1 + 0.037 * k);
        const int moved = r.tp->gstep;
        r.send(midi::Type::Stop);
        r.seconds(0.5);
        ok(!r.tp->playing && r.f.hanging() == 0, "STOP from the leader: nothing hangs");
        const size_t m = r.f.notes.size();
        r.send(midi::Type::Continue);
        r.seconds(1);
        ok((int)(m - n) == moved - at && r.f.notes.size() > m, "CONTINUE goes on");
    }
    r.lead(174);
    r.seconds(3);
    ok(abs(tempoHeard(*r.pj, *r.tp, 0) - 174) <= 2,
       "the leader turns its tempo up, and it is heard: " + std::to_string(tempoHeard(*r.pj, *r.tp, 0)));
    const size_t n = r.f.notes.size();
    r.send(midi::Type::Start);
    r.blocks(1);
    r.seconds(2);   // from the top, without a STOP
    ok(r.f.starts == 2 && off(r.f, n + 1, 1) == 0 && r.tp->gstep < 26,
       "START again while it plays: from the top, on the leader's step");
}

// Slots: Ground 1 twice, Ground 2, Ground 3, a bar each; lane 9 is muted from the second time round of slot 1 on.
static void songFollows() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 1);
    a->rowLen = 3;
    a->row[0] = RowSlot{0, 2, 0, 0};
    a->row[1] = RowSlot{1, 1, 0, 0};
    a->row[2] = RowSlot{2, 1, 0, 0};
    a->rowLoop = 0;
    rowEventAdd(*a, 0, 20, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 9, 0, 1});
    const int kGround[] = {0, 0, 1, 2};
    const auto page = [](Rig& r) {
        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
        r.blocks(2);
    };
    // on a Ground's last step the next is in already
    const auto plays = [&](Rig& r, int from, int to, const std::string& how) {
        std::string bad;
        for (int s = from; s < to && bad.empty(); ++s) {
            const int was = r.tp->gstep;
            for (int i = 0; i < 4000 && r.tp->playing && r.tp->gstep == was; ++i) r.blocks(1);
            const int now = (r.tp->shownStep + 16) % 16;
            if (!r.tp->playing || !r.tp->songPlaying || (s % 16 < 15 && r.tp->pat != kGround[s / 16]) || now != s % 16)
                bad = "step " + std::to_string(s) + " is Ground " + std::to_string(r.tp->pat + 1) + ", step " +
                    std::to_string(now);
            else if (laneMuted(*r.pj, *r.tp, 9) != (s >= 20)) bad = "step " + std::to_string(s) + ": lane 9's mute";
        }
        ok(bad.empty(), how + (bad.empty() ? "" : ": " + bad));
    };
    const auto say = [](Rig& r, int step) { r.send(midi::Type::SongPosition, 0, step & 127, step >> 7); };
    for (const bool press : {false, true}) {
        const std::string how = press ? " (PLAY waited for it)" : " (from its START alone)";
        Rig r(*a);
        page(r);
        if (press) {
            r.send(midi::Type::Clock);
            r.blocks(1);
            r.key(Key::Play);
            ok(r.tp->playing && r.tp->gstep < 0, "PLAY waits for the leader");
        }
        r.send(midi::Type::Start);
        r.blocks(1);
        r.lead(120);
        plays(r, 0, 63, "the leader's clock plays the song's row" + how);
        r.seconds(1);
        ok(!r.tp->playing && off(r.f, 0, 0) == 0 && r.f.notes.size() == 64 && !laneMuted(*r.pj, *r.tp, 9),
           "it ends where the song does, and what it moved goes home" + how + ": " + std::to_string(r.f.notes.size()) +
               " notes");
    }
    for (const int at : {0, 7, 16, 25, 32, 40, 62}) {   // a DAW started in the middle
        Rig r(*a);
        page(r);
        say(r, at);
        r.send(midi::Type::Continue);
        r.blocks(1);
        r.lead(120);
        plays(r, at, at + 12 > 63 ? 63 : at + 12,
              "the leader says step " + std::to_string(at) + " and CONTINUE: the song is there");
    }
    {
        Rig r(*a);
        page(r);
        r.send(midi::Type::Start);
        r.blocks(1);
        r.lead(120);
        plays(r, 0, 23, "it plays");
        r.lead(0);
        r.send(midi::Type::Stop);
        r.seconds(0.3);
        ok(!r.tp->playing && !laneMuted(*r.pj, *r.tp, 9), "STOP");
        r.key(Key::Lane);
        r.send(midi::Type::Continue);
        r.blocks(1);
        r.lead(120);
        plays(r, 23, 40, "CONTINUE goes on in the song where it stopped, on another page too");
        r.lead(0);
        say(r, 5);
        r.blocks(1);
        r.lead(120);
        plays(r, 5, 30, "a leader that jumps back while it plays takes the song along");
        r.lead(0);
        say(r, 64);
        r.blocks(2);
        r.lead(120);
        r.seconds(1);
        ok(!r.tp->playing, "a place past the end of a song that stops: silence");
        r.send(midi::Type::Stop);
        r.lead(0);
        say(r, 34);
        r.send(midi::Type::Continue);
        r.blocks(1);
        r.lead(120);
        plays(r, 34, 50, "and back inside it, it plays again");
        r.lead(0);
        r.send(midi::Type::Stop);
        r.blocks(1);
        r.pj->rowLoop = 1;
        say(r, 64 * 3 + 33);
        r.send(midi::Type::Continue);
        r.blocks(1);
        r.lead(120);
        plays(r, 33, 48, "a song that goes round is counted round");
    }
    {   // SYNC pulses, two to a beat: PLAY waits for the first
        gLeader = 2;
        Rig r(*a);
        static bool high;
        high = false;
        r.inst->setSyncPins([] { return high; }, nullptr);
        page(r);
        r.key(Key::Play);
        for (int p = 0; p < 40; ++p) {
            high = true;
            r.blocks(8);
            high = false;
            r.blocks(336);
        }
        ok(!r.tp->playing && r.f.notes.size() == 64 && r.tp->songEnds == 1,
           "on SYNC, PLAY on the song page plays the song's row to its end: " + std::to_string(r.f.notes.size()) +
               " notes");
        gLeader = 1;
    }
    {   // no song on: the Ground
        Rig r(*a);
        r.pj->grounds[0].bars = 2;
        say(r, 32 * 5 + 21);
        r.send(midi::Type::Continue);
        r.blocks(1);
        r.lead(120);
        r.blocks(40);
        ok(r.tp->playing && !r.tp->songPlaying && r.tp->pat == 0 && r.tp->shownStep == 21,
           "off the song page, the Ground loops from the leader's place in it: step " +
               std::to_string(r.tp->shownStep));
    }
}

static void chain() {
    std::unique_ptr<Project> a(new Project);
    {
        makeSong(*a, "A SONG", 1, 120, 1);
        Rig r(*a);
        r.lead(100);
        r.seconds(0.5);
        for (int k = 1; k <= 3; ++k) {
            r.key(Key::Play);
            r.seconds(1.0 + 0.031 * k);
            ok(r.f.starts == k && r.f.running,
               "PLAY under a leader that only ticks starts the machine after it: " + std::to_string(r.f.starts));
            ok(!r.f.notes.empty() && off(r.f, 0, 0) == 0, "and it is on Folly's step");
            r.key(Key::Stop);
            r.blocks(2);
            ok(r.f.stops == k && !r.f.running, "STOP stops it: " + std::to_string(r.f.stops));
            r.f.notes.clear();
        }
        r.send(midi::Type::Start);
        r.seconds(1);
        r.send(midi::Type::Stop);
        r.seconds(0.2);
        ok(r.f.starts == 4 && r.f.stops == 4, "the leader's own START and STOP go on once each");
        r.key(Key::Play);
        r.lead(0);
        r.send(midi::Type::Start);
        r.blocks(1);
        r.lead(100);
        r.seconds(0.5);
        r.send(midi::Type::SongPosition, 0, 32, 0);
        r.seconds(0.5);
        ok(r.f.starts <= 6 && r.f.running, "PLAY that waited for START, and a jump: it runs on");
        const int stops = r.f.stops;
        leader(*r.tp, 0);
        r.seconds(1);
        ok(r.f.running && r.f.stops == stops && r.tp->playing, "CLOCK IN on IGNORE: no STOP");
    }
    {
        makeSong(*a, "A SONG", 1, 120, 1);
        a->rowLen = 1;
        a->row[0] = RowSlot{0, 1, 0, 0};
        a->rowLoop = 0;
        Rig r(*a);
        if (!r.ui->onSong()) r.shiftKey(Key::Lane);
        r.blocks(2);
        r.send(midi::Type::Start);
        r.lead(120);
        r.seconds(3);
        ok(!r.tp->playing && r.f.running && r.f.stops == 0,
           "a song that ends stops Folly, not the leader's other machines");
    }
    for (const double bpm : {90.0, 120.0, 171.0}) {
        makeSong(*a, "A SONG", 1, 110, 2);
        Rig r(*a);
        static bool high;
        high = false;
        r.inst->setSyncPins([] { return high; }, nullptr);
        const int pulse = (int)(kRate * 30 / bpm / kBlock + 0.5);
        const auto beat = [&](int n) {
            for (int p = 0; p < n; ++p) {
                high = true;
                r.blocks(8);
                high = false;
                r.blocks(pulse - 8);
            }
        };
        beat(3);
        ok(r.f.clocks.empty() && !r.f.starts, "on SYNC, stopped, nothing goes out");
        r.key(Key::Play);
        beat(32);
        const std::string at = " at " + std::to_string((int)bpm);
        ok(r.f.starts == 1 && r.f.ticks == 32 * 12, "32 pulses are 384 clocks" + at + ": " + std::to_string(r.f.ticks));
        ok(off(r.f, 0, 0) == 0 && r.f.notes.size() == 64,
           "each step on the follower's step" + at + ": " + std::to_string(r.f.notes.size()));
        ok(bursts(r.f, bpm) == 0, "and the clocks are even" + at);
        r.seconds(1);
        ok(r.f.ticks == 32 * 12, "the pulses stop, and so does the clock" + at);
        r.key(Key::Stop);
        r.blocks(1);
        ok(r.f.stops == 1 && r.f.hanging() == 0, "STOP goes on" + at);
    }
}

// A leader on the SYNC socket has no START to send, only pulses after a silence.
static void syncRestarts() {
    std::unique_ptr<Project> a(new Project);
    static bool high;
    const auto pulses = [](Rig& r, int n, double bpm) {
        const int every = (int)(kRate * 30 / bpm / kBlock + 0.5);
        for (int p = 0; p < n; ++p) {
            high = true;
            r.blocks(8);
            high = false;
            r.blocks(every - 8);
        }
    };
    // the leader may come back at another tempo
    for (const int first : {5, 7, 21})
        for (const double then : {120.0, 40.0, 240.0}) {
            makeSong(*a, "A SONG", 1, 120, 2);
            a->grounds[0].bars = 2;
            Rig r(*a);
            high = false;
            r.inst->setSyncPins([] { return high; }, nullptr);
            r.key(Key::Play);
            const std::string how =
                " (" + std::to_string(first) + " pulses, 5 s, then " + std::to_string((int)then) + ")";
            pulses(r, first, 120);
            r.seconds(5);
            const size_t n = r.f.notes.size();
            ok(r.tp->playing && r.tp->gstep == first * 2 - 1,
               "it waits on its step" + how + ": " + std::to_string(r.tp->gstep));
            pulses(r, 1, then);
            ok(r.f.notes.size() > n && r.f.notes[n].ticks <= 2, "a leader that starts again finds step 1" + how);
            pulses(r, 23, then);
            ok(r.tp->playing && r.tp->gstep == 24 * 2 - 1,
               "and they stay together" + how + ": step " + std::to_string(r.tp->gstep));
            // step 2 falls by the old tempo: a faster one is not known yet
            ok(r.f.starts == 2 && r.f.stops == 1 && off(r.f, n, 0) <= (then > 120),
               "and so does the machine after it" + how);
        }
    for (const double bpm : {12.0, 20.0, 40.0}) {
        makeSong(*a, "A SONG", 1, 120, 2);
        Rig r(*a);
        high = false;
        r.inst->setSyncPins([] { return high; }, nullptr);
        r.key(Key::Play);
        pulses(r, 20, bpm);
        r.seconds(30 / bpm);
        pulses(r, 1, bpm);
        r.seconds(60 / bpm);
        pulses(r, 1, bpm);
        ok(r.f.starts == 1 && r.tp->gstep >= 42,
           "a slow leader plays on at " + std::to_string((int)bpm) + ": step " + std::to_string(r.tp->gstep));
    }
}

// At exact times: pulses left out, an edge that is no pulse, a player who starts Folly again by hand.
static void syncGaps() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 2);
    static bool high;
    // n pulses from sample `at`, and the time to the next
    const auto lead = [](Rig& r, double& at, int n, double bpm) {
        for (; n; --n, at += kRate * 30 / bpm) {
            while ((double)r.samples < at) {
                high = false;
                r.blocks(1);
            }
            for (int i = 0; i < 7; ++i) {
                high = true;
                r.blocks(1);
            }
        }
        high = false;
    };
    const auto rig = [&] {
        std::unique_ptr<Rig> r(new Rig(*a));
        high = false;
        r->inst->setSyncPins([] { return high; }, nullptr);
        r->key(Key::Play);
        return r;
    };
    for (const double bpm : {45.0, 117.0, 240.0})
        for (const int out : {1, 2, 3}) {
            int again = 0;
            for (int phase = 0; phase < 8; ++phase) {
                const auto r = rig();
                double at = (double)r->samples + 1000 + phase * 7.3;
                lead(*r, at, 6, bpm);
                at += out * kRate * 30 / bpm;
                lead(*r, at, 2, bpm);
                again += r->f.starts - 1;
            }
            ok(again == (out == 3 ? 8 : 0),
               std::to_string(out) + " left out at " + std::to_string((int)bpm) + ": begins again in " +
                   std::to_string(again) + " of 8");
        }
    for (const double part : {0.1, 0.3, 0.8}) {
        const auto r = rig();
        double at = (double)r->samples + 1000;
        lead(*r, at, 6, 100);
        const double next = at;
        at -= kRate * 30 / 100 * (1 - part);
        lead(*r, at, 1, 100);
        at = next;
        lead(*r, at, 12, 100);
        ok(r->f.starts == 1 && r->tp->gstep >= 36,
           "a false edge does not begin it again: step " + std::to_string(r->tp->gstep));
    }
    for (const double then : {45.0, 60.0, 200.0}) {
        const auto r = rig();
        double at = (double)r->samples + 1000;
        lead(*r, at, 6, 240);
        r->seconds(2);
        r->key(Key::Stop);
        r->key(Key::Play);
        r->seconds(1);
        at = (double)r->samples + 500;
        lead(*r, at, 16, then);
        r->seconds(20 / then);
        ok(r->tp->gstep == 31,
           "PLAY by hand in the silence, back at " + std::to_string((int)then) + ": step " +
               std::to_string(r->tp->gstep));
    }
}

static void pickedInSilence() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    static bool high;
    // a Ground; another song; a slot of the song; a Ground over the song
    for (const bool sync : {true, false})
        for (const int what : {0, 1, 2, 3}) {
            makeSong(*a, "OLD ONE", 1, 120, sync ? 2 : 1);
            makeSong(*b, "NEW ONE", 1, 120, sync ? 2 : 1);
            if (what >= 2) {
                a->rowLen = 3;
                for (uint8_t i = 0; i < 3; ++i) a->row[i] = RowSlot{i, 1, 0, 0};
            }
            Rig r(*a);
            r.sv.saveSlot(3, *b);
            high = false;
            r.inst->setSyncPins([] { return high; }, nullptr);
            if (what >= 2)
                if (!r.ui->onSong()) r.shiftKey(Key::Lane);
            const auto go = [&](int steps) {
                if (!sync) {
                    r.lead(120);
                    r.blocks((int)(steps * kRate / 8 / kBlock));
                    r.lead(0);
                    return;
                }
                for (int p = 0; p < steps / 2; ++p) {
                    high = true;
                    r.blocks(8);
                    high = false;
                    r.blocks((int)(kRate / 4 / kBlock + 0.5) - 8);
                }
            };
            if (sync) r.key(Key::Play);
            else {
                r.send(midi::Type::Start);
                r.blocks(1);
            }
            go(6);
            r.seconds(2);
            const std::string how = std::string(sync ? " (SYNC, " : " (START, ") + std::to_string(what) + ")";
            ok(r.tp->playing && r.tp->gstep >= 4 && r.tp->songPlaying == (what >= 2), "it waits in its run" + how);
            if (what == 1) r.load(3);
            else if (what == 2) r.tp->jumpTo = 2;
            else r.tp->nextPat = 1;
            r.seconds(1);
            if (!sync) {
                r.send(midi::Type::Start);
                r.blocks(1);
            }
            go(4);
            ok(r.tp->gstep >= 2 && r.tp->gstep <= 4, "it begins again" + how + ": step " + std::to_string(r.tp->gstep));
            if (what == 0) ok(r.tp->pat == 1 && r.tp->nextPat < 0, "the Ground picked is the one that begins" + how);
            if (what == 1)
                ok(!strcmp(r.pj->name, "NEW ONE") && !r.tp->song.waits(),
                   "the song asked for is the one that begins" + how + ": " + r.pj->name);
            if (what == 2) ok(r.tp->pat == 2 && r.tp->playRow == 2, "the slot picked is the one that begins" + how);
            if (what == 3) {
                ok(r.tp->pat == 0 && r.tp->nextPat == 1, "the song begins at its top, the Ground picked waits" + how);
                go(16);
                ok(r.tp->pat == 1 && r.tp->songAside, "and comes after the song's first" + how);
            }
            r.key(Key::Stop);
            r.seconds(0.2);
            ok(r.f.hanging() == 0, "no note hangs" + how);
        }
}

static void keyboard() {
    std::unique_ptr<Project> a(new Project), b(new Project);
    makeSong(*a, "OLD ONE", 0, 120);
    makeSong(*b, "NEW ONE", 0, 87);
    const int kLane = 5;
    a->sounds[kLane].midiCh = 6;
    b->sounds[kLane].midiCh = 9;   // the new song's lane is on another channel
    for (Project* p : {a.get(), b.get()})
        for (int g = 0; g < 4; ++g)
            for (auto st : laneEd(*p, g, 0).st) st.ov = 0;
    const auto quiet = [](Rig& r) {
        for (int i = 0; i < 100; ++i) {
            bool any = false;
            for (int l = 0; l < kSounds; ++l) any = any || r.inst->activeVoices(l);
            if (!any) return true;
            r.seconds(0.25);
        }
        return false;
    };
    for (const char* what : {"a song", "STOP", "a Ground", "a take"}) {
        Rig r(*a);
        r.sv.saveSlot(3, *b);
        if (!strcmp(what, "a take")) {
            r.ui->keyDown(Key::Rec);
            r.key(Key::Play);
            r.ui->keyUp(Key::Rec);
        } else r.key(Key::Play);
        r.to(4);
        r.send(midi::Type::NoteOn, 5, 60, 100);
        r.send(midi::Type::NoteOn, 5, 67, 100);
        r.blocks(20);
        ok(r.inst->activeVoices(kLane) >= 1, std::string("the keys sound on their lane, before ") + what);
        if (!strcmp(what, "a song")) r.load(3);
        if (!strcmp(what, "a Ground")) r.tp->nextPat = 1;
        if (!strcmp(what, "STOP")) r.key(Key::Stop);
        r.to(40);
        r.seconds(0.3);
        r.send(midi::Type::NoteOff, 5, 60, 0);
        r.send(midi::Type::NoteOff, 5, 67, 0);
        r.blocks(4);
        ok(quiet(r), std::string("let go, no key hangs after ") + what);
    }
}

static void recorded() {
    const int kLane = 5;
    struct Case {
        const char* what;
        int ch, pitch;
        uint8_t role;
    } cases[] = {{"a keyboard on the lane's channel", 6, (int)Follow::Free, 0},
                 {"a keyboard on a channel no lane has, the lane on screen", 12, (int)Follow::Free, 0},
                 {"a lane in the key", 6, (int)Follow::Key, 0},
                 {"a lane on the chord", 6, (int)Follow::Chord, 0}};
    for (const Case& c : cases) {
        std::unique_ptr<Project> a(new Project);
        makeSong(*a, "KEYS", 0, 120);
        for (auto st : laneEd(*a, 0, 0).st) st.ov = 0;
        a->sounds[kLane].midiCh = 6;
        a->grounds[0].lanes[kLane].pitch = (uint8_t)c.pitch;
        const int root = a->grounds[0].lanes[kLane].root;
        Rig r(*a);
        r.ui->layerDown(kLane);
        r.blocks(1);
        r.ui->layerUp(kLane);
        r.blocks(40);
        r.ui->undoing().start();
        r.key(Key::Rec);
        r.key(Key::Play);
        const int notes[] = {root, root + 7, root + 12, root + 36};
        const int at[] = {2, 5, 8, 12}, held[] = {1, 1, 3, 1};
        for (int k = 0; k < 4; ++k) {
            r.to(at[k]);
            r.send(midi::Type::NoteOn, c.ch - 1, notes[k], 70 + k);
            r.to(at[k] + held[k]);
            r.send(midi::Type::NoteOff, c.ch - 1, notes[k], 0);
            r.blocks(2);
        }
        r.key(Key::Rec);
        r.to(16);
        int on = 0;
        for (int i = 0; i < 16; ++i) on += stepOn(stepAt(r.pj->grounds[0], kLane, i));
        ok(on == 4, std::string(c.what) + ": four keys, four steps (" + std::to_string(on) + ")");
        const size_t from = r.f.notes.size();
        r.pj->sounds[kLane].midiCh = 6;
        r.to(33);
        std::vector<int> heard;
        for (size_t i = from; i < r.f.notes.size(); ++i) heard.push_back(r.f.notes[i].note);
        for (int k = 0; k < 4; ++k) {
            const StepCore& st = stepAt(r.pj->grounds[0], kLane, at[k]);
            const int want = notes[k];
            ok(stepOn(st) && st.vel == 70 + k && abs(st.micro) <= 1,
               std::string(c.what) + ": on its step, as hard as it was played");
            if (k == 2)
                ok(abs(gateLen(st.gate) - 3 * kGatePerStep) <= kGatePerStep / 8,
                   std::string(c.what) + ": as long as it was held (" + std::to_string(gateLen(st.gate)) + ")");
            if (c.pitch == (int)Follow::Free)
                ok(stepNotch(*r.pj, r.pj->grounds[0], kLane, st) == want - root,
                   std::string(c.what) + ": the note played (" +
                       std::to_string(stepNotch(*r.pj, r.pj->grounds[0], kLane, st)) + ")");
        }
        if (c.pitch != (int)Follow::Free)
            ok(heard.size() >= 4 && heard[0] % 12 == notes[0] % 12 && heard[2] == heard[0] + 12,
               std::string(c.what) + ": it plays back the notes played");
        r.key(Key::SongK);
        on = 0;
        for (int i = 0; i < 16; ++i) on += stepOn(stepAt(r.pj->grounds[0], kLane, i));
        ok(!on, std::string(c.what) + ": one UNDO takes the take back");
    }
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "PADS", 0, 120);
    for (auto st : laneEd(*a, 0, 0).st) st.ov = 0;
    for (int l : {7, 8}) {
        a->sounds[l].midiCh = 10;
        a->sounds[l].midiNote = (uint8_t)(36 + l);
    }
    for (int l : {7, 8})
        for (auto st : laneEd(*a, 0, l).st) st.ov = 0;
    Rig r(*a);
    r.key(Key::Rec);
    r.key(Key::Play);
    r.to(3);
    r.send(midi::Type::NoteOn, 9, 44, 90);
    r.blocks(4);
    r.send(midi::Type::NoteOff, 9, 44, 0);
    r.to(6);
    ok(stepOn(stepAt(r.pj->grounds[0], 8, 3)) && !stepOn(stepAt(r.pj->grounds[0], 7, 3)),
       "a pad is written on its own lane");
    r.key(Key::Rec);
    r.to(9);
    r.send(midi::Type::NoteOn, 9, 44, 90);
    r.blocks(4);
    r.to(12);
    ok(!stepOn(stepAt(r.pj->grounds[0], 8, 9)), "and with REC off nothing is written");
}

// From a sequencer on eight channels.
static void takeWithoutEnd() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "TAKE", 0, 120);
    for (int l = 0; l < 8; ++l) {
        a->sounds[l].midiCh = (uint8_t)(l + 1);
        a->grounds[0].lanes[l].pitch = (uint8_t)Follow::Free;
    }
    Rig r(*a);
    r.ui->turn(0, 1);
    r.blocks(1000);
    const int before = r.ui->undoing().undos();
    const std::unique_ptr<Ground> was(new Ground(r.pj->grounds[0]));
    r.key(Key::Rec);
    r.key(Key::Play);
    uint32_t s = 1;
    const auto rnd = [&](uint32_t n) {
        s = s * 1664525u + 1013904223u;
        return (int)((s >> 8) % n);
    };
    size_t full = 0;
    for (int i = 0; i < 4000; ++i) {
        const int ch = rnd(8), note = 48 + rnd(25);
        r.send(midi::Type::NoteOn, ch, note, 30 + rnd(90));
        r.blocks(2 + rnd(12));
        r.send(midi::Type::NoteOff, ch, note, 0);
        r.blocks(1 + rnd(8));
        if (i == 1999) full = r.ui->undoing().used();
    }
    ok(before > 0 && r.ui->undoing().undos() == before + 1,
       "a take of 4000 notes is one step, and what came before it is there: " +
           std::to_string(r.ui->undoing().undos()));
    ok(full && r.ui->undoing().used() < full + 400,
       "its record does not grow with the notes: " + std::to_string(r.ui->undoing().used()) + " bytes, " +
           std::to_string(full) + " at half");
    r.key(Key::Rec);
    r.key(Key::Stop);
    r.blocks(100);
    r.key(Key::SongK);
    r.blocks(100);
    ok(!memcmp((const void*)was->steps, (const void*)r.pj->grounds[0].steps, sizeof was->steps),
       "one UNDO, and none of its notes is left: " + std::string(r.ui->toast() ? r.ui->toast() : ""));
}

// UNDO of a song load must bring the old song's own sounds and its kit's number, and REDO the new one's, in every order
// the rest can come.
struct LoadOrder {
    // START so many main loop passes after the load, -1: the old song plays and the new one comes on its line
    int start;
    int card;   // the step its row lands a card on, -1: none
    bool kit;   // the first slot is on a kit
    int stops;   // STOP so many passes after START, or after the load (0: it plays on)
    int stall;   // blocks the main loop misses, 21 passes after that (0: none)
    int oldCard;   // the old song has a card on the first step of its row too: 1 with a kit there, 2 without
    // STOP in the very pass START came in; then a knob, and START again with the main loop held up while the kit and
    // the card land
    bool later;
};
static void loadOrder(const LoadOrder& o) {
    std::unique_ptr<Project> a(new Project), b(new Project), was(new Project), now(new Project), back(new Project);
    static Kit home, staged, kit;
    const auto deal = [&](Project& p, const char* name, int own, int slotKit, int card) {
        makeSong(p, name, 1, 120, 1);
        factoryKitInto(own, kit);
        putKitPart(p, kit);
        p.sounds[0].engine = core::unit::Drum;
        p.sounds[1].params[2] = (int16_t)(p.sounds[1].params[2] + own);
        p.rowLen = 2;
        p.row[0] = p.row[1] = RowSlot{};
        p.row[0].kit = (uint8_t)slotKit;
        p.row[0].times = p.row[1].times = 1;
        if (card >= 0)
            rowEventAdd(p, 0, (uint32_t)card,
                        core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")});
    };
    deal(*a, "OLD ONE", 9, o.oldCard == 1 ? 2 : 0, o.oldCard ? 0 : -1);
    if (!o.oldCard) a->rowLen = 0;
    deal(*b, "NEW ONE", 7, o.kit ? 2 : 0, o.card);
    Rig r(*a);
    r.tp->songKit.home = &home;
    r.tp->kit.staged = &staged;
    r.sv.saveSlot(3, *b);
    r.ui->refreshCard();
    if (!r.ui->onSong()) r.shiftKey(Key::Lane);
    r.blocks(300);
    r.ui->undoing().start();
    // the song's own sounds: without its slot's kit and what the cards on the table add
    const auto own = [&](Project& out) {
        alignas(CardTable) static uint8_t table[sizeof(CardTable)];
        out = *r.pj;
        memcpy(table, (const void*)&r.tp->cards, sizeof table);
        reinterpret_cast<CardTable*>(table)->unbase(out);
        if (r.tp->songKit.on) putKitHome(out, home);
    };
    const auto same = [](const Project& x, const Project& y) {
        return !strcmp(x.name, y.name) && x.kit == y.kit &&
            !memcmp((const void*)x.sounds, (const void*)y.sounds, sizeof x.sounds) &&
            !memcmp((const void*)&x.fx, (const void*)&y.fx, sizeof x.fx);
    };
    const std::string how = (o.start < 0 ? std::string(", on its line") : ", START after " + std::to_string(o.start)) +
        (o.kit ? ", on a kit" : "") + (o.card >= 0 ? ", a card on step " + std::to_string(o.card) : "") +
        (o.stops ? ", STOP after " + std::to_string(o.stops) : "") +
        (o.stall ? ", " + std::to_string(o.stall) + " blocks missed" : "") +
        (o.oldCard ? ", the old one with a card" : "") + (o.oldCard == 1 ? " and a kit" : "") +
        (o.later ? ", STOP in the same pass, a knob and START again" : "");
    own(*was);
    if (o.start < 0) {
        r.lead(120);
        r.send(midi::Type::Start);
        r.blocks(100);
        r.load(3);
        for (int i = 0; i < 6000 && strcmp(r.pj->name, "NEW ONE"); ++i) r.blocks(1);
    } else {
        r.load(3);
        r.blocks(o.start);
        r.lead(120);
        r.send(midi::Type::Start);
    }
    if (o.later) {
        r.missed(1);
        r.send(midi::Type::Stop);
    }
    if (o.stops) {
        r.blocks(o.stops);
        r.send(midi::Type::Stop);
    }
    if (o.stall) {
        r.blocks(21);
        r.missed(o.stall);
    }
    r.blocks(o.card > 2 ? 2600 : 1000);
    own(*now);
    ok(!strcmp(now->name, "NEW ONE"), "(the new song came)" + how);
    ok(r.ui->undoing().undos() == 1, "a load is one step: " + std::to_string(r.ui->undoing().undos()) + how);
    if (o.later) {
        r.ui->turn(2, 1);
        r.send(midi::Type::Start);
        r.missed(350);
        r.blocks(700);
        ok(r.ui->undoing().undos() == 2,
           "the knob is one step after it: " + std::to_string(r.ui->undoing().undos()) + how);
    }
    r.send(midi::Type::Stop);
    r.blocks(40);
    r.lead(0);
    r.blocks(300);
    if (o.later) {
        r.key(Key::SongK);
        r.blocks(300);
        own(*back);
        ok(same(*back, *now), "UNDO of the knob leaves the new song as it came: " + std::string(back->name) + how);
    }
    for (const bool again : {false, true, false}) {
        if (again) r.ui->keyDown(Key::Shift);
        r.key(Key::SongK);
        if (again) r.ui->keyUp(Key::Shift);
        r.blocks(300);
        own(*back);
        ok(same(*back, again ? *now : *was),
           std::string(again ? "REDO has the new song" : "UNDO has the old song") +
               ", its sounds and its kit's number: " + back->name + ", kit " + std::to_string(back->kit) + how);
    }
}
static void loadOrders() {
    for (const bool kit : {false, true})
        for (const int card : {-1, 0, 1, 2, 8})
            for (const int start : {-1, 0, 2, 10, 41, 60}) loadOrder({start, card, kit, 0, 0, 0, false});
    for (const int start : {-1, 0, 1, 2, 3, 4})
        for (const int stops : {1, 2, 3}) loadOrder({start, 2, true, stops, 0, 0, false});
    for (const int start : {-1, 0, 10})
        for (const int stall : {300, 650, 1400})
            for (const int oldCard : {0, 1}) loadOrder({start, 2, true, 0, stall, oldCard, false});
    // one card on both
    for (const int oldCard : {1, 2})
        for (const int card : {0, 2}) loadOrder({-1, card, true, 0, 0, oldCard, false});
    // the old one has the same kit: it is ready for the first block
    for (const int start : {0, 1, 2})
        for (const int card : {-1, 0, 2}) loadOrder({start, card, true, 0, 0, 1, true});
}

// The World must answer it as it answers the lane's own key.
static void worldHears() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "LISTENS", 0, 120);
    for (auto st : laneEd(*a, 0, 0).st) st.ov = 0;
    Ground& g = a->grounds[0];
    g.rest = EN_PEAK;
    play::setWorld(g, 0, core::unit::Aftershock);
    g.worlds[0].hear = 7;
    play::tap(g, 1, 0, 0);
    a->sounds[1].midiCh = 3;   // its hits go down the cable, to be counted
    a->sounds[7].midiCh = 10;
    for (bool played : {false, true}) {
        Rig r(*a);
        r.key(Key::Play);
        r.to(5);
        if (played) {
            r.send(midi::Type::NoteOn, 9, 60, 100);
            r.blocks(4);
            r.send(midi::Type::NoteOff, 9, 60, 0);
        }
        r.to(14);
        int n = 0;
        for (const Follower::Note& x : r.f.notes) n += x.ch == 2;
        ok(played ? n > 0 : n == 0,
           std::string("Aftershock ") + (played ? "answers a pad over MIDI: " : "is silent while nobody plays: ") +
               std::to_string(n) + " hits");
    }
}

// Whoever starts first leads, until STOP.
static void whoLeads() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 0);
    {
        Rig r(*a);
        r.lead(100);
        r.seconds(1);
        r.send(midi::Type::Start);
        r.seconds(1);
        ok(!r.tp->playing && r.f.clocks.empty() && r.tp->startsIgnored == 1,
           "IGNORE: another machine's START and clock do nothing, and it is known that one came");
        r.key(Key::Play);
        r.seconds(2);
        ok(r.f.starts == 1 && r.f.ticks >= 95 && r.f.ticks <= 98 && off(r.f, 0, 0) == 0,
           "PLAY plays at the song's own tempo beside it: " + std::to_string(r.f.ticks) + " ticks");
    }
    gLeader = 1;
    {
        Rig r(*a);
        r.key(Key::Play);
        r.seconds(1);
        ok(r.tp->playing && r.tp->gstep >= 7 && !r.tp->clockExt && r.f.starts == 1 && off(r.f, 0, 0) == 0,
           "FOLLOW with no clock there: PLAY plays alone, and sends its own");
        const int ticks = r.f.ticks;
        r.lead(90);
        r.send(midi::Type::Start);
        r.seconds(2);
        ok(!r.tp->clockExt && r.f.starts == 1 && abs(r.f.ticks - ticks - 96) <= 2 && off(r.f, 0, 0) == 0,
           "a machine that starts after it changes nothing: " + std::to_string(r.f.ticks - ticks));
        r.send(midi::Type::Stop);
        r.blocks(4);
        ok(r.tp->playing, "nor does its STOP");
        r.key(Key::Stop);
        r.seconds(0.5);
        ok(r.f.stops == 1, "STOP goes out once");
        const size_t n = r.f.notes.size();
        r.send(midi::Type::Start);
        r.seconds(2);
        ok(r.tp->playing && r.tp->clockExt == 1 && r.f.starts == 2 && off(r.f, n, 0) == 0 &&
               abs(tempoHeard(*r.pj, *r.tp, 0) - 90) <= 1,
           "after STOP the other one leads");
        r.key(Key::Stop);
        r.seconds(0.5);
        const size_t m = r.f.notes.size();
        r.key(Key::Play);
        r.seconds(1);
        ok(r.tp->clockExt == 1 && off(r.f, m, 0) == 0, "PLAY joins a clock that runs");
        r.key(Key::Stop);
        r.lead(0);
        r.seconds(1);
        r.key(Key::Play);
        r.seconds(1);
        ok(!r.tp->clockExt && r.tp->gstep >= 7, "and with that clock gone, PLAY plays alone again");
    }
    {
        static bool high;
        high = false;
        Rig r(*a);
        r.tp->wires.set(Wire::PulsesIn, 1);
        r.inst->setSyncPins([] { return high; }, nullptr);
        r.key(Key::Play);
        r.seconds(1);
        ok(r.tp->clockExt == 2 && r.tp->gstep < 0, "PLAY waits for the first pulse");
        for (int p = 0; p < 4; ++p) {
            high = true;
            r.blocks(8);
            high = false;
            r.blocks(336);
        }
        ok(r.tp->gstep >= 6, "and goes with them");
        r.key(Key::Stop);
        r.lead(120);
        r.seconds(0.5);
        r.key(Key::Play);
        r.seconds(1);
        ok(r.tp->clockExt == 1 && r.tp->gstep >= 7, "a MIDI clock that runs goes before them");
    }
}

static void whatGoesOut() {
    {
        std::unique_ptr<Project> a(new Project);
        makeSong(*a, "A SONG", 1, 120, 1);
        Rig r(*a);
        const auto counted = [&] { return (int)(uint8_t)r.tp->ticksOut; };
        r.lead(120);
        r.send(midi::Type::Start);
        r.seconds(3);
        const int went = (int)r.f.clocks.size();
        ok(went > 100 && counted() == (went & 255),
           "every clock out is counted: " + std::to_string(counted()) + " of " + std::to_string(went));
        ok((int)((r.tp->ticksOut >> 8) / Arrivals::kFine) - (int)(r.f.clocks.back() * 1000) <= 1,
           "and the last one's time is when it went");
        r.lead(0);
        r.seconds(3);
        ok(r.tp->playing && counted() == (went & 255) && !r.ui->cable(Ui::TicksOut).on,
           "the leader gone: nothing runs out");
    }
    std::unique_ptr<Project> a(new Project);
    for (int s = 0; s <= kWires[(int)Wire::Sends].top; ++s)
        for (const int who : {0, 1}) {
            makeSong(*a, "A SONG", 1, 120, who);
            Rig r(*a);
            r.tp->wires.set(Wire::Sends, s);
            if (who) {
                r.lead(120);
                r.blocks(20);
            }
            r.key(Key::Play);
            r.seconds(1);
            const std::string how = std::string(wires::kSends[s]) + (who ? ", following" : ", leading");
            const int bits = wires::kSendBits[s];
            ok(!r.f.notes.empty() == !!(bits & wires::kNotes) && !r.f.clocks.empty() == !!(bits & wires::kClock) &&
                   (r.f.starts == 1) == !!(bits & wires::kStart),
               how);
            if (bits & wires::kNotes) {
                r.tp->wires.set(Wire::Sends, 4);
                r.seconds(0.5);
                r.key(Key::Stop);
                r.blocks(4);
                ok(r.f.hanging() == 0, how + ": switched off under a note, it still ends");
            }
        }
}

static void rates() {
    std::unique_ptr<Project> a(new Project);
    static bool high, outWas;
    static int risen;
    static std::vector<double> up;
    const auto pins = [](Rig& r) {
        high = outWas = false;
        risen = 0;
        up.clear();
        r.inst->setSyncPins([] { return high; },
                            [](bool p) {
                                if (p && !outWas) {
                                    ++risen;
                                    up.push_back(gNow);
                                }
                                outWas = p;
                            });
    };
    const auto even = [](double every) {
        int bad = 0;
        for (size_t i = 1; i < up.size(); ++i) bad += fabs(up[i] - up[i - 1] - every) > 2.1 * kBlock / kRate;
        return bad;
    };
    for (int in = 0; in <= kWires[(int)Wire::RateIn].top; ++in)
        for (const int out : {1, 4, 5})
            for (const double bpm : {60.0, 120.0, 200.0}) {
                makeSong(*a, "A SONG", 1, 110, 2);
                Rig r(*a);
                r.tp->wires.set(Wire::RateIn, in);
                r.tp->wires.set(Wire::RateOut, out);
                pins(r);
                r.key(Key::Play);
                r.seconds(0.2);
                const int rate = r.tp->wires.rateIn(), beats = 16;
                const double every = kRate * 60 / bpm / rate, from = (double)r.samples;
                for (int p = 0; p < beats * rate; ++p) {
                    while ((double)r.samples < from + p * every) {
                        high = false;
                        r.blocks(1);
                    }
                    const int wide = every > 1000 ? 7 : 3;
                    high = true;
                    r.blocks(wide);
                    high = false;
                }
                while ((double)r.samples < from + beats * rate * every - 4 * kBlock) r.blocks(1);
                const std::string how = " (" + std::string(wires::kRates[in]) + " in, " + wires::kRates[out] +
                    " out, " + std::to_string((int)bpm) + ")";
                ok(r.tp->gstep == beats * 4 - 1 && r.f.starts == 1,
                   "a beat of pulses is four steps" + how + ": step " + std::to_string(r.tp->gstep) + ", " +
                       std::to_string(r.f.starts) + " starts");
                int late = 0;
                for (size_t i = 0; i < r.f.notes.size(); ++i)
                    if (i > 8) late += fabs(r.f.notes[i].at - (from / kRate + i * 15 / bpm)) > 0.004;
                ok(late == 0 && r.f.notes.size() == (size_t)beats * 4,
                   "each where it belongs" + how + ": " + std::to_string(late) + " of " +
                       std::to_string(r.f.notes.size()) + " off");
                ok(abs(tempoHeard(*r.pj, *r.tp, 0) - (int)bpm) <= 2,
                   "the tempo is heard" + how + ": " + std::to_string(tempoHeard(*r.pj, *r.tp, 0)));
                ok(abs(r.f.ticks - beats * 24) <= 1 && off(r.f, 8, 8) == 0,
                   "the machine after it gets 24 ticks a beat" + how + ": " + std::to_string(r.f.ticks));
                ok(abs(risen - beats * r.tp->wires.rateOut()) <= 2,
                   "and the pulses out" + how + ": " + std::to_string(risen));
            }
    for (int out = 0; out <= kWires[(int)Wire::RateOut].top; ++out)
        for (const int bpm : {60, 240}) {
            makeSong(*a, "A SONG", 1, bpm, 0);
            Rig r(*a);
            r.tp->wires.set(Wire::RateOut, out);
            pins(r);
            r.key(Key::Play);
            r.seconds(4);
            const int rate = r.tp->wires.rateOut(), due = rate * bpm / 15;
            const std::string how = " (" + std::string(wires::kRates[out]) + ", " + std::to_string(bpm) + ")";
            ok(abs(risen - due) <= 1 && even(60.0 / bpm / rate) == 0,
               "leading, the pulses are even" + how + ": " + std::to_string(risen) + " for " + std::to_string(due) +
                   ", " + std::to_string(even(60.0 / bpm / rate)) + " off");
            r.key(Key::Stop);
            r.blocks(20);
            risen = 0;
            r.seconds(1);
            ok(risen == 0, "WITH PLAY: none while it is stopped" + how);
            r.tp->wires.set(Wire::PulsesOut, wires::Always);
            r.blocks(1);
            risen = 0;
            up.clear();
            r.seconds(4);
            ok(abs(risen - due) <= 1 && even(60.0 / bpm / rate) == 0,
               "ALWAYS: they go on" + how + ": " + std::to_string(risen));
            r.tp->wires.set(Wire::PulsesOut, wires::Never);
            r.blocks(20);
            risen = 0;
            r.key(Key::Play);
            r.seconds(1);
            ok(risen == 0 && r.tp->playing, "OFF: none at all" + how);
        }
    for (const bool always : {false, true}) {   // stopped beside a leader that ticks on
        makeSong(*a, "A SONG", 1, 120, 1);
        Rig r(*a);
        if (always) r.tp->wires.set(Wire::PulsesOut, wires::Always);
        pins(r);
        r.lead(120);
        r.seconds(4);
        ok(abs(risen - (always ? 16 : 0)) <= 1,
           std::string("a leader's clock while stopped: ") + (always ? "its pulses" : "no pulses") + ", " +
               std::to_string(risen));
    }
}

// MIDI OUT cabled into MIDI IN.
static void loopback() {
    std::unique_ptr<Project> a(new Project);
    static std::vector<std::pair<double, midi::Event>> wire;
    static int sent;
    for (const int who : {0, 1})
        for (const int thru : {0, 1})
            for (const int late : {2, 40, 200}) {   // ms on the way
                makeSong(*a, "A SONG", 1, 120, who);
                for (int g = 0; g < 4; ++g)
                    for (int l = 1; l < 6; ++l)
                        for (auto s : laneEd(*a, g, l).st) s.ov = 1;
                for (int l = 1; l < 6; ++l) a->sounds[l].midiCh = (uint8_t)(l + 1);
                Rig r(*a);
                r.tp->wires.set(Wire::Thru, thru);
                wire.clear();
                sent = 0;
                static double delay;
                delay = late / 1000.0;
                r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
                    gFollower->bytes(b, n, gNow);
                    ++sent;
                    static midi::Parser p;
                    for (int i = 0; i < n; ++i) {
                        midi::Event e;
                        if (p.feed(b[i], e)) wire.push_back({gNow + delay, e});
                    }
                    return true;
                });
                const auto run = [&](double s, bool cabled = true) {
                    for (int i = 0; i < (int)(s * kRate / kBlock); ++i) {
                        for (size_t k = 0; k < wire.size();)
                            if (wire[k].first <= gNow) {
                                if (cabled) r.in.push(wire[k].second);
                                wire.erase(wire.begin() + (long)k);
                            } else break;
                        r.blocks(1);
                    }
                };
                const std::string how = std::string(who ? " (FOLLOW" : " (IGNORE") + (thru ? ", THRU, " : ", ") +
                    std::to_string(late) + " ms)";
                r.key(Key::Play);
                run(4);
                ok(r.tp->midiLoops, "it is known" + how);
                Follower own;
                for (const Follower::Note& n : r.f.notes)
                    if (n.ch == 0) own.notes.push_back(n);
                ok(r.f.starts == 1 && r.f.stops == 0 && abs(r.f.ticks - 192) <= 2 && !r.tp->clockExt &&
                       off(own, 0, 0) == 0,
                   "Folly leads, and nothing goes round" + how + ": " + std::to_string(r.f.ticks) + " ticks, " +
                       std::to_string(r.f.starts) + " starts");
                ok(r.f.notes.size() <= 6 * 33 + 4,
                   "no note is sent again" + how + ": " + std::to_string(r.f.notes.size()));
                const int before = r.inst->activeVoices(8);
                r.send(midi::Type::NoteOn, 8, 60, 100);
                r.pj->sounds[8].midiCh = 9;
                run(0.05);
                ok(r.inst->activeVoices(8) > before, "a real key is heard" + how);
                r.send(midi::Type::NoteOff, 8, 60, 0);
                run(0.1);
                r.key(Key::Stop);
                run(1);
                const int n = sent;
                run(2);
                int left = 0;
                for (int s = 0; s < kSounds; ++s) left += r.inst->activeVoices(s);
                ok(left == 0,
                   "and no key is held that came back before it was sure" + how + ": " + std::to_string(left));
                ok(sent == n && !r.tp->playing && r.f.hanging() == 0,
                   "STOP, and the cable is silent" + how + ": " + std::to_string(sent - n));
                r.key(Key::Play);
                run(0.5);
                r.key(Key::Stop);
                r.key(Key::Play);
                r.key(Key::Stop);
                run(1);
                ok(!r.tp->playing && r.f.hanging() == 0, "PLAY and STOP in one breath: it stays stopped" + how);
                r.key(Key::Play);
                run(2, false);
                ok(!r.tp->midiLoops, "the cable out: forgotten" + how);
            }
    {
        makeSong(*a, "A SONG", 1, 120, 0);
        a->sounds[3].midiCh = 1;
        Rig r(*a);
        r.key(Key::Play);
        size_t seen = 0;
        for (int i = 0; i < 4000; ++i) {
            r.blocks(1);
            for (; seen < r.f.notes.size(); ++seen) {
                r.send(midi::Type::NoteOn, 0, r.f.notes[seen].note, 100);
                r.send(midi::Type::NoteOff, 0, r.f.notes[seen].note, 0);
            }
        }
        ok(!r.tp->midiLoops, "notes alone, with no clock between them, are another machine's");
    }
    {
        makeSong(*a, "A SONG", 1, 120, 1);
        Rig r(*a);
        r.lead(120);
        r.blocks(20);
        r.key(Key::Play);
        r.seconds(4);
        ok(!r.tp->midiLoops && r.tp->clockExt == 1 && off(r.f, 0, 0) == 0, "a leader's clock is not Folly's own");
    }
    for (const int follow : {0, 1})
        for (const int bpm : {90, 120, 126})
            for (const int what : {0, 1, 2}) {
                // no note goes out; a kick on the beats; steps, and SENDS lets none out
                makeSong(*a, "A SONG", what ? 1 : 0, 120, follow);
                if (what == 1)
                    for (int g = 0; g < 4; ++g) {
                        int k = 0;
                        for (auto s : laneEd(*a, g, 0).st) s.ov = k++ % 4 == 0;
                    }
                Rig r(*a);
                if (what == 2) r.tp->wires.set(Wire::Sends, 1);
                r.key(Key::Play);
                r.seconds(1);
                const int was = r.tp->startsIgnored;
                r.lead(bpm);
                r.send(midi::Type::Start);
                bool said = false;
                for (int i = 0; i < 40; ++i) {
                    r.seconds(0.1);
                    said |= r.tp->midiLoops != 0;
                }
                ok(!said && r.f.starts == 1 && !r.tp->clockExt && abs(r.f.ticks - 240) <= 2,
                   std::string("a stray clock under Folly's own run is no loop") +
                       (follow ? " (FOLLOW, " : " (IGNORE, ") + std::to_string(bpm) + ", " + std::to_string(what) +
                       "): " + std::to_string(r.f.ticks) + " ticks");
                ok(r.tp->startsIgnored == was + follow, "on FOLLOW a START that came second is told");
            }
    gLeader = 0;
}

static void thru() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 0, 120, 0);
    static std::vector<uint8_t> out;
    Rig r(*a);
    const auto listens = [&] {
        r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
            gFollower->bytes(b, n, gNow);
            out.insert(out.end(), b, b + n);
            return true;
        });
    };
    listens();
    r.send(midi::Type::NoteOn, 4, 60, 99);
    r.send(midi::Type::NoteOff, 4, 60, 0);
    r.blocks(4);
    ok(out.empty(), "off: nothing goes on");
    r.tp->wires.set(Wire::Thru, 1);
    r.send(midi::Type::NoteOn, 4, 60, 99);
    r.send(midi::Type::PitchBend, 4, 1, 65);
    r.send(midi::Type::ChannelPressure, 4, 33);
    r.send(midi::Type::ProgramChange, 4, 7);
    r.send(midi::Type::ControlChange, 4, 74, 5);
    r.blocks(4);
    const std::vector<uint8_t> want = {0x94, 60, 99, 0xE4, 1, 65, 0xD4, 33, 0xC4, 7, 0xB4, 74, 5};
    ok(out == want, "on: as it came, " + std::to_string(out.size()) + " bytes");
    for (const int ms : {32, 60, 125, 250, 500})
        for (const int soft : {0, 1}) {
            const size_t had = r.f.notes.size();
            for (int i = 0; i < 16; ++i) {
                r.send(midi::Type::NoteOn, 6, 62, soft ? 60 + i : 100);
                r.seconds(ms / 2000.0);
                r.send(midi::Type::NoteOff, 6, 62, 0);
                r.seconds(ms / 2000.0);
            }
            ok(r.f.notes.size() - had == 16 && !r.f.out[6][62],
               "sixteen of one key, " + std::to_string(ms) + " ms apart: " + std::to_string(r.f.notes.size() - had) +
                   " go on");
        }
    {
        const size_t had = r.f.notes.size();
        for (int i = 0; i < 40; ++i) {
            const uint8_t k = (uint8_t)(70 + i % 4);
            r.send(midi::Type::NoteOn, 6, k, 100);
            r.seconds(0.03);
            r.send(midi::Type::NoteOff, 6, k, 0);
            r.seconds(0.01);
        }
        for (int i = 0; i < 10; ++i) {
            for (uint8_t k = 80; k < 84; ++k) r.send(midi::Type::NoteOn, 6, k, 100);
            r.seconds(0.1);
            for (uint8_t k = 80; k < 84; ++k) r.send(midi::Type::NoteOff, 6, k, 0);
            r.seconds(0.1);
        }
        int held = 0;
        for (int k = 0; k < 128; ++k) held += r.f.out[6][k] != 0;
        ok(r.f.notes.size() - had == 80 && !held && !r.tp->midiLoops,
           "keys round and chords again: " + std::to_string(r.f.notes.size() - had) + " of 80 go on, " +
               std::to_string(held) + " hang");
    }
    r.tp->wires.set(Wire::Thru, 0);
    r.send(midi::Type::NoteOff, 4, 60, 0);
    r.blocks(4);
    ok(r.f.hanging() == 0, "switched off under a held key, the note still ends");
    r.tp->wires.set(Wire::Thru, 1);
    for (int n = 0; n < 100; ++n) {
        r.send(midi::Type::NoteOn, 4, n, 99);
        if (n % 32 == 31) r.blocks(2);
    }
    r.blocks(4);
    ok(r.f.hanging() == midi::kMaxNotesOut,
       "no more notes than there is room to end: " + std::to_string(r.f.hanging()));
    for (int n = 0; n < 100; ++n) {
        r.send(midi::Type::NoteOff, 4, n, 0);
        if (n % 32 == 31) r.blocks(2);
    }
    r.blocks(4);
    ok(r.f.hanging() == 0, "and all end: " + std::to_string(r.f.hanging()));
}

// The out ring must keep room for the ends of midi::kMaxNotesOut notes: THRU's and the lanes' count together.
static void thruAndLanes() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 0);
    a->sounds[1].midiCh = 1;   // a second lane on the same note and channel: a note struck again, which has one end
    a->sounds[1].out = a->sounds[0].out = {0, 61, PLAYS_BOTH, 0};
    for (int g = 0; g < 4; ++g)
        for (auto s : laneEd(*a, g, 1).st) s.ov = 1;
    Rig r(*a);
    r.tp->wires.set(Wire::Thru, 1);
    const auto holds = [&](midi::Type t, int from, int to) {
        for (int n = from; n < to; ++n) {
            r.send(t, 4, n, t == midi::Type::NoteOn ? 99 : 0);
            if (n % 32 == 31) r.blocks(2);
        }
        r.blocks(4);
    };
    const auto plays = [&] {   // the most notes out at once over two seconds, and how many the lanes sent
        const size_t had = r.f.notes.size();
        int most = 0;
        r.key(Key::Play);
        for (int i = 0; i < (int)(2 * kRate / kBlock); ++i) {
            r.blocks(1);
            most = std::max(most, r.f.hanging());
        }
        r.key(Key::Stop);
        r.seconds(0.5);   // the last note runs out
        return std::make_pair(most, (int)(r.f.notes.size() - had));
    };
    holds(midi::Type::NoteOn, 0, midi::kMaxNotesOut);
    ok(r.f.hanging() == midi::kMaxNotesOut, "(THRU holds all there is room to end)");
    const auto full = plays();
    ok(full.first == midi::kMaxNotesOut && !full.second,
       "the lanes start none beside them: " + std::to_string(full.first) + " out at once, " +
           std::to_string(full.second) + " sent");
    holds(midi::Type::NoteOff, 0, 1);
    const auto one = plays();
    ok(one.first == midi::kMaxNotesOut && one.second >= 32,
       "one key let go, both lanes' notes go out, the second as the first struck again: " + std::to_string(one.first) +
           " out at once, " + std::to_string(one.second) + " sent");
    ok(r.f.hanging() == midi::kMaxNotesOut - 1, "STOP ends the lanes' and no key");
    holds(midi::Type::NoteOff, 1, midi::kMaxNotesOut);
    ok(r.f.hanging() == 0, "and every key ends: " + std::to_string(r.f.hanging()));
}

// Pads on the drums' channel play their own lanes, and a key ends where it began.
static void keysOnScreen() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "KEYS", 0, 120, 0);
    for (auto s : laneEd(*a, 0, 0).st) s.ov = 0;
    for (int l = 0; l < cap::kLanes; ++l) a->sounds[l].midiCh = (uint8_t)(l < 7 ? l + 1 : 10);
    Rig r(*a);
    r.tp->wires.set(Wire::KeysPlay, 0);
    const auto lane = [&](int l) {
        r.key(Key::Lane);
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        r.blocks(4);
    };
    const auto rings = [&](int l) { return r.inst->activeVoices(l) > 0; };
    lane(2);
    ok(r.ui->part() == 2, "(lane 3 is on screen)");
    r.send(midi::Type::NoteOn, 0, 60, 100);
    r.blocks(20);
    ok(rings(2) && !rings(0), "channel 1 plays the lane on screen, not lane 1");
    lane(4);
    r.send(midi::Type::NoteOn, 6, 64, 100);
    r.blocks(20);
    ok(rings(4) && !rings(6), "and channel 7 the next one shown");
    r.send(midi::Type::NoteOn, 9, 36, 100);
    r.blocks(4);
    ok(rings(7), "a pad on channel 10 plays its drum");
    r.send(midi::Type::NoteOff, 0, 60, 0);
    r.send(midi::Type::NoteOff, 6, 64, 0);
    r.seconds(20);
    ok(!rings(2) && !rings(4), "each key let go ends the note it began");
    lane(7);
    r.send(midi::Type::NoteOn, 0, r.pj->sounds[7].midiNote + 5, 100);
    r.blocks(4);
    ok(rings(7), "a drum lane on screen is played as well");
}

static void lanesOut() {
    std::unique_ptr<Project> a(new Project);
    const auto on = [](const Rig& r, int ch) {
        int n = 0;
        for (const auto& k : r.f.notes) n += k.ch == ch - 1;
        return n;
    };
    makeSong(*a, "OUT", 3, 120, 0);
    for (const int to : {0, 7})
        for (const int as : {0, 50})
            for (int plays = 0; plays < kLanePlays; ++plays) {
                a->sounds[0].out = {(uint8_t)to, (uint8_t)as, (uint8_t)plays, 0};
                Rig r(*a);
                r.key(Key::Play);
                bool here = false;
                for (int i = 0; i < 40; ++i) {
                    r.seconds(0.05);
                    here |= r.inst->activeVoices(0) > 0;
                }
                const std::string how =
                    " (to " + std::to_string(to) + ", as " + std::to_string(as) + ", " + std::to_string(plays) + ")";
                const int out = on(r, to ? to : 3);
                ok(here == (plays != PLAYS_OUT), "it sounds here" + how);
                ok(plays == PLAYS_HERE ? r.f.notes.empty() : abs(out - 16) <= 1 && (int)r.f.notes.size() == out,
                   "and goes out on its channel" + how + ": " + std::to_string(out) + " of " +
                       std::to_string(r.f.notes.size()));
                bool right = true;
                for (const auto& n : r.f.notes) right &= !as || n.note == as - 1;
                ok(right, "as its note" + how);
                r.key(Key::Stop);
                r.seconds(0.2);
                ok(r.f.hanging() == 0, "and each has its end" + how);
                ok(r.f.patches.empty(), "LEAVE tells no patch" + how);
            }
    {
        makeSong(*a, "KEYS OUT", 3, 120, 0);
        for (auto s : laneEd(*a, 0, 0).st) s.ov = 0;
        a->sounds[0].out = {7, 0, PLAYS_OUT, 0};
        Rig r(*a);
        r.ui->layerDown(0);
        r.blocks(4);
        const std::string said = r.ui->toast() ? r.ui->toast() : "";
        r.ui->layerUp(0);
        r.seconds(2);
        ok(r.f.notes.size() == 1 && r.f.hanging() == 0, "its lane key plays the machine, and lets it go");
        ok(said == "LANE 1: OUT ONLY", "its lane key says why it is silent here");
        r.f.notes.clear();
        r.send(midi::Type::NoteOn, 2, 64, 90);
        r.blocks(20);
        ok(r.inst->activeVoices(0) == 0 && r.f.notes.size() == 1 && on(r, 7) == 1 && r.f.notes[0].note == 64,
           "a key goes on to the lane's machine");
        r.send(midi::Type::ControlChange, 2, 64, 127);
        r.send(midi::Type::NoteOff, 2, 64, 0);
        r.blocks(20);
        ok(r.f.hanging() == 1, "the pedal holds it there too");
        r.send(midi::Type::ControlChange, 2, 64, 0);
        r.blocks(20);
        ok(r.f.hanging() == 0, "and lets it go");
        r.tp->wires.set(Wire::Thru, 1);
        r.pj->sounds[0].out.ch = 3;
        r.f.notes.clear();
        r.send(midi::Type::NoteOn, 2, 65, 90);
        r.blocks(20);
        r.send(midi::Type::NoteOff, 2, 65, 0);
        r.blocks(20);
        ok(r.f.notes.size() == 1 && r.f.hanging() == 0, "with THRU on the same channel it goes once");
    }
    {
        makeSong(*a, "PATCH", 3, 120, 0);
        a->sounds[0].out.patch = 12;
        a->sounds[4].midiCh = 3;
        a->sounds[4].out.patch = 99;   // another on that channel: the first lane's is told
        a->sounds[5].midiCh = 9;
        a->sounds[5].out.patch = 128;
        Rig r(*a);
        r.seconds(0.2);
        const std::vector<std::pair<int, int>> both = {{2, 11}, {8, 127}};
        auto told = r.f.patches;
        std::sort(told.begin(), told.end());
        ok(told == both, "each machine is told its patch, once: " + std::to_string(told.size()));
        midi::Event e;
        while (r.control.pop(e)) {}
        r.seconds(1);
        r.send(midi::Type::ProgramChange, 2, 11);
        r.blocks(1);
        ok(!r.control.pop(e), "its own patch, back by a slow way, is no song change");
        r.send(midi::Type::ProgramChange, 2, 5);
        r.blocks(1);
        ok(r.control.pop(e) && e.data1 == 5, "another machine's is");
        r.pj->sounds[0].out.patch = 0;
        r.pj->sounds[4].out.patch = 0;
        r.blocks(12);
        r.send(midi::Type::ProgramChange, 2, 11);
        r.blocks(1);
        ok(r.control.pop(e) && e.data1 == 11, "and that one too, once no lane has it");
        r.pj->sounds[0].out.patch = 12;
        r.pj->sounds[4].out.patch = 99;
        r.f.patches.clear();
        r.key(Key::Play);
        r.seconds(1);
        ok(r.f.patches.empty(), "none while it plays");
        r.pj->sounds[0].out.patch = 13;
        r.blocks(12);
        ok(r.f.patches.size() == 1 && r.f.patches[0].second == 12, "a turn is told at once");
        r.f.patches.clear();
        r.key(Key::Stop);
        r.seconds(0.2);
        r.key(Key::Stop);
        r.key(Key::Play);
        r.seconds(0.2);
        r.key(Key::Stop);
        r.seconds(0.2);
        ok(r.f.patches.empty(), "STOP and PLAY tell none: what the player turned on the synth stays");
        r.pj->sounds[0].out.patch = 14;
        r.blocks(12);
        r.pj->sounds[0].out.patch = 13;
        r.blocks(12);
        ok(r.f.patches.size() == 2 && r.f.patches[1].second == 12, "away and back tells one switched on late");
        r.f.patches.clear();
        r.tp->wires.set(Wire::Sends, 1);
        r.pj->sounds[0].out.patch = 20;
        r.seconds(0.2);
        ok(r.f.patches.empty(), "CLOCK+START sends none");
    }
}

// board/SessionParts.h Cables, as the runner plays it.
static void cableRun() {
    enum Cables { None, Both, Losing, NoSync };
    static bool cabled;
    static int out, in, errors, lose;
    static std::vector<std::pair<double, midi::Event>> wire;
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 0);
    for (const Cables how : {Both, None, Losing, NoSync}) {
        Rig r(*a);
        r.tp->wires.reset();
        wire.clear();
        out = in = errors = 0;
        cabled = how != None;
        lose = how == Losing ? 900 : 0;   // the message that never comes: in the first part
        r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
            static midi::Parser p;
            out += n;
            if (lose && !--lose) return true;
            for (int i = 0; i < n; ++i) {
                midi::Event e;
                if (p.feed(b[i], e) && cabled) wire.push_back({gNow + 0.002, e});
            }
            if (cabled) in += n;
            return true;
        });
        static bool pin;
        pin = false;
        if (how == Both || how == Losing) r.inst->setSyncPins([] { return pin; }, [](bool pulse) { pin = pulse; });
        else r.inst->setSyncPins([] { return false; }, [](bool) {});
        board::PartTour t(board::PartTour::Cables);
        board::CableCount c;
        const auto bytes = [&] { return board::CableCount::Bytes{(uint32_t)in, (uint32_t)out, (uint32_t)errors}; };
        std::vector<std::string> lines;
        r.key(Key::Play);
        for (int i = 0; i < 400000 && !t.done(); ++i) {
            while (!wire.empty() && wire[0].first <= gNow) {
                r.in.push(wire[0].second);
                wire.erase(wire.begin());
            }
            r.blocks(1);
            if (i % 8) continue;   // a pass of the main loop: 6 ms
            c.look(*r.pj, *r.tp);
            const bool over = t.step(*r.ui, *r.pj, *r.tp, r.sv.now);
            if (over) {
                char s[700];
                c.line(s, sizeof s, *r.tp, bytes());
                lines.push_back(s);
                printf("%s: %s", t.name(), s);
            }
            if (over && t.at() == 2) ok(r.ui->place() == Place::Wires, "the last part is on CABLES");
            if (t.started()) c.begin(*r.tp, bytes());
        }
        ok(lines.size() == 3 && r.tp->playing, "three parts, and it still plays");
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto says = [&](const char* w) {
                ok(lines[i].find(w) != std::string::npos, std::string(w) + " in " + lines[i]);
            };
            says(how == None ? "midi=NONE" : how == Losing && i == 0 ? "midi=FAIL" : "midi=PASS");
            says(how == None || how == NoSync ? "sync=NONE" : "sync=PASS");
            says(i ? "rate=24" : "rate=2 ");
            if (how == Both) says(i ? "loop_found=0" : "loop_found=1");
            if (how == Both && i) says("notes_back=0");
        }
    }
}

// Unplugged: a still pin passes; mains hum, one spike, or a run that doesn't listen can't.
static void unpluggedRun() {
    enum Pin { Still, Hum, Spike, Deaf };
    static Pin how;
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "A SONG", 1, 120, 0);
    for (const Pin h : {Still, Hum, Spike, Deaf}) {
        how = h;
        Rig r(*a);
        static double from;
        r.inst->setSyncPins(
            [] {
                const double t = gNow - from;
                return how == Hum ? fmod(t, 0.02) < 0.01 : how == Spike && t > 30 && t < 30.002;
            },
            nullptr);
        board::PartTour t(board::PartTour::Unplugged);
        board::CableCount c;
        std::string line;
        int lines = 0;
        r.key(Key::Play);
        r.seconds(1);   // the run opens on a song that plays
        from = gNow;
        for (int i = 0; i < 100000 && !t.done(); ++i) {
            r.blocks(1);
            if (i % 8) continue;
            c.look(*r.pj, *r.tp);
            if (t.step(*r.ui, *r.pj, *r.tp, r.sv.now)) {
                char s[200];
                c.emptyLine(s, sizeof s, *r.tp);
                line = s;
                ++lines;
                printf("%s: %s", t.name(), s);
            }
            if (t.started()) c.begin(*r.tp, {});
            if (how == Deaf && t.at() == 0) r.tp->wires.set(Wire::PulsesIn, 0);
        }
        const auto says = [&](const char* w) { ok(line.find(w) != std::string::npos, std::string(w) + " in " + line); };
        ok(lines == 1, "one part");
        says(h == Still ? "sync=PASS" : h == Deaf ? "sync=NONE" : "sync=FAIL");
        if (h == Still) says("listens=1 pulses_in=0 started=0 steps=0");
        if (h == Hum) says("started=1");
    }
}

// The MIDI pages under a slip of a knob, a cable pulled or a key held at the wrong moment.
static void iterated() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "ITERATED", 0, 120, 0);
    a->sounds[0].midiCh = 1;
    a->sounds[0].role = (uint8_t)Role::Kick;
    Rig r(*a);
    const auto open = [&](int faces) {
        r.ui->keyDown(Key::Shift);
        r.key(Key::File);
        r.ui->keyUp(Key::Shift);
        for (int i = 0; i < faces; ++i) r.key(Key::Right);
    };
    open(1);
    r.ui->turn(0, 1);
    r.blocks(2);
    ok(r.pj->sounds[0].out.ch == 2,
       "SENDS TO goes on from the channel it shows: " + std::to_string(r.pj->sounds[0].out.ch));
    r.ui->turn(0, -2);
    r.blocks(2);
    ok(r.pj->sounds[0].out.ch == 0, "and back to SAME");
    r.ui->turn(2, 1);
    r.blocks(2);
    ok(r.pj->sounds[0].out.note == 37,
       "AS NOTE begins at the kick's note: " + std::to_string(r.pj->sounds[0].out.note - 1));
    r.key(Key::Left);
    const Wires fresh;
    const int undos = r.ui->undoing().undos();
    r.tp->wires.reset();
    r.ui->turn(0, 1);
    r.blocks(2);
    ok(r.tp->wires.get(Wire::ClockIn) == 1, "(the knob is CLOCK IN)");
    r.key(Key::SongK);
    ok(r.tp->wires == fresh && r.ui->undoing().undos() == undos,
       "UNDO on CABLES takes the turn back, and leaves the song alone");
    r.tp->wires.set(Wire::Thru, 1);
    r.tp->wires.set(Wire::RateOut, 4);
    r.marked(Key::Clear);
    r.seconds(0.6);
    ok(r.tp->wires.get(Wire::Thru) == 1, "CLEAR asks first");
    r.marked(Key::Clear);
    r.blocks(2);
    ok(r.tp->wires == fresh, "and pressed again has every socket as new");
    r.key(Key::SongK);
    ok(r.tp->wires.get(Wire::Thru) == 1 && r.tp->wires.get(Wire::RateOut) == 4, "UNDO brings them back");
    // stopped, on CABLES: is that cable in?
    r.f.notes.clear();
    r.ui->layerDown(0);
    r.blocks(4);
    r.ui->layerUp(0);
    r.blocks(4);
    ok(!r.f.notes.empty(), "a lane key there sends its note");
    // TAUGHT: the row's own knob
    r.key(Key::Right);
    r.key(Key::Right);
    KnobRef k;
    k.kind = KnobRef::Master;
    const_cast<LearnedList&>(r.ui->controllers()).learn(74, 0, k);
    r.pj->master = 40;
    r.ui->turn(5, 3);
    r.blocks(2);
    const int up = r.pj->master;
    ok(up > 40, "the knob beside ROW is the row's: " + std::to_string(up));
    r.ui->turn(5, -3);
    r.blocks(2);
    ok(r.pj->master < up, "both ways");
    r.marked(Key::Clear);
    r.seconds(0.6);
    r.marked(Key::Clear);
    r.blocks(2);
    ok(r.ui->controllers().count() == 0, "CLEAR twice forgets the row");
    r.key(Key::SongK);
    ok(r.ui->controllers().count() == 1 && r.ui->controllers().at(0).cc == 74, "and UNDO has it back");
    LearnedList& list = const_cast<LearnedList&>(r.ui->controllers());
    const auto again = [&](Key x) {
        r.ui->keyDown(Key::Shift);
        r.key(x);
        r.ui->keyUp(Key::Shift);
    };
    again(Key::SongK);
    ok(list.count() == 0, "REDO forgets it again, not the song's own");
    r.key(Key::SongK);
    ok(list.count() == 1, "and UNDO has it back again");
    KnobRef thin;
    thin.kind = KnobRef::Thin;
    list.learn(75, 0, thin);
    r.seconds(3);
    r.ui->turn(4, -1);
    r.seconds(3);
    r.ui->turn(5, 1);
    r.seconds(0.3);
    r.send(midi::Type::ControlChange, 0, 75, 40);
    r.blocks(4);
    ok(r.ui->taughtRow() == 0, "the row's knob holds its row while another controller moves");
    r.seconds(2.1);
    r.send(midi::Type::ControlChange, 0, 75, 44);
    r.blocks(4);
    ok(r.ui->taughtRow() == 1, "for two seconds");
    r.ui->turn(4, -1);
    r.marked(Key::Clear);
    r.seconds(0.6);
    r.marked(Key::Clear);
    r.blocks(2);
    r.key(Key::SongK);
    ok(list.at(0).cc == 74 && r.ui->taughtRow() == 0, "UNDO puts a row back in its place, and shows it");
    // where a World's knob's controller would stand must give the setting the knob is in, and a click is the next one
    int off = 0;
    for (int w = 1; w <= worlds::places(); ++w)
        for (int k = 0; k < worlds::kKnobs; ++k)
            for (int v = 0; v <= kCcTop; ++v) {
                uint8_t knobs[cap::kWorldKnobs] = {};
                memcpy(knobs, worlds::atPlace(w)->preset[0].knobs, worlds::kKnobs);
                knobs[k] = (uint8_t)v;
                LearnedSpot s;
                s.at = knobs + k;
                s.wide = 1;
                s.hi = kCcTop;
                s.world = worlds::atPlace(w);
                s.knob = k;
                const int stop = worlds::stopOf(*s.world, knobs, k).at;
                knobs[k] = (uint8_t)ccValue(s, ccOf(s, v));
                off += worlds::stopOf(*s.world, knobs, k).at != stop;
            }
    ok(!off, "a World's knob, wherever its value lies, keeps its setting: " + std::to_string(off) + " did not");
    r.key(Key::Left);
    r.ui->turn(2, 5);
    r.blocks(2);
    ok(r.pj->sounds[0].out.note > 0, "(AS NOTE is turned)");
    r.ui->keyDown(Key::Clear);
    r.ui->turn(2, -1);
    r.ui->keyUp(Key::Clear);
    r.blocks(2);
    ok(r.pj->sounds[0].out.note == 0, "the small ring held and AS NOTE turned: AS PLAYED");
    // PATCH, and PLAY at once
    r.f.notes.clear();
    r.f.patches.clear();
    r.ui->turn(3, 7);
    r.blocks(1);
    ok(r.f.patches.empty(), "(PATCH waits for the hand)");
    r.key(Key::Play);
    r.seconds(0.2);
    ok(r.f.patches.size() == 1 && r.f.patchedAt == 0 && !r.f.notes.empty(),
       "PLAY sends a PATCH that waits, before the bar's first note");
    r.key(Key::Play);
    r.key(Key::Left);
    r.ui->turn(0, -9);
    r.seconds(1.1);
    const Wires low = r.tp->wires;
    const int before = r.ui->undoing().undos();
    r.ui->turn(0, 1);
    r.seconds(1.1);
    const Wires one = r.tp->wires;
    r.ui->turn(1, -9);
    r.seconds(1.1);
    const Wires two = r.tp->wires;
    r.ui->turn(1, -1);
    r.blocks(2);
    r.key(Key::SongK);
    ok(r.tp->wires == (two == one ? low : one) && r.ui->undoing().undos() == before,
       "a knob at its end leaves nothing for UNDO");
    again(Key::SongK);
    ok(r.tp->wires == two, "REDO turns the socket again");
    r.key(Key::SongK);
    const Wires undone = r.tp->wires;
    r.key(Key::Right);
    r.key(Key::Right);
    r.seconds(0.6);
    r.marked(Key::Clear);
    r.seconds(0.6);
    r.marked(Key::Clear);
    r.blocks(2);
    ok(list.count() == 1, "(a row is forgotten)");
    r.key(Key::Left);
    r.key(Key::Left);
    again(Key::SongK);
    ok(r.tp->wires == undone, "a forget since then ends the socket's REDO");
}

static void attacked() {
    std::unique_ptr<Project> a(new Project);
    makeSong(*a, "ATTACKED", 0, 120, 0);
    a->sounds[1].midiCh = 2;
    {
        for (const double bpm : {96.0, 120.0}) {
            Rig r(*a);
            r.key(Key::Play);
            r.lead(bpm);
            r.seconds(1);
            const uint32_t from = r.tp->ticksIn & 255;
            r.seconds(2);
            const int came = (int)(((r.tp->ticksIn & 255) - from) & 255), due = (int)(bpm * 24 / 60 * 2 + 0.5);
            ok(abs(came - due) <= 1,
               "a clock at " + std::to_string((int)bpm) + " is counted whole while Folly sends its own: " +
                   std::to_string(came) + " of " + std::to_string(due));
        }
    }
    {
        Rig r(*a);
        r.tp->wires.set(Wire::ClockIn, 1);
        r.lead(100);
        r.seconds(1);
        r.send(midi::Type::Start);
        r.seconds(2);
        ok(r.tp->playing && r.tp->clockExt == 1, "(it leads)");
        r.tp->wires.set(Wire::ClockIn, 0);
        r.seconds(1);
        ok(r.tp->clockExt == 1, "CLOCK IN on IGNORE: who leads goes on leading until STOP");
        r.send(midi::Type::Stop);
        r.seconds(0.2);
        ok(!r.tp->playing, "and its STOP stops Folly");
        r.send(midi::Type::Start);
        r.seconds(0.5);
        ok(!r.tp->playing, "after it, its START does nothing");
        r.tp->wires.set(Wire::ClockIn, 1);
        r.send(midi::Type::Start);
        r.seconds(1);
        r.lead(0);
        r.seconds(1);
        r.tp->wires.set(Wire::ClockIn, 0);
        r.seconds(0.5);
        const int at = r.tp->gstep;
        r.seconds(1);
        ok(r.tp->clockExt == 0 && r.tp->gstep > at + 5, "a leader that is silent is let go at once");
    }
    for (const int to : {0, 2}) {
        static bool high;
        std::unique_ptr<Project> led(new Project);
        makeSong(*led, "PULSED", 1, 110, 2);
        Rig r(*led);
        r.inst->setSyncPins([] { return high; }, nullptr);
        const auto go = [&](int pulses) {
            for (int p = 0; p < pulses; ++p) {
                high = true;
                r.seconds(0.01);
                high = false;
                r.seconds(0.24);
            }
        };
        r.key(Key::Play);
        go(80);
        r.tp->wires.set(Wire::RateIn, to);
        go(8);
        const int had = r.f.ticks, due = 8 * 24 / r.tp->wires.rateIn();
        go(8);
        ok(abs(r.f.ticks - had - due) <= due / 6 + 1,
           std::string("RATE IN to ") + wires::kRates[to] + ": the clock out goes at the new rate at once, " +
               std::to_string(r.f.ticks - had) + " ticks for " + std::to_string(due));
    }
    gLeader = 0;
    {
        Rig r(*a);
        r.tp->wires.set(Wire::KeysPlay, 0);
        r.tp->wires.set(Wire::Thru, 1);
        r.send(midi::Type::NoteOn, 4, 64, 100);
        r.send(midi::Type::ControlChange, 4, 64, 127);
        r.send(midi::Type::PitchBend, 4, 0, 90);
        r.blocks(20);
        ok(r.f.out[4][64] && r.f.pedal[4] && r.inst->activeVoices(r.ui->part()) > 0,
           "(it sounds here and on the next machine)");
        r.key(Key::Stop);
        r.seconds(20);
        ok(!r.f.out[4][64] && !r.f.pedal[4], "STOP ends it on the machine THRU goes to, its pedal too");
        ok(r.inst->activeVoices(r.ui->part()) == 0, "and here");
    }
    {
        a->sounds[1].out.plays = PLAYS_OUT;
        Rig r(*a);
        r.tp->wires.set(Wire::KeysPlay, 1);
        for (int i = 0; i < 80; ++i) {
            r.send(midi::Type::NoteOn, a->sounds[1].midiCh - 1, 40 + i % 24, 100);
            r.blocks(4);
            r.inst->stopAllSound();
            r.blocks(12);
            r.send(midi::Type::NoteOff, a->sounds[1].midiCh - 1, 40 + i % 24, 0);
            r.blocks(4);
        }
        const size_t had = r.f.notes.size();
        r.send(midi::Type::NoteOn, a->sounds[1].midiCh - 1, 71, 100);
        r.blocks(8);
        ok(r.f.notes.size() == had + 1, "after eighty keys held while a load stopped the sound, a note still goes out");
        a->sounds[1].out.plays = 0;
    }
    {
        Rig r(*a);
        r.pj->sounds[0].out.patch = 5;
        r.ui->keyDown(Key::Shift);
        r.key(Key::File);
        r.ui->keyUp(Key::Shift);
        r.key(Key::Right);
        r.seconds(0.5);
        r.f.patches.clear();
        // from the channel it shows
        for (int i = 0; i < 12 && r.pj->sounds[0].out.ch != 12; ++i) {
            r.ui->turn(0, 1);
            r.blocks(20);
        }
        ok(r.pj->sounds[0].out.ch == 12, "(the knob is SENDS TO)");
        ok(r.f.patches.empty(),
           "a channel the knob passes hears no program change: " + std::to_string(r.f.patches.size()));
        r.seconds(0.5);
        ok(r.f.patches.size() == 1 && r.f.patches[0] == std::pair<int, int>{11, 4}, "the one it rests on does");
    }
    {
        Rig r(*a);
        r.key(Key::Play);
        r.seconds(1);
        const int stops = r.f.stops, starts = r.f.starts;
        r.tp->wires.set(Wire::Sends, 3);
        r.seconds(0.2);
        ok(r.f.stops == stops + 1 && !r.f.running, "SENDS to NOTES stops the machine after this one");
        r.tp->wires.set(Wire::Sends, 0);
        r.seconds(2.5);
        ok(r.f.starts == starts + 1 && r.f.running, "and back at ALL it starts again");
        ok((r.f.ticks - 1) / 6 % 16 == r.tp->gstep % 16,
           "on a bar: it is on step " + std::to_string((r.f.ticks - 1) / 6 % 16) + ", Folly on " +
               std::to_string(r.tp->gstep % 16));
    }
    {
        a->sounds[1].out.plays = PLAYS_OUT;
        a->sounds[1].out.ch = 12;
        Rig r(*a);
        static std::vector<uint8_t> out;
        out.clear();
        r.inst->setClockMs([]() -> uint32_t { return 1000 + (uint32_t)(gNow * 1000); });
        r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
            if (b[0] < 0xF0) out.insert(out.end(), b, b + n);
            return true;
        });
        const int ch = a->sounds[1].midiCh - 1;
        r.send(midi::Type::NoteOn, ch, 60, 99);
        r.send(midi::Type::PitchBend, ch, 1, 70);
        r.send(midi::Type::ControlChange, ch, 1, 33);
        r.send(midi::Type::ChannelPressure, ch, 20);
        r.blocks(2);
        ok(out.size() == 11 && out[3] == 0xEB && out[5] == 70 && out[6] == 0xBB && out[8] == 33 && out[9] == 0xDB &&
               out[10] == 20,
           "its bend, wheel and pressure go on with it: " + std::to_string(out.size()) + " bytes");
        ok(r.tp->hitAtMs[1] >= 1000, "and the lane lights");
        r.send(midi::Type::ControlChange, ch, 64, 127);
        out.clear();
        for (int i = 0; i < 40; ++i) {
            r.send(midi::Type::NoteOn, ch, 30 + i, 99);
            r.blocks(1);
            r.send(midi::Type::NoteOff, ch, 30 + i, 0);
            r.blocks(1);
        }
        int on = 0;
        for (size_t i = 0; i + 2 < out.size(); i += 3) on += out[i] >> 4 == 9;
        ok(on == 40, "with the pedal down every key still sounds: " + std::to_string(on) + " of 40");
        a->sounds[1].out = LaneOut{};
    }
    {
        Rig r(*a);
        r.sv.cardFault = Toast::NoCard;
        r.ui->readControllers();
        r.key(Key::Lane);
        r.ui->keyDown(Key::Info);
        r.ui->turn(5, 1);
        r.ui->midiIn({midi::Type::ControlChange, 2, 74, 9});
        r.ui->keyUp(Key::Info);
        r.sv.controllers =
            "\xEF\xBB\xBF"
            "11 1 T 0 0 0\n7 1 M 0 0 0\n";   // the byte order mark some editors put first
        r.sv.cardFault = Toast::None;
        r.ui->cardNews(Toast::None);
        r.blocks(8);
        ok(r.ui->controllers().count() == 3,
           "the card's two controllers and the new one: " + std::to_string(r.ui->controllers().count()));
        ok(std::count(r.sv.controllers.begin(), r.sv.controllers.end(), '\n') == 3, "and the card has all three");
    }
    // no loop, though it looks like one
    a->sounds[1].out.plays = PLAYS_OUT;
    for (const int ch : {0, 12})
        for (const double gap : {0.06, 0.125, 0.25, 0.5}) {
            a->sounds[1].out.ch = (uint8_t)ch;
            Rig r(*a);
            for (int i = 0; i < 16; ++i) {
                r.send(midi::Type::NoteOn, 1, 60, 100);
                r.seconds(gap / 2);
                r.send(midi::Type::NoteOff, 1, 60, 0);
                r.seconds(gap / 2);
            }
            ok(r.f.notes.size() == 16 && !r.f.hanging() && !r.tp->midiLoops,
               "one key sixteen times, " + std::to_string(gap) + " s apart: " + std::to_string(r.f.notes.size()) +
                   " go on");
        }
    for (const double apart : {0.25, 0.33}) {
        a->sounds[1].out.ch = 0;
        Rig r(*a);
        for (int i = 0; i < 8; ++i) {
            for (int k = 0; k < 10; ++k) r.send(midi::Type::NoteOn, 1, 50 + k, 100);
            r.seconds(apart / 2);
            if (i == 4) r.key(Key::Stop);
            for (int k = 0; k < 10; ++k) r.send(midi::Type::NoteOff, 1, 50 + k, 0);
            r.seconds(apart / 2);
        }
        ok(r.f.notes.size() == 80 && !r.f.hanging() && !r.tp->midiLoops,
           "ten keys eight times, " + std::to_string(apart) + " s apart: " + std::to_string(r.f.notes.size()) +
               " go on");
    }
    {
        a->sounds[1].out.ch = 0;
        static Rig* rig;
        static int outs;
        Rig r(*a);
        rig = &r;
        outs = 0;
        r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
            for (; n >= 3; b += 3, n -= 3) {
                outs += b[0] >> 4 == 9;
                rig->in.push(
                    {b[0] >> 4 == 9 ? midi::Type::NoteOn : midi::Type::NoteOff, (uint8_t)(b[0] & 15), b[1], b[2]});
            }
            return true;
        });
        for (int i = 0; i < 4; ++i) {
            r.send(midi::Type::NoteOn, 1, 60 + i, 100);
            r.seconds(0.2);
            r.send(midi::Type::NoteOff, 1, 60 + i, 0);
            r.seconds(0.2);
        }
        ok(outs == 4, "with OUT cabled into IN a key goes out once: " + std::to_string(outs) + " for 4");
    }
    a->sounds[1].out.plays = 0;
    {   // the pedal THRU passed on is still owed: the next STOP must send its end
        static bool full;
        full = false;
        Rig r(*a);
        r.tp->wires.set(Wire::Thru, 1);
        r.inst->setMidi(&r.in, [](const uint8_t* b, int n) {
            if (full) return false;
            gFollower->bytes(b, n, gNow);
            return true;
        });
        r.send(midi::Type::ControlChange, 4, 64, 127);
        r.blocks(4);
        full = true;
        r.key(Key::Stop);
        r.blocks(4);
        ok(r.f.pedal[4], "(a full socket: the pedal is still down there)");
        full = false;
        r.key(Key::Stop);
        r.blocks(4);
        ok(!r.f.pedal[4], "STOP again lets it up");
    }
    {   // a fader of 14 bits, and what NRPN sends
        for (const bool fineFirst : {true, false}) {
            Rig r(*a);
            r.key(Key::Lane);
            r.ui->keyDown(Key::Info);
            r.ui->turn(5, 1);
            r.ui->keyUp(Key::Info);
            r.blocks(2);
            r.ui->midiIn({midi::Type::ControlChange, 2, 99, 1});
            for (int i = 0; i < 2; ++i)
                r.ui->midiIn({midi::Type::ControlChange, 2, (uint8_t)((i == 0) == fineFirst ? 52 : 20), 90});
            ok(r.ui->controllers().count() == 1 && r.ui->controllers().at(0).cc == 20,
               std::string("a 14-bit fader is learned by its coarse half, ") + (fineFirst ? "fine" : "coarse") +
                   " first");
            r.ui->midiIn({midi::Type::ControlChange, 2, 20, 91});
            r.ui->midiIn({midi::Type::ControlChange, 2, 52, 91});
            ok(!r.ui->toast() || !strstr(r.ui->toast(), "INTO"), "and throws no lane");
        }
        Rig r(*a);   // a box whose knobs are 32 apart
        r.key(Key::Lane);
        r.ui->keyDown(Key::Info);
        r.ui->turn(5, 1);
        r.ui->keyUp(Key::Info);
        r.blocks(2);
        r.ui->midiIn({midi::Type::ControlChange, 2, 52, 90});
        r.seconds(0.5);
        r.ui->midiIn({midi::Type::ControlChange, 2, 52, 91});
        r.ui->midiIn({midi::Type::ControlChange, 2, 20, 91});
        ok(r.ui->controllers().count() == 1 && r.ui->controllers().at(0).cc == 52,
           "a knob on CC 52 keeps it when CC 20 moves with it");
    }
}

int main() {
    projectFileInit();
    midiExportInit();
    leading();
    following();
    songFollows();
    chain();
    syncRestarts();
    syncGaps();
    pickedInSilence();
    cablePulled();
    keyboard();
    recorded();
    takeWithoutEnd();
    loadOrders();
    worldHears();
    whoLeads();
    whatGoesOut();
    rates();
    loopback();
    thru();
    thruAndLanes();
    keysOnScreen();
    lanesOut();
    cableRun();
    unpluggedRun();
    attacked();
    iterated();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
