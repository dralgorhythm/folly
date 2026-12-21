#pragma once
// The headless play-through (architecture-contracts.md section 4b): a run is a function of (project, seed, script), and what it pins is the hit list in
// ticks, (tick, lane, vel, rank), and the screen's hash at named points. The same file is compiled for the host (play_test, play_race_test) and for
// WebAssembly (play_run under Node, web/test/play.mjs), so the two targets are held to one golden: tests/play/golden/<script>.hits.
//
// A script (tests/play/scripts/*.play) is text, one record a line, `#` to the end of a line is a comment:
//   project N                 factory project N (app/FactoryProjects.cpp; 0 is DEMO). Default 0
//   project NAME              a project by name: a row of kProjects below (a demo that is not on the factory list)
//   seed N                    the run's seed: HostServices' dice. Default 1
//   bars N                    the run ends with bar N (after the pre-roll, bar 0). Default 8
//   BAR.BEAT.TICK key NAME down|up|tap      a panel key (kKeyNames below; tap = down and up in the same block)
//   BAR.BEAT.TICK lane N down|up|tap        a layer (lane) key, 1..kLanes as the panel prints it
//   BAR.BEAT.TICK turn ENC DELTA            encoder ENC (0-based) by DELTA detents
//   BAR.BEAT.TICK shot NAME                 the screen's hash at that point (after the main loop's work of that block)
// BAR and BEAT count from 1, TICK from 0 (cap::kTicksPerStep a 16th, so 96 a beat), all at the project's tempo from boot, unswung. Bar 0 is the
// pre-roll: the run boots at 0.1.0, so set-up goes in bar 0 and PLAY at 1.1.0 makes the script's bar 1 the music's. The run ends with bar `bars`. A time becomes
// an audio block (I2S_BLOCK_SIZE frames) with integer maths, counted from the last PLAY (so a bar line lands with that bar's step), and every
// target puts every event in the same block. Events apply at the start of their
// block, in file order, before the audio of that block: the board's key interrupt (S07) stamps the same record.
//
// A hit's tick is the sequencer's own (NoteStart::tick, from the tick clock, S05): unswung musical time since PLAY, so an arpeggio's notes fall
// on their sub-steps; a strum's notes share their step's tick (the spread is in ms). Sample positions are never compared across targets (C1 rule 1).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#include "HostServices.h"
#include "WorldProjects.h"
#include "core/Capacity.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Transport.h"
#include "app/Ui.h"
#include "gfx/Canvas.h"
#include "gfx/Screen.h"

