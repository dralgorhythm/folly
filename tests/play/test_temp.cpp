// TEMP (P02 #167, design L12): feel test 3, "TEMP is free: hold, wreck something, let go, and the groove is exactly where it would have been".
// Each case plays the same script twice, once with a TEMP hold and once untouched, and holds the run with the hold to: the hits from the landing on
// equal the untouched run's (a shadowed world hands its lanes back to the home copy), and the values TEMP moved are home from the first block after
// the landing (PUNCH) or once the glide is over (GLIDE: the listen points glide over a beat, the rest jump). Cases: PUNCH and GLIDE at the 16th,
// PUNCH at the bar, a second press before the landing (the hold goes on), TEMP + PRINT (the tweak stays), and a release while stopped.
// Prints "feel 3 pass|fail" for the slice report's demo score (tools/slice_report.py).
//   ctest --test-dir tests/build -R temp
#include <stdio.h>

#include <string>
#include <vector>

#include "core/capacity/Hand.h"
#include "PlayRun.h"
#include "app/Temp.h"
#include "engines/ColourParams.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr int kSlotA = 0;

uint64_t scopeHash(const app::Project& pj) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj);
    uint64_t h = 1469598103934665603ull;
    app::tempRanges(0, [&](size_t off, size_t len, int, bool) { for (size_t i = 0; i < len; ++i) { h ^= p[off + i]; h *= 1099511628211ull; } },
                    [](size_t, size_t) {});
    return h;
}

struct Case {
    const char* name;
    uint8_t release, land;
    bool rePress = false;   // TEMP pressed again before the release lands, let go a beat later
    bool keep = false;      // ● while held: TEMP + PRINT keeps the tweak
};

struct Result {
    std::vector<play::Hit> hits;
    std::vector<uint64_t> scope;   // the scope's hash at the start of each block, before its audio
    std::vector<int> listen;       // the glided value at the start of each block
    uint32_t landTick = ~0u;
    uint32_t pressBlock = 0;
    int listenHome = 0, listenTweak = 0;
    int bpm = 120;
    uint32_t landBlock = ~0u;
    int landStep = -1;
    app::Project end;
};

// The script: worlds-coupled (Fireflies on A snapped to 8ths, Aftershock on B hearing A's lane), PLAY in bar 1, TEMP held from bar 2 to the
// middle of bar 3's second beat. The INFO page is open on its SETUP face, so a turn of encoder 0 is
// CLOCK; then DECK's HAND, where encoder 6 is TEMP RELEASE. Both are setup, and stay.
std::string script(bool temp, const Case& c) {
    std::string s = "project worlds-coupled\nbars 8\n0.2.0 key Info tap\n0.2.0 key Shift down\n0.2.0 key Right tap\n0.2.0 key Shift up\n1.1.0 key Play down\n1.1.0 key Play up\n";
    if (!temp) return s;
    s += "2.1.0 key Step down\n2.1.8 turn 0 3\n2.1.12 key Glob tap\n";
    s += c.release == app::TEMP_PUNCH ? "2.1.16 turn 6 -1\n" : "2.1.16 turn 6 1\n";   // TEMP RELEASE from the other value to the case's: a setup turn
    if (c.keep) s += "3.1.0 key Add tap\n";
    s += "3.2.50 key Step up\n";
    if (c.rePress) s += "3.2.60 key Step down\n3.3.50 key Step up\n";
    return s;
}

