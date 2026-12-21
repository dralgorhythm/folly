// The demo set's feel tests (D04 #179, research/demo-plan.md section 2) on the set's own play-through, tests/play/scripts/demo.play: the run
// the hit-list golden pins, scored here against what each test means. Two-run tests play the same script with one gesture taken out.
//   1  alive at once: the kick, hats and bass sound within a beat of PLAY
//   2  tight (the logic half): every lane-key tap sounds on its own tick, and what REC wrote plays back on the same ticks a Ground later
//   3  TEMP is free: from TEMP's landing on, hits and every sound and effect value equal the run without the wreck; under TEMP they differ
//   4  FILL on the one: each drop lands on the Ground change's bar line from Peak (the bar-line rule itself is Runner::feelFour, every script)
//   5  keep what you heard: BELL printed at 24.4 replays bars 21-24 in 25-28 and 29-32, tick and velocity
//   6  a Dare bites and lets go: no lane sounds on the one while it is down, its bars differ from the run without it, and the bar after its
//      lift equals that run again
//   7  an arc (hit-count proxies; the loudness bands need a render): opening < build < peak per bar, the break below the build, no empty bar
//      before the outro, no more than 16 identical bars in a row
//   10 range (static half): four engine types or more, each world heard on two lanes or more, a listen with depth. The dynamic half (STAB's
//      brightness tracks Sandpile, demo-plan section 2) waits on a STAB listen point (Cathode has none), so 10 reports fail until it lands
//   11 surprise: the seeded Mischief fires, its bar differs from the cycle's repeat, and PRINT carries the bar it fell in
// Tests 8 (cost) and 9 (the key strip's reasons) are scored elsewhere. Prints "feel <n> pass|fail" for the slice report's demo score.
//   ctest --test-dir tests/build -R demo_feel
#include <algorithm>
#include <map>
#include <set>

#include "PlayRun.h"
#include "app/Model.h"
#include "core/Id.h"

namespace {

constexpr uint32_t kBar = cap::kStepsPerBar * cap::kTicksPerStep;   // ticks in a bar (hits and probes count from PLAY, on bar 1's line)
constexpr uint32_t bar(int b) { return (uint32_t)(b - 1) * kBar; }   // the script's bar b (1-based) as a tick
enum Lane { KICK, CLAP, HAT, RIDE, PERC, TOM, BASS, STAB, BELL, AIR };   // DemoSet.cpp's lanes

std::map<int, bool> feel;
int fails = 0;
void ok(int test, bool c, const std::string& m) {
    if (!feel.count(test)) feel[test] = true;
    if (!c) { feel[test] = false; ++fails; printf("FAIL feel %d: %s\n", test, m.c_str()); }
}
// A check the set cannot pass yet for a reason outside the demo (named in `m`): it scores the test as failing but does not fail the build.
void gap(int test, const std::string& m) {
    feel[test] = false;
    printf("GAP feel %d: %s\n", test, m.c_str());
}

struct Run {
    std::vector<play::Hit> hits;
    std::vector<core::ProbeEvent> lands, energy, cards, mischief;
    std::vector<std::string> errors;
    bool snapped = false;            // the sounds and effects as they were on the first block at or after `snapTick`
    app::Sound sounds[app::kLanes];
    app::FxSettings fx;
    bool differedUnder = false;      // some block between `underFrom` and `snapTick` had sounds or effects unlike the base run's
};

std::string scriptText() {
    std::string t;
    if (!play::readFile(std::string(DBOY_PLAY_DIR) + "/scripts/demo.play", t)) printf("FAIL cannot read scripts/demo.play\n");
    return t;
}
// The script without the lines that `drop` names (a substring of the line, comment included).
std::string without(const std::string& text, const std::vector<std::string>& drop) {
    std::string o;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        bool keep = true;
        for (const std::string& d : drop) keep = keep && line.find(d) == std::string::npos;
        if (keep) o += line + "\n";
        pos = nl + 1;
    }
    return o;
}

Run* gCapture = nullptr;
void onProbe(void* ctx, const core::ProbeEvent& e) {
    play::HitRecorder::onProbe(ctx, e);
    if (gCapture && e.kind == core::ProbeKind::Mischief) gCapture->mischief.push_back(e);
}