namespace play {

constexpr int kTicksPerStep = cap::kTicksPerStep;   // the hit list's unit
constexpr int kTicksPerBeat = kTicksPerStep * 4;
constexpr int kTicksPerBar = kTicksPerBeat * 4;
constexpr int kBlock = 32;                 // the board's audio block, I2S_BLOCK_SIZE (Global.h, which needs the board's headers)
constexpr uint32_t kRate = 44100;

// app::Key by name, in the enum's order (app/PanelState.h). Scripts store names, so a key added at the end of the enum costs a row here.
inline const char* const kKeyNames[] = {"Stop", "Play", "Rec", "Up", "Add", "Down", "Left", "Ok", "Right", "Copy", "Clear", "Paste", "Mute", "Fill", "Step",
                                        "File", "Part", "Mixer", "Osc1", "Osc2", "Sub", "Flt1", "Flt2", "Grit", "Amp", "Mod", "Glob", "Lane", "Info", "Song",
                                        "Shift", "Spare"};
static_assert(sizeof(kKeyNames) / sizeof(kKeyNames[0]) == (size_t)app::Key::Count, "a name for every app::Key");

// The shape of core/InputEvent.h (S00), plus the shot, which is the harness's own
enum Kind : uint8_t { KeyDown, KeyUp, LaneDown, LaneUp, Turn, Shot };
struct Event {
    uint32_t block;     // at the project's tempo (parseScript); a run moves it when the music's tempo differs (Runner::follow)
    uint64_t tick;      // as written: ticks from bar 0
    uint8_t kind, id;
    int8_t delta;
    std::string shot;   // Shot: its name
    int line;           // in the script, for messages
};

struct Script {
    std::string name;
    std::string project = "0";                      // as written: a factory index or a kProjects name
    std::function<void(app::Project&)> build;        // makes it
    uint32_t seed = 1;
    int bars = 8;
    std::vector<Event> ev;
    uint32_t end = 0;   // the first block after the run: the end of bar `bars`, counted like the events (parseScript)
};

struct Hit {
    uint32_t tick;
    uint8_t lane, vel, rank;
};

// Projects a script may name. Append a row for a demo that is compiled in but not on the factory list.
struct NamedProject { const char* name; void (*build)(app::Project&); };
inline const NamedProject kProjects[] = {
    {"new", app::makeNewProject},      // what the Drumboy boots with when it has no save
    {"demo-v0", app::makeDemoV0},      // the demo play-through's project (tests/demo, D00)
    {"demo", app::makeDemo},           // the demo set (D02): its play-through grows with D03 and D04
    {"worlds-fireflies", makeWorldsFireflies},   // lanes on worlds (W00): WorldProjects.h
    {"worlds-sandpile", makeWorldsSandpile},
    {"worlds-coupled", makeWorldsCoupled},
};

inline std::function<void(app::Project&)> projectBuilder(const std::string& p) {
    for (const NamedProject& n : kProjects) if (p == n.name) return n.build;
    char* end = nullptr;
    const long i = strtol(p.c_str(), &end, 10);
    if (end && !*end && !p.empty() && i >= 0 && i < app::kFactoryProjects) return [i](app::Project& pj) { app::makeFactoryProject((int)i, pj); };
    return nullptr;
}

// a tick (unswung, at `bpm`) to its audio block, counted from an anchor (tick, sample), in integers
inline uint32_t blockAt(uint64_t tick, uint64_t anchorTick, uint64_t anchorSample, int bpm) {
    return (uint32_t)((anchorSample + (tick - anchorTick) * kRate * 60 / ((uint64_t)bpm * kTicksPerBeat)) / kBlock);
}

// Parses `text` into `out` (times in the tempo of the project it names). False with `err` set on the first bad line.
inline bool parseScript(const std::string& text, const std::string& name, Script& out, std::string& err) {
    out = Script{};
    out.name = name;
    out.build = projectBuilder(out.project);
    struct Raw { uint64_t tick; Event e; };
    std::vector<Raw> raw;
    int lineNo = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        ++lineNo;
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        char a[64] = {}, b[64] = {}, c[64] = {}, d[64] = {};
        const int n = sscanf(line.c_str(), "%63s %63s %63s %63s", a, b, c, d);
        if (n <= 0) continue;
        auto bad = [&](const char* why) { err = name + ":" + std::to_string(lineNo) + ": " + why; return false; };
        if (!strcmp(a, "project") && n == 2) { out.project = b; out.build = projectBuilder(b); if (!out.build) return bad("no such project: a factory index or a name in kProjects"); continue; }
        if (!strcmp(a, "seed") && n == 2) { out.seed = (uint32_t)strtoul(b, nullptr, 0); continue; }
        if (!strcmp(a, "bars") && n == 2) { out.bars = atoi(b); if (out.bars < 1 || out.bars > 1024) return bad("bars is 1..1024"); continue; }
        int bar = 0, beat = 0, tk = 0;
        if (sscanf(a, "%d.%d.%d", &bar, &beat, &tk) != 3 || bar < 0 || beat < 1 || beat > 4 || tk < 0 || tk >= kTicksPerBeat) return bad("expected BAR.BEAT.TICK (BEAT 1..4, TICK 0..95) or project/seed/bars");
        Raw r;
        r.tick = (uint64_t)bar * kTicksPerBar + (uint64_t)(beat - 1) * kTicksPerBeat + (uint64_t)tk;
        r.e = Event{0, 0, 0, 0, 0, "", lineNo};
        if (!strcmp(b, "shot") && n == 3) {
            r.e.kind = Shot;
            r.e.shot = c;
            raw.push_back(r);
        } else if ((!strcmp(b, "key") || !strcmp(b, "lane")) && n == 4) {
            const bool key = !strcmp(b, "key");
            int id = -1;
            if (key) { for (int k = 0; k < (int)app::Key::Count; ++k) if (!strcmp(c, kKeyNames[k])) id = k; }
            else { id = atoi(c) - 1; if (id < 0 || id >= app::kLanes) id = -1; }
            if (id < 0) return bad(key ? "no such key (kKeyNames)" : "lane is 1..kLanes");
            r.e.id = (uint8_t)id;
            const bool down = !strcmp(d, "down") || !strcmp(d, "tap"), up = !strcmp(d, "up") || !strcmp(d, "tap");
            if (!down && !up) return bad("expected down, up or tap");
            if (down) { r.e.kind = key ? KeyDown : LaneDown; raw.push_back(r); }
            if (up) { r.e.kind = key ? KeyUp : LaneUp; raw.push_back(r); }
        } else if (!strcmp(b, "turn") && n == 4) {
            const int enc = atoi(c), delta = atoi(d);
            if (enc < 0 || enc > 7 || delta < -64 || delta > 64 || delta == 0) return bad("turn ENC (0..7) DELTA (-64..64, not 0)");
            r.e.kind = Turn;
            r.e.id = (uint8_t)enc;
            r.e.delta = (int8_t)delta;
            raw.push_back(r);
        } else {
            return bad("expected key, lane, turn or shot");
        }
    }
    static app::Project scratch;   // (the tempo the times are in)
    out.build(scratch);
    const int bpm = scratch.bpm;
    uint64_t last = 0;
    // A time after a PLAY counts from that PLAY's block, where the sequencer's first step falls: an event on a bar line then lands in the block of
    // that bar's step and applies before it, whatever the rounding of the bar's length to blocks.
    uint64_t anchorTick = 0, anchorSample = 0;
    for (const Raw& r : raw) {
        if (r.tick < last) { err = name + ":" + std::to_string(r.e.line) + ": events must be in time order"; return false; }
        last = r.tick;
        if (r.tick >= (uint64_t)(out.bars + 1) * kTicksPerBar) { err = name + ":" + std::to_string(r.e.line) + ": after the end of the run (bars)"; return false; }
        Event e = r.e;
        e.tick = r.tick;
        e.block = blockAt(r.tick, anchorTick, anchorSample, bpm);
        if (e.kind == KeyDown && e.id == (uint8_t)app::Key::Play) { anchorTick = r.tick; anchorSample = (uint64_t)e.block * kBlock; }
        out.ev.push_back(e);
    }
    const uint64_t endTick = (uint64_t)(out.bars + 1) * kTicksPerBar;   // (the end of bar `bars`: blocks before the block of its next bar's first step)
    out.end = blockAt(endTick, anchorTick, anchorSample, bpm);
    return true;
}