Result run(bool temp, const Case& c) {
    std::string err;
    play::Script s;
    const bool ok = play::parseScript(script(temp, c), c.name, s, err);
    CHECK(ok, "%s", err.c_str());
    play::Runner r(s);
    r.pj->tempRelease = temp ? (uint8_t)(1 - c.release) : c.release;   // (the script's setup turn makes it the case's)
    r.pj->tempLand = c.land;
    constexpr int lane = 3;   // a lane on B, with a LISTEN column reading world A
    app::Mover& col = r.pj->sounds[lane].movers[0];
    col.source = app::moverWorld(0, 0);
    col.depth = 200;
    Result out;
    out.listenHome = col.depth;
    const uint32_t press = play::blockAt(2 * play::kTicksPerBar, 0, 0, r.pj->bpm) + 2;   // (a few blocks into the hold)
    out.pressBlock = press;
    uint32_t b = 0;
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        if (temp && b == press) {   // what a world page and the sound pages would turn: a world knob of A, MISCHIEF, a LISTEN depth, COLOUR LEVEL
            const app::Temp::Edit e = rr.ui->temp().edit(*rr.pj, 0, [&] {
                app::WorldSetup& w = rr.pj->grounds[0].worlds[kSlotA];
                w.knobs[0] = (uint8_t)(w.knobs[0] < 64 ? 120 : 10);
                w.mischief = 90;
                rr.pj->sounds[lane].movers[0].depth = -800;
                rr.pj->sounds[3].colour[engines::colour::LEVEL] = -300;
            });
            CHECK(e == app::Temp::Taken, "%s: the edit is TEMP's (%d)", c.name, (int)e);
            out.listenTweak = rr.pj->sounds[lane].movers[0].depth;
        }
        if (temp && out.landBlock == ~0u && rr.tp.temp.landed == rr.tp.temp.posted && rr.tp.temp.posted && !rr.tp.temp.held) {
            out.landBlock = b;                    // the release landed in the block before this one: its values are home here
            out.landStep = (int)rr.tp.gstep;      // the step that block read last (the landing's, when it landed on the line's own block)
        }
        out.scope.push_back(scopeHash(*rr.pj));
        out.listen.push_back(rr.pj->sounds[lane].movers[0].depth);
        ++b;
    };
    r.run(s);
    out.end = *r.pj;
    out.bpm = r.pj->bpm;
    for (const std::string& e : r.errors) CHECK(false, "%s: %s", c.name, e.c_str());
    for (const std::string& p : r.rec.problems) CHECK(false, "%s: %s", c.name, p.c_str());
    out.hits = r.rec.hits;
    for (const core::ProbeEvent& e : r.rec.lands)
        if (e.a == (uint8_t)core::LandKind::TempRelease) out.landTick = e.tick;
    return out;
}

std::vector<play::Hit> from(const std::vector<play::Hit>& v, uint32_t t0, uint32_t t1 = ~0u) {
    std::vector<play::Hit> o;
    for (const play::Hit& h : v) if (h.tick >= t0 && h.tick < t1) o.push_back(h);
    return o;
}
bool same(const std::vector<play::Hit>& a, const std::vector<play::Hit>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].tick != b[i].tick || a[i].lane != b[i].lane || a[i].vel != b[i].vel || a[i].rank != b[i].rank) return false;
    return true;
}