// One play-through. `snapTick`: snapshot the sounds and effects there; `base` (with `underFrom`): note whether any block in
// [underFrom, snapTick) differs from the base run's values at the same step.
struct Snap { uint32_t step; app::Sound sounds[app::kLanes]; app::FxSettings fx; };
Run playOnce(const std::string& text, uint32_t snapTick = ~0u, std::vector<Snap>* record = nullptr, const std::vector<Snap>* base = nullptr) {
    Run out;
    play::Script s;
    std::string err;
    if (!play::parseScript(text, "demo", s, err)) { out.errors.push_back(err); return out; }
    play::Runner r(s);
    gCapture = &out;
    r.seq->setProbe(&onProbe, &r.rec);
    int32_t step0 = -1;
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        if (!rr.tp.playing) return;
        if (step0 < 0) step0 = rr.tp.gstep < 0 ? 0 : rr.tp.gstep;
        if (rr.tp.gstep < step0) return;   // (PLAY's pre-roll: no step yet)
        const uint32_t step = (uint32_t)(rr.tp.gstep - step0), tick = step * cap::kTicksPerStep;
        if (record && (record->empty() || record->back().step != step)) {
            Snap sn{step, {}, rr.pj->fx};
            memcpy(sn.sounds, rr.pj->sounds, sizeof sn.sounds);
            record->push_back(sn);
        }
        if (base && tick < snapTick) {
            auto it = std::lower_bound(base->begin(), base->end(), step, [](const Snap& a, uint32_t s2) { return a.step < s2; });
            if (it != base->end() && it->step == step &&
                (memcmp(it->sounds, rr.pj->sounds, sizeof it->sounds) || memcmp(&it->fx, &rr.pj->fx, sizeof it->fx)))
                out.differedUnder = true;
        }
        if (!out.snapped && tick >= snapTick) {
            out.snapped = true;
            memcpy(out.sounds, rr.pj->sounds, sizeof out.sounds);
            out.fx = rr.pj->fx;
        }
    };
    r.run(s);
    gCapture = nullptr;
    out.hits = r.rec.hits;
    out.lands = r.rec.lands;
    out.energy = r.rec.energy;
    out.cards = r.rec.cards;
    out.errors = r.errors;
    for (const std::string& p : r.rec.problems) out.errors.push_back(p);
    return out;
}

std::vector<play::Hit> in(const std::vector<play::Hit>& v, uint32_t t0, uint32_t t1, int lane = -1, uint32_t shift = 0) {
    std::vector<play::Hit> o;
    for (const play::Hit& h : v)
        if (h.tick >= t0 && h.tick < t1 && (lane < 0 || h.lane == lane)) o.push_back(play::Hit{h.tick - shift, h.lane, h.vel, h.rank});
    return o;
}
bool same(const std::vector<play::Hit>& a, const std::vector<play::Hit>& b, bool rank = true) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].tick != b[i].tick || a[i].lane != b[i].lane || a[i].vel != b[i].vel || (rank && a[i].rank != b[i].rank)) return false;
    return true;
}
int perBar(const std::vector<play::Hit>& v, int b0, int b1) { return (int)in(v, bar(b0), bar(b1)).size() / (b1 - b0); }

}  // namespace