// The sequencer's notes, kept as hits. Also checks what any block may hand the instrument (the race harness reads `problems`).
struct HitRecorder : app::NoteSink {
    std::vector<Hit> hits;
    std::vector<std::string> problems;
    int32_t nextHandle = 0;
    std::vector<uint8_t> open;   // a handle's note is sounding
    bool probing = false;        // a race probe: check, record nothing, start nothing that lives on
    int probeOns = 0;
    std::string probeLog;        // a probe's calls, every field but a handle, one line each: what the race harness's linearisability check compares
    uint32_t probeBlock = 0;     // the probe's block, counted from its first: each line of probeLog starts with it

    std::vector<core::ProbeEvent> lands;   // the landings (core/Landing.h) as the sequencer's probe reports them: their tick is pinned too
    std::vector<core::ProbeEvent> energy;  // each change of Energy (app/Energy.h): feel test 4 reads its peak and its drop from these
    std::vector<core::ProbeEvent> cards;   // cards landing and lifting (app/Cards.h): ProbeKind::CardLand and CardLift

    void problem(const std::string& p) { if (problems.size() < 32) problems.push_back(p); }
    static void onProbe(void* ctx, const core::ProbeEvent& e) {
        HitRecorder& r = *(HitRecorder*)ctx;
        if (e.kind == core::ProbeKind::Landing && !r.probing) r.lands.push_back(e);
        if (e.kind == core::ProbeKind::Energy && !r.probing) r.energy.push_back(e);
        if ((e.kind == core::ProbeKind::CardLand || e.kind == core::ProbeKind::CardLift) && !r.probing) r.cards.push_back(e);
    }
    int32_t noteOn(const app::NoteStart& n, int offset) override {
        if (offset < 0 || offset >= kBlock) problem("note offset " + std::to_string(offset) + " outside the block");
        if (n.lane >= app::kLanes) problem("note on lane " + std::to_string(n.lane));
        if (n.part >= app::kSounds) problem("note on part " + std::to_string(n.part));
        if (n.pattern >= app::kGrounds) problem("note from pattern " + std::to_string(n.pattern));
        if (!(n.vel01 >= 0.0f && n.vel01 <= 1.0f)) problem("velocity " + std::to_string(n.vel01));
        if (n.sampler ? (n.pitch < -48 || n.pitch > 48) : n.pitch < 0) problem("pitch " + std::to_string(n.pitch));
        if (n.ahead != app::NoteStart::kNoAhead && n.ahead >= kept.size()) problem("a note naming lock set " + std::to_string(n.ahead) + ", never kept");
        if (probing) {   // (no end is queued for it: the probe's sequencer is thrown away)
            ++probeOns;
            char l[160];
            snprintf(l, sizeof l, "%u on tick %u lane %u @%d part %u pat %u pitch %d smp %u vel %a slice %d rev %u locks", probeBlock, (unsigned)n.tick, n.lane, offset, n.part, n.pattern,
                     n.pitch, n.sampler, (double)n.vel01, n.slice, n.sliceRev);
            probeLog += l;
            if (n.ahead < kept.size()) logLocks(kept[n.ahead].l, kept[n.ahead].n);
            else logLocks(nullptr, 0);
            return -1;
        }
        const int vel = (int)lroundf(n.vel01 * 127.0f);   // (no a*b+c for a compiler to fuse: host builds with FMA, WASM has none)
        hits.push_back({n.tick, n.lane, (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel), n.rank});
        open.push_back(1);
        return nextHandle++;
    }
    void noteOff(int part, int32_t handle, int offset) override {
        if (offset < 0 || offset >= kBlock) problem("note off offset " + std::to_string(offset));
        if (part < 0 || part >= app::kSounds) problem("note off on part " + std::to_string(part));
        if (handle < 0 || handle >= nextHandle) { problem("note off for a handle never given: " + std::to_string(handle)); return; }
        if (probing) { probeLog += std::to_string(probeBlock) + " off " + std::to_string(part) + " @" + std::to_string(offset) + "\n"; return; }
        if (!open[(size_t)handle]) problem("a second note off for handle " + std::to_string(handle));
        open[(size_t)handle] = 0;
    }
    void fxSet(int lane, int part, const app::Lock* locks, int n, uint32_t token, int offset) override {
        if (lane < 0 || lane >= app::kLanes || part < 0 || part >= app::kSounds || n < 0 || n > app::kLocksPerStep) { problem("effects lock set out of range"); return; }
        if (probing) {
            probeLog += std::to_string(probeBlock) + " fx " + std::to_string(lane) + " " + std::to_string(part) + " token " + std::to_string(token) + " @" + std::to_string(offset) + " locks";
            logLocks(locks, n);
        }
    }
    void fxRelease(int lane, uint32_t token, int offset) override {
        if (probing) probeLog += std::to_string(probeBlock) + " fx-release " + std::to_string(lane) + " token " + std::to_string(token) + " @" + std::to_string(offset) + "\n";
    }
    void fxReleaseAll() override {
        if (probing) probeLog += std::to_string(probeBlock) + " fx-release-all\n";
    }
    void sliceCut(int part, int lane) override {
        if (probing) probeLog += std::to_string(probeBlock) + " cut " + std::to_string(part) + " " + std::to_string(lane) + "\n";
    }
    // The sound locks a start names (NoteSink::reserveAhead, X03c): kept by what they are, never let go, so a race probe's copy of the sequencer
    // and the real run read the same set for a handle whatever order they reserved in. 254 distinct sets are far more than a play script makes.
    struct Kept { uint8_t lane, n; app::Lock l[app::kLocksPerStep]; };
    std::vector<Kept> kept;
    uint8_t reserveAhead(int lane, const app::Lock* locks, int n) override {
        if (n <= 0 || n > app::kLocksPerStep) return app::NoteStart::kNoAhead;
        for (size_t i = 0; i < kept.size(); ++i) {
            const Kept& k = kept[i];
            bool same = k.lane == lane && k.n == n;
            for (int j = 0; same && j < n; ++j) same = k.l[j].key == locks[j].key && k.l[j].value == locks[j].value;
            if (same) return (uint8_t)i;
        }
        if (kept.size() >= app::NoteStart::kNoAhead) { problem("more than 254 distinct lock sets"); return app::NoteStart::kNoAhead; }
        Kept k{(uint8_t)lane, (uint8_t)n, {}};
        for (int j = 0; j < n; ++j) k.l[j] = locks[j];
        kept.push_back(k);
        return (uint8_t)(kept.size() - 1);
    }
    void logLocks(const app::Lock* l, int n) {
        for (int i = 0; i < n && i < app::kLocksPerStep; ++i) probeLog += " " + std::to_string(l[i].key) + "=" + std::to_string(l[i].value);
        probeLog += "\n";
    }
    int sounding() const { int k = 0; for (uint8_t o : open) k += o; return k; }
};