bool feelThree(const Case& c, uint32_t wantLand) {
    const int before = fails;
    const Result a = run(true, c), u = run(false, c);
    CHECK(a.landTick != ~0u, "%s: the release landed", c.name);
    if (a.landTick == ~0u) return false;
    CHECK(a.landTick == wantLand, "%s: lands on tick %u, wanted %u", c.name, a.landTick, wantLand);
    // the hits: the same up to the hold, different under it (the world was wrecked), the same from the landing on
    const uint32_t press = play::kTicksPerBar;   // bar 2, in ticks since PLAY
    CHECK(same(from(a.hits, 0, press), from(u.hits, 0, press)), "%s: hits before the hold", c.name);
    CHECK(!same(from(a.hits, press, a.landTick), from(u.hits, press, a.landTick)), "%s: the hold changed what played (the test has teeth)", c.name);
    if (!same(from(a.hits, a.landTick), from(u.hits, a.landTick))) {   // (show where they part)
        const auto x = from(a.hits, a.landTick), y = from(u.hits, a.landTick);
        size_t i = 0;
        while (i < x.size() && i < y.size() && x[i].tick == y[i].tick && x[i].lane == y[i].lane && x[i].vel == y[i].vel) ++i;
        for (size_t k = i; k < i + 4; ++k)
            printf("  %s: #%zu  temp %u/%u/%u  untouched %u/%u/%u\n", c.name, k, k < x.size() ? x[k].tick : 0, k < x.size() ? x[k].lane : 0, k < x.size() ? x[k].vel : 0,
                   k < y.size() ? y[k].tick : 0, k < y.size() ? y[k].lane : 0, k < y.size() ? y[k].vel : 0);
    }
    CHECK(same(from(a.hits, a.landTick), from(u.hits, a.landTick)), "%s: hits from the landing on equal the untouched run (%zu vs %zu)", c.name,
          from(a.hits, a.landTick).size(), from(u.hits, a.landTick).size());
    // the values: home from the first block after the landing (PUNCH), the listen point gliding over a beat (GLIDE)
    const int bpm = a.bpm;
    const uint32_t lb = a.landBlock;
    CHECK(lb < a.scope.size(), "%s: the landing was seen", c.name);
    if (lb >= a.scope.size()) return false;
    CHECK(a.landStep == (int)(a.landTick / play::kTicksPerStep), "%s: the values went home in the block of the landing's own step (%d, wanted %u)", c.name, a.landStep,
          a.landTick / play::kTicksPerStep);
    const uint32_t beat = (uint32_t)(play::kRate * 60 / bpm / play::kBlock) + 2;
    CHECK(a.scope.size() == u.scope.size(), "%s: same run length", c.name);
    {   // (which scope bytes differ at the end, if any)
        const uint8_t* pa = reinterpret_cast<const uint8_t*>(&a.end);
        const uint8_t* pu = reinterpret_cast<const uint8_t*>(&u.end);
        int shown = 0;
        app::tempRanges(0, [&](size_t off, size_t len, int, bool) {
            for (size_t i = 0; i < len; ++i) if (pa[off + i] != pu[off + i] && shown++ < 4) printf("  %s: scope byte %zu differs: %u vs %u\n", c.name, off + i, pa[off + i], pu[off + i]);
        }, [](size_t, size_t) {});
    }
    if (c.release == app::TEMP_PUNCH) {
        for (size_t i = lb; i < a.scope.size() && i < u.scope.size(); ++i)
            if (a.scope[i] != u.scope[i]) {
                size_t j = i;
                while (j < a.scope.size() && a.scope[j] != u.scope[j]) ++j;
                CHECK(false, "%s: values not home at block %zu (landing block %u), home from %zu", c.name, i, lb, j);
                break;
            }
    } else {
        const int mid = a.listen[lb + beat / 2];
        CHECK(mid != a.listenHome && mid != a.listenTweak && (mid - a.listenHome) * (a.listenTweak - a.listenHome) > 0, "%s: the listen depth glides (%d between %d and %d)",
              c.name, mid, a.listenTweak, a.listenHome);
        CHECK(a.end.sounds[3].colour[engines::colour::LEVEL] == u.end.sounds[3].colour[engines::colour::LEVEL], "%s: LEVEL jumped home", c.name);
        for (size_t i = lb + beat; i < a.scope.size() && i < u.scope.size(); ++i)
            if (a.scope[i] != u.scope[i]) { CHECK(false, "%s: values not home a beat after the landing, block %zu", c.name, i); break; }
    }
    // the setup turn under TEMP (TEMP RELEASE on the INFO page) stayed; KEY (TEMP's) went home
    CHECK(a.end.tempRelease == c.release, "%s: a setup turn under TEMP stays", c.name);
    CHECK(a.end.key == u.end.key, "%s: KEY went home", c.name);
    return fails == before;
}

void keepCase() {
    Case c{"keep", app::TEMP_PUNCH, app::TEMP_LAND_16TH, false, true};
    const Result a = run(true, c), u = run(false, c);
    CHECK(a.landTick == ~0u, "keep: nothing lands (the log was kept)");
    CHECK(a.end.sounds[3].colour[engines::colour::LEVEL] == -300, "keep: the tweak stayed");
    CHECK(a.end.grounds[0].worlds[kSlotA].mischief == 90, "keep: the world knob stayed");
    CHECK(!same(from(a.hits, 3 * play::kTicksPerBar), from(u.hits, 3 * play::kTicksPerBar)), "keep: the tweaked world plays on");
}