int main() {
    const std::string text = scriptText();
    std::vector<Snap> baseSnaps;
    const Run set = playOnce(text, ~0u, &baseSnaps);
    for (const std::string& e : set.errors) { printf("FAIL the set's run: %s\n", e.c_str()); ++fails; }
    const std::vector<play::Hit>& H = set.hits;

    // 1: alive at once
    for (const int l : {KICK, HAT, BASS}) {
        const auto first = in(H, 0, kBar, l);
        ok(1, !first.empty() && first[0].tick < cap::kTicksPerStep * 4, "lane " + std::to_string(l + 1) + " sounds within a beat of PLAY");
    }

    // 2: the taps on CLAP (bars 5-8, beats 2 and 4, 4 ticks late) sound in their own step (a played hit carries its step's tick), and REC (held
    // through bars 7-8) wrote them with their timing: bar 9 replays bar 7's taps within a tick (REC keeps the offset to the tick it read)
    for (int b = 5; b <= 8; ++b)
        for (const int beat : {1, 3}) {
            const uint32_t t = bar(b) + (uint32_t)beat * play::kTicksPerBeat;
            ok(2, !in(H, t, t + 1, CLAP).empty(), "the tap in bar " + std::to_string(b) + " beat " + std::to_string(beat + 1) + " sounds in its step (tick " + std::to_string(t) + ")");
        }
    {
        const auto rec = in(H, bar(9), bar(10), CLAP, bar(9));
        auto near = [](uint32_t a, uint32_t want) { return a + 1 >= want && a <= want + 1; };
        ok(2, rec.size() == 2 && near(rec[0].tick, play::kTicksPerBeat + 4) && near(rec[1].tick, 3 * play::kTicksPerBeat + 4),
           "REC wrote the taps with their timing: bar 9's claps on beats 2 and 4, 4 ticks late within a tick (" + std::to_string(rec.size()) + " hits)");
    }

    // 3: TEMP is free. The release lands on the next 16th after the hand lets go (TempRelease); from there everything equals the run without it.
    uint32_t release = 0;
    for (const core::ProbeEvent& e : set.lands) if (e.a == (uint8_t)core::LandKind::TempRelease) release = e.tick;
    ok(3, release == bar(40), "TEMP's release lands on 40.1 (tick " + std::to_string(release) + ")");
    {
        const std::string plain = without(text, {"key Step ", "key Grit ", " turn ", "key Lane tap", "37.1.0 key Shift", "37.1.0 lane 8"});
        std::vector<Snap> plainSnaps;
        const Run p = playOnce(plain, ~0u, &plainSnaps);
        const Run t = playOnce(text, release, nullptr, &plainSnaps);
        ok(3, t.snapped && p.errors.empty(), "both runs reach the release");
        ok(3, t.differedUnder, "under TEMP the STAB's values differ from the plain run (the test has teeth)");
        if (t.snapped) {
            auto it = std::lower_bound(plainSnaps.begin(), plainSnaps.end(), release / cap::kTicksPerStep, [](const Snap& a, uint32_t s2) { return a.step < s2; });
            ok(3, it != plainSnaps.end() && !memcmp(it->sounds, t.sounds, sizeof t.sounds) && !memcmp(&it->fx, &t.fx, sizeof t.fx),
               "from the release every sound and effect value equals the plain run's");
        }
        ok(3, same(in(t.hits, release, ~0u), in(p.hits, release, ~0u)), "from the release the hits equal the plain run's");
    }

    // 4: each Ground change drops from Peak on its bar line (33, 49, 65)
    for (const int b : {33, 49, 65}) {
        int before = -1, after = -1;
        for (const core::ProbeEvent& e : set.energy) {
            if (e.tick < bar(b)) before = e.a;
            if (e.tick == bar(b)) after = e.a;
        }
        ok(4, before == 3 && after >= 0 && after < 3, "FILL peaks into bar " + std::to_string(b) + " and drops on its line");
    }

    // 5: BELL printed at 24.4: bars 25-28 replay 21-24, and 29-30 replay 25-26 (FILL comes in on 31.3)
    {
        const auto heard = in(H, bar(21), bar(25), BELL, 0), once = in(H, bar(25), bar(29), BELL, 4 * kBar), twice = in(H, bar(29), bar(31), BELL, 8 * kBar);
        ok(5, !heard.empty(), "BELL played in bars 21-24");
        ok(5, same(heard, once, false), "bars 25-28 replay what BELL played in 21-24 (" + std::to_string(heard.size()) + " vs " + std::to_string(once.size()) + ")");
        ok(5, same(in(once, 0, bar(21) + 2 * kBar), twice, false), "and bars 29-30 again");
    }

    // 6: the Dare (45.1 to 48.1)
    {
        const std::string noDare = without(text, {"44.4.0 key Spare", "44.4.0 lane 2", "47.4.0 key Spare", "47.4.0 lane 2"});
        const Run d = playOnce(noDare);
        int onTheOne = 0;
        for (int b = 45; b < 48; ++b) onTheOne += (int)in(H, bar(b), bar(b) + 1).size();
        ok(6, onTheOne == 0, "nothing sounds on the one in bars 45-47 (" + std::to_string(onTheOne) + " hits)");
        ok(6, !same(in(H, bar(45), bar(48)), in(d.hits, bar(45), bar(48))), "the Dare changed bars 45-47");
        // (the step lanes: a world keeps what it grew while the Dare covered Fireflies Wake, as a card is not a TEMP)
        bool back = true;
        for (const int l : {KICK, CLAP, BASS, STAB, AIR}) back = back && same(in(H, bar(48), bar(49), l), in(d.hits, bar(48), bar(49), l));
        ok(6, back, "bar 48's step lanes equal the run without the Dare");
        int lands = 0, lifts = 0;
        for (const core::ProbeEvent& e : set.cards) {
            lands += e.kind == core::ProbeKind::CardLand && e.tick == bar(45);
            lifts += e.kind == core::ProbeKind::CardLift && e.tick == bar(48);
        }
        ok(6, lands == 1 && lifts == 1, "the Dare lands on 45.1 and lifts on 48.1");
    }

    // 7: an arc, in hits per bar
    {
        const int opening = perBar(H, 1, 9), build = perBar(H, 33, 49), brk = perBar(H, 49, 65), peak = perBar(H, 65, 81);
        printf("arc: hits per bar opening %d, build %d, break %d, peak %d\n", opening, build, brk, peak);
        ok(7, opening < build && build < peak, "opening < build < peak");
        ok(7, brk < build, "the break sits below the build");
        int run = 1, longest = 1;
        for (int b = 2; b <= 88; ++b) {
            if (in(H, bar(b), bar(b + 1)).empty() && b < 85) ok(7, false, "bar " + std::to_string(b) + " is empty");
            run = same(in(H, bar(b), bar(b + 1), -1, bar(b)), in(H, bar(b - 1), bar(b), -1, bar(b - 1))) ? run + 1 : 1;
            longest = std::max(longest, run);
        }
        ok(7, longest <= 16, "no more than 16 identical bars in a row (" + std::to_string(longest) + ")");
    }

    // 10: range, the static half
    {
        app::Project pj;
        app::makeDemo(pj);
        std::set<int> engines;
        for (const app::Sound& so : pj.sounds) if (so.engine != core::kNoUnit) engines.insert(so.engine);
        int tapped[cap::kWorldSlots] = {};
        for (int l = 0; l < app::kLanes; ++l)
            if (pj.grounds[0].lanes[l].source == app::SRC_WORLD) ++tapped[pj.grounds[0].lanes[l].world % cap::kWorldSlots];
        bool listen = false;
        for (const app::Sound& so : pj.sounds) for (const app::Listen& l : so.listens) listen = listen || (l.source != app::LSRC_OFF && l.depth);
        ok(10, engines.size() >= 4, std::to_string(engines.size()) + " engine types");
        for (int w = 0; w < cap::kWorldSlots; ++w) ok(10, tapped[w] >= 2, "world " + std::to_string(w) + " heard on " + std::to_string(tapped[w]) + " lanes");
        ok(10, listen, "a listen with depth");
        gap(10, "the dynamic half: STAB's brightness tracking Sandpile needs a STAB listen point (Cathode has none yet)");
    }

    // 11: surprise
    {
        int at = -1;
        for (const core::ProbeEvent& e : set.mischief) { at = (int)(e.tick / kBar) + 1; break; }
        printf("mischief: %zu fired, first in bar %d\n", set.mischief.size(), at);
        ok(11, at >= 21 && at <= 24, "the seeded Mischief fires inside the printed window, bars 21-24 (bar " + std::to_string(at) + ")");
        if (at > 1) ok(11, !same(in(H, bar(at), bar(at + 1), BELL, bar(at)), in(H, bar(at - 4), bar(at - 3), BELL, bar(at - 4)), false),
                       "its bar differs from the bar a Ground before");
    }

    for (const auto& f : feel) printf("feel %d %s\n", f.first, f.second ? "pass" : "fail");
    printf(fails ? "demo feel: %d failed\n" : "demo feel: all passed\n", fails);
    return fails ? 1 : 0;
}