// HostServices, plus a hook on AudioHold (roles/EngineControl.h): the race harness treats the stores made under it as one, as the board does
struct PlayServices : HostServices {
    std::function<void(bool)> onHold;
    const app::HitRing* ring = nullptr;   // the run's sequencer's, for PRINT (●)
    const app::HitRing* hitRing() override { return ring; }
    const app::HotSet* hot = nullptr;   // role scroll's sounds (app/HotSet.h), when a test gives some
    const app::HotSet* hotSet() const override { return hot; }
    void holdAudio(bool h) override {
        HostServices::holdAudio(h);
        if (onHold) onHold(h);
    }
};

// One run. `around`, if set, is called for each block's main-loop work instead of doing it: it must call `work()` once (the race harness wraps it).
struct Runner {
    app::Project* pj = new app::Project;
    app::Transport tp;
    app::SampleLib* lib = new app::SampleLib;
    std::vector<int16_t> store = std::vector<int16_t>(app::kFactoryFrames);
    PlayServices sv;
    app::Ui* ui = nullptr;
    HitRecorder rec;
    app::Sequencer* seq = nullptr;
    app::HitRing* ring = new app::HitRing;
    std::vector<std::pair<std::string, uint64_t>> shots;
    std::function<void(Runner&, const std::function<void()>& work)> around;
    std::vector<std::string> errors;
    bool eventsDue = false;   // this block's main-loop work applies script events (for `around`)