// A knob turned between the release and its landing (#1627): it stays where the hand left it, a world's too, and the ones nobody touched go home.
// `again`: TEMP is pressed once more before the line and let go a beat later: the turn stays the song's, and what TEMP still holds goes home.
// `by`: a turn, or a write that goes past TEMP (what CLEAR and a turn, a preset or a paste do)
enum class Late { Turn, Write };
void lateTurnCase(uint8_t release, bool again, Late by) {
    const Case c{again ? "late turn, pressed again" : "late turn", release, app::TEMP_LAND_BAR, again, false};
    std::string err;
    play::Script s;
    CHECK(play::parseScript(script(true, c), c.name, s, err), "%s", err.c_str());
    play::Runner r(s);
    r.pj->tempRelease = (uint8_t)(1 - release);
    r.pj->tempLand = c.land;
    app::WorldSetup& w = r.pj->grounds[0].worlds[kSlotA];
    app::Sound& so = r.pj->sounds[3];
    so.movers[0].source = app::moverWorld(0, 0);
    so.movers[0].depth = 200;
    so.movers[1].source = app::moverWorld(0, 0);
    so.movers[1].depth = 150;
    int16_t& level = so.colour[engines::colour::LEVEL];
    int16_t& drive = so.colour[engines::colour::DRIVE];
    const int driveHome = drive, mischiefHome = w.mischief;
    const uint32_t press = play::blockAt(2 * play::kTicksPerBar, 0, 0, r.pj->bpm) + 2;
    uint32_t b = 0;
    bool turned = false;
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        app::Temp& temp = rr.ui->temp();
        if (b++ == press) {
            const app::Temp::Edit e = temp.edit(*rr.pj, 0, [&] { w.knobs[0] = 33; w.mischief = 90; level = -300; drive = 700; so.movers[0].depth = -800; so.movers[1].depth = 900; });
            CHECK(e == app::Temp::Taken, "%s: the edit is TEMP's", c.name);
        }
        if (!turned && rr.tp.temp.posted && !rr.tp.temp.held && app::tempPending(rr.tp.temp)) {   // let go, and the bar line is still to come
            turned = true;
            const auto late = [&] { level = -200; so.movers[0].depth = -500; w.knobs[0] = 44; };
            if (by == Late::Write) late();
            else CHECK(temp.edit(*rr.pj, 0, late) == app::Temp::Off, "%s: the late turn is not TEMP's", c.name);
        }
    };
    r.run(s);
    CHECK(turned && !app::tempPending(r.tp.temp), "%s: it was turned while the release waited, and that has landed", c.name);
    CHECK(level == -200 && so.movers[0].depth == -500 && w.knobs[0] == 44, "%s: turned after TEMP, they stay (%d, %d, %d)", c.name, level, so.movers[0].depth, w.knobs[0]);
    CHECK(drive == driveHome && so.movers[1].depth == 150 && w.mischief == mischiefHome, "%s: the others are home (%d, %d, %d)", c.name, drive, so.movers[1].depth, w.mischief);
}

// Off the panel: TEMP held and a knob thrown, let go, then CLEAR held and the same knob turned. It is at its start, and stays there; the knob beside it goes home (#1649).
void lateClearCase() {
    const Case c{"late CLEAR", app::TEMP_PUNCH, app::TEMP_LAND_BAR, false, false};
    std::string err;
    play::Script s;
    CHECK(play::parseScript("project worlds-coupled\nbars 8\n0.2.0 key Flt1 tap\n1.1.0 key Play down\n1.1.0 key Play up\n2.1.0 key Step down\n3.2.50 key Step up\n", c.name, s, err), "%s", err.c_str());
    play::Runner r(s);
    r.pj->tempLand = c.land;
    const uint32_t press = play::blockAt(2 * play::kTicksPerBar, 0, 0, r.pj->bpm) + 2;
    uint32_t b = 0;
    int step = 0;
    app::Project before, thrown, cleared;
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        if (b == press / 2) for (const int enc : {0, 1}) rr.ui->turn(enc, 4);   // (away from their starts)
        if (b++ == press) {
            before = *rr.pj;
            for (const int enc : {0, 1}) rr.ui->turn(enc, 9);
            thrown = *rr.pj;
        }
        if (!step && rr.tp.temp.posted && !rr.tp.temp.held && app::tempPending(rr.tp.temp)) {
            step = 1;
            rr.ui->keyDown(app::Key::Clear);
            rr.ui->turn(0, 1);
            rr.ui->keyUp(app::Key::Clear);
            cleared = *rr.pj;
        }
    };
    r.run(s);
    CHECK(step && !app::tempPending(r.tp.temp), "late CLEAR: it came while the release waited, and that has landed");
    int stayed = 0, home = 0;
    app::tempScope(0, app::tempKinds(before), [&](size_t off, size_t len, int wide, bool) {
        for (size_t at = off; at < off + len; at += (size_t)wide) {
            const app::TempEdit e{(uint32_t)at, 0, (uint8_t)wide, 0};
            const int was = app::tempGet(before, e), away = app::tempGet(thrown, e), start = app::tempGet(cleared, e), now = app::tempGet(*r.pj, e);
            if (was == away) continue;
            if (start != away) { ++stayed; CHECK(now == start && start != was, "late CLEAR: sent to %d, it is at %d (it was %d before TEMP)", start, now, was); }
            else { ++home; CHECK(now == was, "late CLEAR: the other knob is at %d, wanted %d", now, was); }
        }
    });
    CHECK(stayed && home, "late CLEAR: one knob was sent to its start and one was not (%d, %d)", stayed, home);
}