    explicit Runner(const Script& s) {
        s.build(*pj);
        app::buildFactorySamples(*lib, store.data(), store.size());
        sv.seed = s.seed ? s.seed : 1;
        sv.now = 0;
        ui = new app::Ui(*pj, tp, *lib, sv);
        seq = new app::Sequencer(*pj, tp, rec);
        seq->setSampleRate(kRate);
        seq->setProbe(&HitRecorder::onProbe, &rec);
        seq->setHitRing(ring);
        sv.ring = ring;
    }
    ~Runner() { delete seq; delete ring; delete ui; delete lib; delete pj; }

    static uint64_t fnv(const void* p, size_t n, uint64_t h = 1469598103934665603ull) {
        const uint8_t* b = (const uint8_t*)p;
        for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
        return h;
    }
    uint64_t screenHash() {
        static constexpr size_t kArenaBytes = 192 * 1024;   // the host's display-list arena (tests/app/ScreenStates.h renderScreen)
        static uint8_t arena[kArenaBytes];
        static uint16_t strip[gfx::kWidth * 20];
        gfx::Canvas cv(arena, sizeof(arena));
        ui->settle();
        gfx::drawScreen(cv, *ui);
        uint64_t h = 1469598103934665603ull;
        for (int y = 0; y < gfx::kHeight; y += 20) {   // strip by strip, as on the board (tests/app/ScreenStates.h renderScreen)
            const int rows = gfx::kHeight - y < 20 ? gfx::kHeight - y : 20;
            cv.raster(strip, y, rows);
            h = fnv(strip, sizeof(uint16_t) * gfx::kWidth * rows, h);
        }
        if (cv.overflowed()) errors.push_back("the display list overflowed");
        return h;
    }
    void apply(const Event& e) {
        switch (e.kind) {
            case KeyDown: ui->keyDown((app::Key)e.id); break;
            case KeyUp: ui->keyUp((app::Key)e.id); break;
            case LaneDown: ui->layerDown(e.id, (uint32_t)e.block, 0); break;
            case LaneUp: ui->layerUp(e.id); break;
            case Turn: ui->turn(e.id, e.delta); break;
            case Shot: shots.push_back({e.shot, screenHash()}); break;
        }
    }
    uint32_t msOf(uint64_t block) const { return (uint32_t)(block * kBlock * 1000 / kRate); }

    // The music's tempo (a Ground's own BPM, an edit) moves the script's times with it: from a PLAY, the times count at the playing tempo, and a
    // new tempo takes hold at the next step, where the old one put it (as the sequencer's tick clock does). At the project's tempo throughout,
    // every block stays where parseScript put it.
    struct Follow {
        uint64_t tick = 0, sample = 0;   // the anchor: script tick `tick` falls on sample `sample`
        int bpm = 0;                     // 0: not playing (parseScript's blocks hold)
        int32_t step0 = 0;               // the transport step the PLAY's first step was
        uint64_t playTick = 0;
    };
    void follow(Follow& f, std::vector<Event>& ev, size_t next, uint32_t& end, int bars) {
        const uint64_t endTick = (uint64_t)(bars + 1) * kTicksPerBar;
        for (size_t i = next; i < ev.size(); ++i) if (ev[i].tick >= f.tick) ev[i].block = blockAt(ev[i].tick, f.tick, f.sample, f.bpm);
        end = blockAt(endTick, f.tick, f.sample, f.bpm);
    }

    void run(const Script& s) {
        std::vector<Event> ev = s.ev;
        uint32_t end = s.end;   // bar 0 (the pre-roll) to the end of bar `bars`
        size_t next = 0;
        Follow f;
        for (uint32_t b = 0; b < end; ++b) {
            sv.now = msOf(b);   // the one clock (contracts 4b): derived from the block count
            bool played = false;
            uint64_t playTick = 0;
            auto work = [&]() {
                while (next < ev.size() && ev[next].block == b) {
                    if (ev[next].kind == KeyDown && ev[next].id == (uint8_t)app::Key::Play) { played = true; playTick = ev[next].tick; }
                    apply(ev[next++]);
                }
                ui->tick();
            };
            eventsDue = next < ev.size() && ev[next].block == b;
            if (around) around(*this, work); else work();
            const int32_t step0 = tp.gstep + 1;
            seq->process(kBlock, sv.now);
            if (!tp.playing) { f.bpm = 0; continue; }
            if (played) {   // the first step fell on this block's start, at the playing Ground's tempo
                f = Follow{playTick, (uint64_t)b * kBlock, seq->bpm(), step0, playTick};
                follow(f, ev, next, end, s.bars);
            } else if (f.bpm && seq->bpm() != f.bpm) {   // a new tempo from the next step on, which starts where the old tempo put it
                const uint64_t t = f.playTick + (uint64_t)(tp.gstep + 1 - f.step0) * kTicksPerStep;
                f.sample += (t - f.tick) * kRate * 60 / ((uint64_t)f.bpm * kTicksPerBeat);
                f.tick = t;
                f.bpm = seq->bpm();
                follow(f, ev, next, end, s.bars);
            }
        }
        // the run is over: STOP, and let every gate finish (a sounding note must end)
        tp.playing = 0;
        for (uint32_t b = end; b < end + (uint32_t)(kRate * 4 / kBlock) && rec.sounding(); ++b) {
            seq->process(kBlock, msOf(b));
        }
        if (rec.sounding()) errors.push_back(std::to_string(rec.sounding()) + " notes still sounding 4 s after STOP");
    }
    // Feel test 4, "FILL lands on the one" (app/Energy.h), in every script: Energy leaves Peak only on a bar line, unless the hand let go on
    // that very step before reaching it (a fill abandoned); and it comes back from Break only on a bar line. (Ticks count from PLAY, at a bar.)
    void feelFour() {
        int was = -1;
        for (const core::ProbeEvent& e : rec.energy) {
            const bool line = e.tick % core::kTicksPerBar == 0;
            bool letGo = false;
            for (const core::ProbeEvent& l : rec.lands) letGo = letGo || (l.tick == e.tick && l.a == (uint8_t)core::LandKind::Fill && l.b == app::FH_NONE);
            if (was == app::EN_PEAK && e.a < app::EN_PEAK && !line && !letGo) errors.push_back("feel 4: Peak left off the bar line at tick " + std::to_string(e.tick));
            if (was == app::EN_BREAK && e.a > app::EN_BREAK && !line) errors.push_back("feel 4: back from Break off the bar line at tick " + std::to_string(e.tick));
            was = e.a;
        }
    }