// Stopped: the release puts everything home at once, in the main loop.
void stoppedCase() {
    play::Script s;
    std::string err;
    play::parseScript("project new\nbars 1\n", "stopped", s, err);
    play::Runner r(s);
    const int16_t was = r.pj->sounds[2].colour[engines::colour::LEVEL];
    r.ui->keyDown(app::Key::StepK);
    CHECK(r.ui->tempHeld(), "stopped: TEMP held");
    r.ui->temp().edit(*r.pj, 0, [&] { r.pj->sounds[2].colour[engines::colour::LEVEL] = (int16_t)(was - 100); });
    CHECK(r.pj->sounds[2].colour[engines::colour::LEVEL] == was - 100, "stopped: the tweak plays at once");
    r.ui->keyUp(app::Key::StepK);
    CHECK(r.pj->sounds[2].colour[engines::colour::LEVEL] == was, "stopped: home at once on release");
    CHECK(!app::tempPending(r.tp.temp), "stopped: nothing waits");
    // a full log refuses the turn and leaves the project as it was
    r.ui->keyDown(app::Key::StepK);
    for (int i = 0; i < cap::kTempEdits; ++i) r.ui->temp().edit(*r.pj, 0, [&] { r.pj->sounds[i % app::kLanes].params[i / app::kLanes] ^= 1; });
    const int16_t before = r.pj->sounds[9].colour[0];
    CHECK(r.ui->temp().edit(*r.pj, 0, [&] { r.pj->sounds[9].colour[0] = (int16_t)(before + 7); }) == app::Temp::Full, "a full log refuses");
    CHECK(r.pj->sounds[9].colour[0] == before, "a refused turn is undone");
    // room for one value and a turn that moves two, the first a world's knob: nothing of it is kept, the world's home copy neither
    app::TempLog& log = r.tp.temp;
    log.n = cap::kTempEdits - 1;
    uint8_t& knob = r.pj->grounds[0].worlds[0].knobs[0];
    const uint8_t turned = knob, shadows = log.worlds;
    const auto two = [&] { knob ^= 1; r.pj->grounds[0].worlds[1].knobs[0] ^= 1; };
    CHECK(r.ui->temp().edit(*r.pj, 0, two) == app::Temp::Full, "a turn half of which fits is refused");
    CHECK(knob == turned && log.n == cap::kTempEdits - 1 && log.worlds == shadows, "and leaves the log as it was (%d values, worlds %d)", log.n, log.worlds);
    r.ui->keyUp(app::Key::StepK);
}

// Every value of a run that differs, and no other, whatever the length, the width and the place
void changedCase() {
    uint8_t was[40], now[40];
    uint32_t seed = 1;
    for (int i = 0; i < 20000; ++i) {
        const auto dice = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 16) % n; };
        const int wide = 1 + (int)dice(2);
        const size_t from = dice(4), len = dice(17) * (size_t)wide;
        for (uint8_t& b : was) b = (uint8_t)dice(256);
        memcpy(now, was, sizeof(now));
        for (uint32_t k = dice(5); k; --k) now[dice(sizeof(now))] ^= (uint8_t)(1u << dice(8));
        std::vector<size_t> want, got;
        for (size_t b = 0; b < len; b += (size_t)wide) if (memcmp(was + from + b, now + from + b, (size_t)wide) != 0) want.push_back(b);
        app::eachChanged(was + from, now + from, len, wide, [&](size_t b) { got.push_back(b); });
        CHECK(got == want, "run %d: %d bytes, %d wide", i, (int)len, wide);
        if (fails) return;
    }
}

}  // namespace