    // The golden text: what both targets must print, byte for byte
    std::string report(const Script& s) const {
        std::string o = "# tests/play golden for scripts/" + s.name + ".play: (tick lane vel rank), ticks from the tick clock. Regenerate: DBOY_UPDATE_GOLDEN=1 tests/build/play/play_test\n";
        char line[96];
        snprintf(line, sizeof line, "project %s seed %u bars %d bpm %d\n", s.project.c_str(), s.seed, s.bars, pj->bpm);
        o += line;
        snprintf(line, sizeof line, "hits %zu\n", rec.hits.size());
        o += line;
        for (const Hit& h : rec.hits) { snprintf(line, sizeof line, "%u %u %u %u\n", h.tick, h.lane, h.vel, h.rank); o += line; }
        if (!rec.lands.empty()) {   // (tick kind lane value): a change lands on its step line, exactly
            snprintf(line, sizeof line, "lands %zu\n", rec.lands.size());
            o += line;
            for (const core::ProbeEvent& e : rec.lands) { snprintf(line, sizeof line, "%u %u %u %u\n", (unsigned)e.tick, e.a, e.b, e.c); o += line; }
        }
        if (!rec.energy.empty()) {   // (tick level): Energy changes on step lines only
            snprintf(line, sizeof line, "energy %zu\n", rec.energy.size());
            o += line;
            for (const core::ProbeEvent& e : rec.energy) { snprintf(line, sizeof line, "%u %u\n", (unsigned)e.tick, e.a); o += line; }
        }
        for (const auto& [name, h] : shots) { snprintf(line, sizeof line, "shot %s %016llx\n", name.c_str(), (unsigned long long)h); o += line; }
        for (const std::string& e : errors) o += "error " + e + "\n";
        for (const std::string& p : rec.problems) o += "problem " + p + "\n";
        return o;
    }
};

inline bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

// script text -> its report (or an "error" line)
inline std::string playText(const std::string& text, const std::string& name) {
    std::string err;
    Script s;
    if (!parseScript(text, name, s, err)) return "error " + err + "\n";
    Runner r(s);
    r.run(s);
    r.feelFour();
    return r.report(s);
}

// script path -> its report (or an "error" line). The one entry point both targets use.
inline std::string playFile(const std::string& path) {
    std::string text;
    if (!readFile(path, text)) return "error cannot read " + path + "\n";
    std::string name = path.substr(path.find_last_of('/') + 1);
    if (name.size() > 5 && name.compare(name.size() - 5, 5, ".play") == 0) name.resize(name.size() - 5);
    return playText(text, name);
}

}  // namespace play