// Release review A18: TEMP takes every one of an engine's parameters and brings each home, 64 to 71 too (they were guarded as a GLOBAL page
// no engine has); a sampler's GLOBAL page (its level, bend range, tuning) stays a setup move that TEMP keeps nothing of.
void everyParamCase() {
    static app::Project pj;
    app::makeDefaultProject(pj);
    int engine = -1, sampler = -1;
    for (int i = 0; i < cap::kLanes; ++i) {
        if (pj.sounds[i].engine == core::unit::Sampler) { if (sampler < 0) sampler = i; }
        else if (engine < 0) engine = i;
    }
    CHECK(engine >= 0 && sampler >= 0, "the default project has an engine sound and a sampler (%d, %d)", engine, sampler);
    if (engine < 0 || sampler < 0) return;
    app::CardTable cards;
    HostServices sv;
    for (int k = 0; k < cap::kSoundParams; ++k) {
        static app::TempLog log;
        log = app::TempLog{};
        app::Temp temp(log, cards, sv);
        temp.press();
        const int16_t home = pj.sounds[engine].params[k];
        const app::Temp::Edit e = temp.edit(pj, 0, [&] { pj.sounds[engine].params[k] = (int16_t)(home + 5); });
        CHECK(e == app::Temp::Taken, "an engine's parameter %d is TEMP's to take (%d)", k, (int)e);
        temp.home(pj);
        CHECK(pj.sounds[engine].params[k] == home, "and parameter %d comes home (%d, wanted %d)", k, pj.sounds[engine].params[k], home);
        pj.sounds[engine].params[k] = home;
    }
    static app::TempLog log;
    log = app::TempLog{};
    app::Temp temp(log, cards, sv);
    temp.press();
    const int glob = app::PG_GLOB * app::kParamsPerPage;
    const app::Temp::Edit e = temp.edit(pj, 0, [&] { pj.sounds[sampler].params[glob] = (int16_t)(pj.sounds[sampler].params[glob] + 1); });
    CHECK(e == app::Temp::Setup, "a sampler's GLOBAL page is setup: the move stays and TEMP keeps nothing of it (%d)", (int)e);
}

int main() {
    everyParamCase();
    changedCase();
    // land ticks, since PLAY (bar 1 of the script)
    const uint32_t release = 2 * play::kTicksPerBar + play::kTicksPerBeat + 50;   // 3.2.50, less the pre-roll bar
    const uint32_t next16 = (release / play::kTicksPerStep + 1) * play::kTicksPerStep, nextBar = (release / play::kTicksPerBar + 1) * play::kTicksPerBar;
    bool ok = true;
    ok &= feelThree(Case{"punch-16th", app::TEMP_PUNCH, app::TEMP_LAND_16TH}, next16);
    ok &= feelThree(Case{"glide-16th", app::TEMP_GLIDE, app::TEMP_LAND_16TH}, next16);
    ok &= feelThree(Case{"punch-bar", app::TEMP_PUNCH, app::TEMP_LAND_BAR}, nextBar);
    // pressed again before the landing: the hold goes on, and only the second release lands (a beat later)
    ok &= feelThree(Case{"re-press", app::TEMP_PUNCH, app::TEMP_LAND_16TH, true}, ((release + play::kTicksPerBeat) / play::kTicksPerStep + 1) * play::kTicksPerStep);
    for (const uint8_t release : {app::TEMP_PUNCH, app::TEMP_GLIDE}) for (const bool again : {false, true}) for (const Late by : {Late::Turn, Late::Write}) lateTurnCase(release, again, by);
    lateClearCase();
    keepCase();
    stoppedCase();
    printf("feel 3 %s\n", ok ? "pass" : "fail");
    printf("%s\n", fails ? "FAILED" : "all temp tests passed");
    return fails ? 1 : 0;
}
