// Worlds driving lanes (W00, #144): the sequencer's host side of C2, on the sequencer alone (no UI, no audio). What the hit-list gate
// (scripts/worlds-*.play) pins byte for byte, this holds to properties: taps play exactly the world's channel, COMBINE is the set algebra it
// names, every world candidate ends as one Hit or one Silenced, the hits in ticks do not depend on the audio block size, QUANTIZE lands on its
// grid, CYCLE loops, a slot never hears itself, ghost steps show the latest pass, world zero publishes its readings.
//   ctest --test-dir tests/build -R world_lanes
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <tuple>
#include <vector>

#include "WorldProjects.h"
#include "app/Sequencer.h"
#include "app/Transport.h"
#include "core/NoteEvent.h"
#include "worlds/WorldHost.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kBar = core::kTicksPerBar;

struct Hit {
    uint32_t tick;
    int lane, vel, rank;
    bool operator==(const Hit& o) const { return tick == o.tick && lane == o.lane && vel == o.vel && rank == o.rank; }
    bool operator<(const Hit& o) const { return std::tie(tick, lane, vel, rank) < std::tie(o.tick, o.lane, o.vel, o.rank); }
};

struct Sink : app::NoteSink {
    std::vector<Hit> hits;
    std::vector<core::ProbeEvent> probes;
    std::vector<int> pitch;   // each hit's note, in the order of `hits`
    int32_t n = 0;
    const app::Sequencer* seq = nullptr;
    std::vector<uint64_t> at;   // the sample each hit starts on, in the order of `hits`
    int32_t noteOn(const app::NoteStart& s, int offset) override {
        at.push_back(seq->sampleClock() + (uint64_t)offset);
        hits.push_back({s.tick, s.lane, (int)(s.vel01 * 127.0f + 0.5f), s.rank});
        pitch.push_back(s.pitch);
        return n++;
    }
    void noteOff(int, int32_t, int) override {}
    static void probe(void* ctx, const core::ProbeEvent& e) { static_cast<Sink*>(ctx)->probes.push_back(e); }
};

struct Run {
    app::Project* pj = new app::Project;
    app::Transport tp;
    Sink sink;
    app::Sequencer* seq;
    std::vector<uint64_t> ghostAtEnd;
    explicit Run(void (*build)(app::Project&)) {
        build(*pj);
        seq = new app::Sequencer(*pj, tp, sink);
        sink.seq = seq;
        seq->setSampleRate(kRate);
        seq->setProbe(Sink::probe, &sink);
    }
    ~Run() { delete seq; delete pj; }
    // PLAY, then `bars` bars in blocks of `block` frames; `each` runs before every block
    template <class F> void play(int bars, int block, F each) {
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
        const uint64_t frames = (uint64_t)bars * 16 * kRate * 60 / pj->bpm / 4;
        for (uint64_t f = 0; f < frames; f += block) { each(*this); seq->process(block, (uint32_t)(f * 1000 / kRate)); }
        for (int l = 0; l < app::kLanes; ++l) ghostAtEnd.push_back(seq->ghostSteps(l));
    }
    void play(int bars, int block = 32) { play(bars, block, [](Run&) {}); }
    std::vector<int> pitches(int l) const {
        std::vector<int> v;
        for (size_t k = 0; k < sink.hits.size(); ++k) if (sink.hits[k].lane == l) v.push_back(sink.pitch[k]);
        return v;
    }
    std::vector<Hit> lane(int l) const {
        std::vector<Hit> v;
        for (const Hit& h : sink.hits) if (h.lane == l) v.push_back(h);
        return v;
    }
};

// The world on its own, as the host would run it with QUANTIZE off: its hits on channel `ch`, in ticks.
std::vector<worlds::TimedHit> worldHits(const app::WorldSetup& ws, int ch, uint32_t ticks) {
    worlds::Slot s;
    worlds::start(s, worlds::find(ws.type), ws.seed, ws.knobs);
    s.mischief = ws.mischief;
    std::vector<worlds::TimedHit> v;
    worlds::TimedHit h[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    for (uint32_t t = 0; t < ticks; ++t) {
        const int n = worlds::merge(h, worlds::tick(s, t, h, (int)(sizeof h / sizeof h[0])));
        for (int k = 0; k < n; ++k) if (h[k].channel == ch) v.push_back(h[k]);
    }
    return v;
}

int count(const Sink& s, core::ProbeKind k, int lane, int why = -1) {
    int n = 0;
    for (const core::ProbeEvent& e : s.probes)
        if (e.kind == k && e.a == lane && e.b == (uint8_t)core::Origin::World && (why < 0 || e.c == why)) ++n;
    return n;
}

void testTapsAndCombine() {
    Run r(play::makeWorldsFireflies);
    const int bars = 8;
    r.play(bars);
    const app::Ground& g = r.pj->grounds[0];
    const uint32_t played = r.sink.hits.empty() ? 0 : r.sink.hits.back().tick + 1;
    auto inRun = [&](const std::vector<worlds::TimedHit>& w) { std::vector<worlds::TimedHit> v; for (auto& h : w) if (h.tick < played) v.push_back(h); return v; };
    // a world-only tap plays exactly its channel: same ticks, velocities and ranks
    for (int l = 0; l < 4; ++l) {
        const auto want = inRun(worldHits(g.worlds[0], l, bars * kBar));
        const auto have = r.lane(l);
        CHECK(have.size() == want.size() && !want.empty(), "lane %d: %zu hits, the world's channel has %zu", l, have.size(), want.size());
        for (size_t k = 0; k < have.size() && k < want.size(); ++k)
            CHECK(have[k].tick == want[k].tick && have[k].vel == want[k].vel && have[k].rank == want[k].rank, "lane %d hit %zu: tick %u vs %u", l, k, have[k].tick, want[k].tick);
    }
    // COMBINE, against the lane's own steps where each hit falls (Ground 0 is the only Ground here: its step = tick / step % lane length)
    auto stepOn = [&](int l, uint32_t t) { const int ps = (int)(t / cap::kTicksPerStep) % (g.bars * cap::kStepsPerBar); return app::stepPlays(g, l, ps % g.lanes[l].len, false); };
    for (int l = 5; l <= 7; ++l) {
        const auto world = inRun(worldHits(g.worlds[0], g.lanes[l].channel, bars * kBar));
        std::vector<uint32_t> want, have;
        for (auto& h : world) {
            const bool on = stepOn(l, h.tick);
            if (g.lanes[l].combine == app::COMB_AGREE ? on : g.lanes[l].combine == app::COMB_STEPS_SILENCE ? !on : true) want.push_back(h.tick);
        }
        for (const core::ProbeEvent& e : r.sink.probes)   // the lane's world hits, as the trace names them (BOTH also plays steps, origin Step)
            if (e.kind == core::ProbeKind::Hit && e.a == l && e.b == (uint8_t)core::Origin::World) have.push_back(e.tick);
        if (g.lanes[l].combine == app::COMB_BOTH) CHECK(r.lane(l).size() > have.size(), "lane %d (BOTH) plays its own steps too", l);
        CHECK(have == want && !want.empty(), "lane %d (combine %d): %zu world hits through COMBINE, %zu expected", l, g.lanes[l].combine, have.size(), want.size());
        // every candidate is accounted for: a Hit or a Silenced (Combine), one each
        CHECK(count(r.sink, core::ProbeKind::Hit, l) + count(r.sink, core::ProbeKind::Silenced, l, (int)core::Why::Combine) == (int)world.size(),
              "lane %d: %d hits + %d silenced for %zu candidates", l, count(r.sink, core::ProbeKind::Hit, l), count(r.sink, core::ProbeKind::Silenced, l), world.size());
    }
    // the kick lane (steps) is untouched: no world candidates on it
    CHECK(count(r.sink, core::ProbeKind::Hit, 4) == 0 && !r.lane(4).empty(), "the step lane plays its own steps only");
}

// The lane's own pattern, whatever it is, stays as it is under a World: BOTH plays it as it plays alone, at its own SPEED, and a phrase stays in use
void testOwnPatternUnderneath() {
    const char* const kinds[] = {"steps at half speed", "a EUCLID", "a phrase"};
    for (int kind = 0; kind < 3; ++kind) {   // count-ok: the three
        std::vector<uint32_t> own[2];
        for (const int over : {0, 1}) {
            Run r(play::makeWorldsFireflies);
            constexpr int l = 4;   // (its lane of steps)
            app::LaneHead& h = r.pj->grounds[0].lanes[l];
            h.len = 16;
            if (kind == 0) app::setStepRate(h, app::PR_HALF);
            else if (kind == 1) { h.under = app::SRC_EUCLID; h.euK = 5; }
            else {
                app::Phrase& p = r.pj->phrases[0];
                p.id = app::kOwnPhraseId0;
                p.len = 16;
                for (int i = 0; i < 16; ++i) { app::freshStep(p.steps[i], 60); app::setStepOn(p.steps[i], i % 5 == 1); }
                h.under = app::SRC_PHRASE;
                h.phrase = p.id;
            }
            if (over) app::intoWorld(h, 0, 0, app::COMB_BOTH);
            CHECK(kind != 2 || app::phraseInUse(*r.pj, h.phrase), "the phrase is in use, over %d", over);
            r.play(4);
            int world = 0;
            for (const core::ProbeEvent& e : r.sink.probes)
                if (e.kind == core::ProbeKind::Hit && e.a == l) { if (e.b == (uint8_t)core::Origin::World) ++world; else own[over].push_back(e.tick); }
            CHECK((world > 0) == (over > 0), "%s: %d World hits, over %d", kinds[kind], world, over);
        }
        CHECK(own[0].size() > 5 && own[0] == own[1], "%s: %zu hits alone, %zu beside a World", kinds[kind], own[0].size(), own[1].size());
    }
}

void testBlockSizeInvariance() {
    void (*const builds[])(app::Project&) = {play::makeWorldsFireflies, play::makeWorldsSandpile, play::makeWorldsCoupled};
    for (auto build : builds) {
        std::vector<Hit> ref;
        for (int block : {32, 7, 256}) {
            Run r(build);
            r.tp.nextPat = 1;   // (the coupled project lands Ground 1 after Ground 0's first pass; the others play Ground 1's empty bar)
            if (build != play::makeWorldsCoupled) r.tp.nextPat = -1;
            r.play(8, block);
            std::vector<Hit> h = r.sink.hits;
            std::sort(h.begin(), h.end());
            // the last few hits may fall either side of the run's last block: compare the first 7 bars
            h.erase(std::remove_if(h.begin(), h.end(), [](const Hit& x) { return x.tick >= 7u * kBar; }), h.end());
            if (ref.empty()) ref = h;
            CHECK(!h.empty() && h == ref, "block %d: %zu hits, %zu at block 32", block, h.size(), ref.size());
        }
    }
}

void testQuantizeAndCoupling() {
    Run r(play::makeWorldsCoupled);
    r.play(2);
    const auto a = r.lane(0);
    CHECK(!a.empty(), "fly 1 plays");
    for (const Hit& h : a) CHECK(h.tick % (2 * cap::kTicksPerStep) == 0, "QUANTIZE 100 to 8ths: tick %u", h.tick);
    // Aftershock on B hears lane 1 (fly 1): its first shock comes on or after fly 1's first flash, not before
    std::vector<Hit> b;
    for (int l = 2; l <= 4; ++l) for (const Hit& h : r.lane(l)) b.push_back(h);
    std::sort(b.begin(), b.end());
    CHECK(!b.empty() && b.front().tick >= a.front().tick, "B's first hit %u, A's first flash %u", b.empty() ? 0 : b.front().tick, a.front().tick);
    // with nothing to hear, Aftershock is quiet or different: the input bus is what drives it
    Run q(play::makeWorldsCoupled);
    q.pj->grounds[0].worlds[1].hear = app::kHearNone;
    q.play(2);
    std::vector<Hit> bq;
    for (int l = 2; l <= 4; ++l) for (const Hit& h : q.lane(l)) bq.push_back(h);
    std::sort(bq.begin(), bq.end());
    CHECK(bq != b, "B hearing lane 1 plays otherwise than B hearing nothing");
}

// B's world hits (lanes 3-5), as the trace names them
std::vector<std::pair<uint32_t, int>> worldHitsOf(const Run& r, int from, int to) {
    std::vector<std::pair<uint32_t, int>> v;
    for (const core::ProbeEvent& e : r.sink.probes)
        if (e.kind == core::ProbeKind::Hit && e.b == (uint8_t)core::Origin::World && e.a >= from && e.a <= to) v.push_back({e.tick, e.a});
    return v;
}

void testNeverHearsItself() {
    // sanitize keeps `hear` off a lane that plays the slot itself; the host holds anyway. Aftershock on B hears lane 3, which taps B's FIRST and
    // (BOTH) plays a step on each beat: B must hear the steps only, exactly as when the same steps sit on a lane of their own (lane 10).
    auto setup = [](app::Project& pj, bool own) {
        app::Ground& g = pj.grounds[0];
        g.worlds[0].type = core::kNoUnit;   // (A off: B hears steps only)
        for (int l = 0; l < 2; ++l) app::setSource(g.lanes[l], app::SRC_STEPS);
        app::Ground& h = pj.grounds[1];
        h = g;
        const int stepsLane = own ? 2 : 9;
        g.lanes[2].combine = own ? app::COMB_BOTH : app::COMB_WORLD;
        g.lanes[stepsLane].len = 16;
        for (int i = 0; i < 16; ++i) app::setStepOn(app::stepAt(g, stepsLane, i), i % 4 == 0);
        g.worlds[1].hear = (uint8_t)stepsLane;
    };
    Run own(play::makeWorldsCoupled), apart(play::makeWorldsCoupled);
    setup(*own.pj, true);
    setup(*apart.pj, false);
    own.play(2);
    apart.play(2);
    const auto a = worldHitsOf(own, 2, 4), b = worldHitsOf(apart, 2, 4);
    CHECK(a == b && !b.empty(), "B hearing a lane it plays hears only that lane's steps (%zu vs %zu world hits)", a.size(), b.size());
}

void testCycle() {
    Run r(play::makeWorldsSandpile);   // CYCLE 4 bars, Mischief 0, hearing nothing: the world loops every 4 bars, QUANTIZE and lead included
    r.play(13);
    std::map<uint32_t, std::vector<Hit>> byCycle;
    for (const Hit& h : r.sink.hits) if (h.lane < 4 && h.tick < 12u * kBar) byCycle[h.tick / (4 * kBar)].push_back({h.tick % (4 * kBar), h.lane, h.vel, h.rank});
    CHECK(byCycle.size() == 3 && !byCycle[0].empty(), "three cycles with hits (%zu)", byCycle.size());
    for (auto& c : byCycle) CHECK(c.second == byCycle[0], "cycle %u repeats the first (%zu vs %zu hits)", c.first, c.second.size(), byCycle[0].size());
}

void testMuteAndEnergy() {
    Run r(play::makeWorldsFireflies);
    r.pj->sounds[0].mute = 1;
    r.play(2);
    CHECK(r.lane(0).empty() && count(r.sink, core::ProbeKind::Silenced, 0, (int)core::Why::Muted) > 0, "a muted lane's world candidates end as Silenced (Muted)");
    CHECK(!r.lane(1).empty(), "the other lanes play on");
    // Energy (P03, app/Energy.h): the world builders rest at Peak, so no rank is cut; a Ground resting at Ground cuts world hits of a higher rank (Silenced, BelowEnergy)
    int peak = 0;
    for (int l = 0; l < app::kLanes; ++l) peak += count(r.sink, core::ProbeKind::Silenced, l, (int)core::Why::BelowEnergy);
    CHECK(r.seq->energyLevel() == app::EN_PEAK && peak == 0, "resting at Peak every rank sounds (%d cut)", peak);
    Run p(play::makeWorldsFireflies);
    for (app::Ground& g : p.pj->grounds) g.rest = app::EN_GROUND;
    p.play(2);
    int below = 0;
    for (int l = 0; l < app::kLanes; ++l) below += count(p.sink, core::ProbeKind::Silenced, l, (int)core::Why::BelowEnergy);
    CHECK(p.seq->energyLevel() == app::EN_GROUND && below > 0, "at rest (Ground) the higher ranks are cut (%d)", below);
}

void testGhostSteps() {
    Run r(play::makeWorldsFireflies);
    r.play(4);
    const app::Ground& g = r.pj->grounds[0];
    const uint32_t lastStep = (uint32_t)r.tp.gstep;
    for (int l = 0; l < 8; ++l) {
        const int len = g.lanes[l].len;
        uint64_t want = 0;
        for (const Hit& h : r.lane(l))   // the world hits delivered in the lane's latest pass (its last `len` steps)
            if (h.tick / cap::kTicksPerStep + len > lastStep && (l != 7 || h.rank || h.tick % cap::kTicksPerStep)) want |= 1ull << ((h.tick / cap::kTicksPerStep) % (g.bars * cap::kStepsPerBar) % len);
        if (l == 4) want = 0;   // (steps are never ghosts)
        if (l == 7) continue;   // (BOTH: a world hit on one of its own steps is a ghost too; the filter above cannot tell them apart)
        CHECK(r.ghostAtEnd[l] == want, "lane %d ghost row %llx, want %llx", l, (unsigned long long)r.ghostAtEnd[l], (unsigned long long)want);
    }
}

void testWorldZero() {
    Run r(play::makeWorldsFireflies);
    std::vector<uint16_t> bar;
    r.play(1, 32, [&](Run& x) { bar.push_back(x.seq->zeroReading(0)); });
    CHECK(r.seq->zeroReading(2) == 65535, "world zero's ENERGY reads the full level (%u)", r.seq->zeroReading(2));
    int rises = 0;
    for (size_t k = 1; k < bar.size(); ++k) rises += bar[k] > bar[k - 1];
    CHECK(rises > 300, "BAR rises through the bar (%d rises)", rises);
    CHECK(r.seq->reading(0, 0) != 0 || r.seq->reading(0, 1) != 0, "slot A publishes Fireflies' readings");
}

// How run() shares the audio blocks out (app/WorldSlots.h): no World in a step's block, no more than a share of ticks in any other, twice that while a World
// catches up. With a QUANTIZE that sends both Worlds two steps ahead at once (1/4: 49 ticks a slot at PLAY), and with Worlds that wake in empty slots on a line.
void testABlocksShare() {
    for (const int what : {0, 1, 2}) {
        Run r(play::makeWorldsCoupled);
        app::Ground& g0 = r.pj->grounds[0];
        r.pj->swing = 0;   // (so a tick's sample is plain to work out)
        if (what == 1) for (app::WorldSetup& w : g0.worlds) { w.type = core::unit::Traffic; w.quantize = 100; w.grid = app::QG_4; }
        const core::UnitId a = g0.worlds[0].type, b = g0.worlds[1].type;
        if (what == 2) { g0.worlds[0].type = g0.worlds[1].type = core::kNoUnit; g0.worlds[0].quantize = 0; }
        int most = 0, steady = 0, withStep = 0;
        uint32_t had = 0;
        int32_t g = -1;
        const auto look = [&](Run& x) {
            if (what == 2 && x.tp.gstep == 8) { g0.worlds[0].type = a; g0.worlds[1].type = b; }
            uint32_t n = 0;
            for (int s = 0; s < cap::kWorldSlots; ++s) n += x.seq->worldTicks(s);
            const int ran = (int)(n - had);
            most = std::max(most, ran);
            if (x.tp.gstep > 24) steady = std::max(steady, ran);
            withStep += ran > 0 && x.tp.gstep != g;
            had = n; g = x.tp.gstep;
        };
        r.play(4, 32, look);
        using W = app::WorldSlots;
        CHECK(had > 1000 && most <= W::kShareTicks * W::kCatchUp && steady <= W::kShareTicks && withStep == 0,
              "scene %d: %d ticks in a block at most, %d once it runs, %d blocks of a step with a World (%u ticks)", what, most, steady, withStep, had);
        double late = 0;
        for (size_t k = 0; k < r.sink.hits.size(); ++k) late = std::max(late, (double)r.sink.at[k] - (double)r.sink.hits[k].tick * kRate * 60 / r.pj->bpm / (4 * cap::kTicksPerStep));
        CHECK(late <= (what == 1 ? 176 * cap::kWorldSlots : 64), "scene %d: a hit is %.0f frames late", what, late);
    }
}

// As many Worlds as a Ground holds, all of them busy: each hears a lane of the one before it. (Two of them are makeWorldsCoupled, near enough)
void makeFullHouse(app::Project& pj) {
    play::makeWorldsCoupled(pj);
    static const core::UnitId more[] = {core::unit::Traffic, core::unit::Aftershock};
    app::Ground& g = pj.grounds[0];
    for (int s = 2; s < cap::kWorldSlots; ++s) {
        play::setWorld(g, s, more[s % 2]);
        g.worlds[s].hear = (uint8_t)(s == 2 ? 2 : 5);   // B's first lane, then C's
        for (int c = 0; c < 2; ++c) play::tap(g, 5 + (s - 2) * 2 + c, s, c);
    }
}

// Coupled, every slot full, the home copies running (TEMP held): the notes of 60 BPM at 240, swung or not, and none of them later than the next block but one. With the
// World heard far ahead of its listener (QUANTIZE), and with no lead at all to hide a late tick in.
void testInOrderAndOnTime() {
    for (const int quantize : {100, 0}) {
        std::vector<Hit> slow;
        for (const auto [bpm, swing] : {std::pair{60, 0}, {240, 0}, {240, 50}}) {
            Run r(makeFullHouse);
            app::Ground& g = r.pj->grounds[0];
            r.pj->bpm = (uint16_t)bpm;
            r.pj->swing = (uint8_t)swing;
            g.worlds[0].quantize = (uint8_t)quantize;
            for (int s = 0; s < cap::kWorldSlots; ++s) {
                memcpy(r.tp.temp.worldHome[s], g.worlds[s].knobs, sizeof(g.worlds[s].knobs));
                r.tp.temp.worldHome[s][cap::kWorldKnobs] = g.worlds[s].mischief;
            }
            r.tp.temp.held = 1;
            r.tp.temp.worlds = (1u << cap::kWorldSlots) - 1;
            r.play(9);
            std::vector<Hit> v;
            double late = 0;
            for (size_t k = 0; k < r.sink.hits.size(); ++k) {
                const Hit& h = r.sink.hits[k];
                if (h.tick < 8u * kBar) v.push_back(h);
                if (!swing) late = std::max(late, (double)r.sink.at[k] - (double)h.tick * kRate * 60 / bpm / (4 * cap::kTicksPerStep));
            }
            std::sort(v.begin(), v.end());
            if (slow.empty()) slow = v;
            CHECK(v == slow && v.size() > 100, "QUANTIZE %d, %d BPM, SWING %d plays the notes of 60 BPM (%zu, %zu)", quantize, bpm, swing, v.size(), slow.size());
            CHECK(late <= 64, "QUANTIZE %d, %d BPM: a hit is %.0f frames late", quantize, bpm, late);
        }
    }
}

// A World hears each hit on its own tick from PLAY on, though the one it hears starts two steps ahead and QUANTIZE pulls its first hits back to the line:
// the listener waits for them, whatever room the first blocks have
void testListenerWaits() {
    uint32_t late = 0, heard = 0;
    for (uint32_t seed = 1; seed <= 12; ++seed) {
        Run r(play::makeWorldsCoupled);
        app::Ground& g = r.pj->grounds[0];
        g.worlds[0].seed = seed;
        g.worlds[0].quantize = 100;
        g.worlds[0].grid = app::QG_4;
        r.play(1);
        late += r.seq->heardLate();
        heard += (uint32_t)(r.lane(2).size() + r.lane(3).size() + r.lane(4).size());
    }
    CHECK(late == 0 && heard > 12, "%u hits heard late (%u answers)", late, heard);
}

// TEMP let go of on the World heard only: its listener, left alone, hears the home copy from the landing on, each hit on its own tick
void testHeardAfterTemp() {
    uint32_t late = 0, blocks = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        Run r(play::makeWorldsCoupled);
        app::WorldSetup& w = r.pj->grounds[0].worlds[0];
        r.pj->bpm = 240;
        w.seed = seed;
        w.quantize = 0;
        const app::WorldSetup home = w;
        r.play(4, 32, [&](Run& x) {
            app::TempLog& t = x.tp.temp;
            if (x.tp.gstep == 10 && !t.held) {
                memcpy(t.worldHome[0], home.knobs, sizeof(home.knobs));
                t.worldHome[0][cap::kWorldKnobs] = home.mischief;
                for (uint8_t& k : w.knobs) k = (uint8_t)((k + 50) % 128);
                t.held = 1;
                t.worlds = 1;
            } else if (x.tp.gstep == 25 && t.held) {
                w = home;
                t.held = 0;
                t.posted = t.posted + 1;
                x.tp.landings.push(core::Landing{core::LandKind::TempRelease, core::LandGrid::Step, 0, 0, t.posted});
                late -= x.seq->heardLate();
            }
            ++blocks;
        });
        late += r.seq->heardLate();
    }
    CHECK(late == 0 && blocks > 1000, "%u hits heard late after TEMP", late);
}

// Worlds to pitch (H05, design 14.4): Sandpile's values (a column across the pile) walk a KEY lane through the scale and a CHORD lane through the
// chord, within RANGE of BASE; RANGE 0 plays BASE; FREE stays the root; a borrowed slot changes the chord; STRAY moves a note one notch, never
// further; REACH widens RANGE while FILL is held; the notes do not depend on the audio block size.
constexpr int kKeyA = 9, kMinor = 2, kRootA3 = 57;
int g_stray = 0, g_borrow = 0, g_sampler = 0;
void makePitched(app::Project& pj) {
    play::makeWorldsSandpile(pj);
    pj.key = kKeyA;
    pj.scale = kMinor;
    app::Ground& g = pj.grounds[0];
    g.prog.slots[0].degree = 3;   // iv: D minor (borrowed: D major)
    g.prog.slots[0].flags = g_borrow ? app::kSlotBorrow : 0;
    const app::Follow f[4] = {app::Follow::Key, app::Follow::Chord, app::Follow::Free, app::Follow::Key};
    const int range[4] = {4, 3, 4, 0};
    g.lanes[1].channel = 0;   // KEY and CHORD hear the same hits (channel 0, the busiest)
    for (int l = 0; l < 4; ++l) {
        app::LaneHead& h = g.lanes[l];
        h.pitch = (uint8_t)f[l];
        h.root = kRootA3;
        h.base = l == 3 ? 2 : 0;
        h.range = (uint8_t)range[l];
        h.stray = (uint8_t)g_stray;
        if (g_sampler) pj.sounds[l].engine = core::unit::Sampler;
    }
}
bool inSet(int note, const std::vector<int>& allowed) { return std::find(allowed.begin(), allowed.end(), note) != allowed.end(); }
std::vector<int> keyNotes(int lo, int hi) {   // A minor degrees lo..hi from A3
    std::vector<int> v;
    for (int d = lo; d <= hi; ++d) v.push_back(app::degreeNote(kRootA3, kMinor, d));
    return v;
}
std::vector<int> chordNotes(int lo, int hi, int scale) {   // tones lo..hi of the iv chord of `scale`, rooted on D4
    int iv[app::kMaxChordNotes];
    const int n = app::diatonicChord(scale, 3, app::kTriad, iv);
    std::vector<int> v;
    for (int t = lo; t <= hi; ++t) v.push_back(app::degreeNote(kRootA3, kMinor, 3) + app::chordTone(iv, n, t));
    return v;
}
int distinct(std::vector<int> v) { std::sort(v.begin(), v.end()); return (int)(std::unique(v.begin(), v.end()) - v.begin()); }

void testWorldPitch() {
    CHECK(app::hitNotch(0, 2, 3) == -1 && app::hitNotch(127, 2, 3) == 5 && app::hitNotch(64, 2, 3) == 2 && app::hitNotch(99, 5, 0) == 5,
          "hitNotch ends and middle");
    CHECK(app::laneTonic(57, 9) == 57 && app::laneTonic(60, 9) == 57 && app::laneTonic(56, 9) == 45, "laneTonic: the key at or below the root");
    g_stray = g_borrow = 0;
    Run r(makePitched);
    r.play(8, 32);
    const std::vector<int> key = r.pitches(0), chord = r.pitches(1), free = r.pitches(2), pinned = r.pitches(3);
    CHECK(key.size() > 20 && chord.size() == key.size() && !free.empty() && !pinned.empty(), "lanes play (%zu %zu %zu %zu)", key.size(), chord.size(),
          free.size(), pinned.size());
    const std::vector<int> keyOk = keyNotes(-4, 4), chordOk = chordNotes(-3, 3, kMinor);
    int bad = 0;
    for (int n : key) bad += !inSet(n, keyOk);
    CHECK(bad == 0 && distinct(key) >= 3, "KEY lane: %d notes off A minor within 4 degrees of A3, %d distinct", bad, distinct(key));
    bad = 0;
    for (int n : chord) bad += !inSet(n, chordOk);
    CHECK(bad == 0 && distinct(chord) >= 3, "CHORD lane: %d notes off Dm's tones within 3 of D4, %d distinct", bad, distinct(chord));
    CHECK(distinct(free) == 1 && free[0] == kRootA3, "FREE lane plays its root (%d)", free[0]);
    CHECK(distinct(pinned) == 1 && pinned[0] == app::degreeNote(kRootA3, kMinor, 2), "RANGE 0 plays BASE (%d)", pinned[0]);

    Run b(makePitched);   // the same run in blocks of 128: the same notes
    b.play(8, 128);
    CHECK(b.pitches(0) == key && b.pitches(1) == chord, "notes depend on the block size");

    g_sampler = 1;   // C11b: on sampler lanes the same hits play the same notes as semitones over the tonic (A3); FREE plays the sample as it is
    Run smp(makePitched);
    smp.play(8, 32);
    std::vector<int> keyS = key, chordS = chord;
    for (int& n : keyS) n -= kRootA3;
    for (int& n : chordS) n -= kRootA3;
    CHECK(smp.pitches(0) == keyS && smp.pitches(1) == chordS && distinct(smp.pitches(2)) == 1 && smp.pitches(2)[0] == 0,
          "sampler lanes: KEY %zu, CHORD %zu notes not the synth's less the tonic, or FREE not 0", smp.pitches(0).size(), smp.pitches(1).size());
    g_sampler = 0;

    g_borrow = 1;   // a borrowed iv in A minor is D major: F# where F was
    Run m(makePitched);
    m.play(8, 32);
    const std::vector<int> majOk = chordNotes(-3, 3, app::parallelScale(kMinor));
    bad = 0;
    int sharp = 0;
    for (int n : m.pitches(1)) { bad += !inSet(n, majOk); sharp += app::mod(n, 12) == 6; }
    CHECK(bad == 0 && sharp > 0, "borrowed: %d notes off D major's tones, %d F#", bad, sharp);
    g_borrow = 0;

    g_stray = 100;   // every note strays: one notch off a note the rule allows, never further
    Run s(makePitched);
    s.play(8, 32);
    int far = 0, off = 0;
    for (int n : s.pitches(0)) { far += !inSet(n - 1, keyOk) && !inSet(n + 1, keyOk); off += !app::scaleHas(kMinor, app::mod(n - kKeyA, 12)); }
    CHECK(far == 0 && off > 0, "KEY strays a semitone: %d further, %d out of key", far, off);
    const std::vector<int> wide = chordNotes(-4, 4, kMinor);   // a CHORD stray is the next scale note: between two chord tones
    far = 0;
    for (int n : s.pitches(1)) {
        const bool scaleNote = app::scaleHas(kMinor, app::mod(n - kKeyA, 12));
        bool near = false;
        for (int c : chordOk) near |= std::abs(n - c) <= 2 && n != c;
        far += !(scaleNote && near && !inSet(n, wide));
    }
    CHECK(far == 0, "CHORD strays to a passing scale note: %d not", far);
    int marks = 0, wrong = 0;   // every stray is marked in the trace, with the note it left and how far it moved
    for (const core::ProbeEvent& e : s.sink.probes) {
        if (e.kind != core::ProbeKind::Stray) continue;
        ++marks;
        const int moved = (int8_t)e.b;
        wrong += e.a == 1 ? !(moved != 0 && std::abs(moved) <= 2 && inSet(e.c, chordOk))
               : e.a == 0 || e.a == 3 ? !(std::abs(moved) == 1 && inSet(e.c, e.a ? keyNotes(2, 2) : keyOk)) : 1;   // (FREE lane 2 never strays)
    }
    const size_t strayed = s.pitches(0).size() + s.pitches(1).size() + s.pitches(3).size();
    CHECK(marks == (int)strayed && wrong == 0, "stray marks: %d for %zu notes, %d wrong", marks, strayed, wrong);
    Run s2(makePitched);
    s2.play(8, 128);
    CHECK(s2.pitches(0) == s.pitches(0), "strays repeat (the run seed, the hit's tick)");
    g_stray = 0;
}

}   // namespace

void testHeardStepsOnTime() {
    // X03b: a slot running ahead (QUANTIZE: lead) hears a step lane's hits on their own ticks, the step heard a step before its line, not late by
    // the lead. Aftershock on B (snapped, so it runs ahead) hears lane 10's steps, a few of them off the line (timing offsets) and one by chance.
    for (int q : {0, 1}) {
        Run r(play::makeWorldsCoupled);
        {
            app::Ground& g = r.pj->grounds[0];
            g.worlds[0].type = core::kNoUnit;
            g.worlds[1].hear = 9;
            g.worlds[1].quantize = (uint8_t)(q ? 64 : 0);
            g.worlds[1].grid = app::QG_8;   // (lead: half an 8th, a step)
            app::setSource(g.lanes[9], app::SRC_STEPS);
            g.lanes[9].len = 16;
            for (int i = 0; i < 16; ++i) {
                app::StepCore& st = app::stepAt(g, 9, i);
                app::setStepOn(st, i % 2 == 0);
                st.prob = i == 6 ? 50 : 100;
                st.micro = (int8_t)(i == 4 ? 5 : 0);
            }
        }
        r.play(4);
        CHECK(r.seq->heardLate() == 0, "quantize %d: every heard step arrives on its own tick (%u late)", q, r.seq->heardLate());
    }
}

// A key played by hand on the lane a world follows (C2): the world answers it, from its next tick on. Lane 10 has no steps, so all it hears is the hand.
void testHandHeard() {
    const auto setup = [](app::Project& pj, uint8_t quantize) {
        app::Ground& g = pj.grounds[0];
        g.worlds[0].type = core::kNoUnit;
        for (int l = 0; l < 2; ++l) app::setSource(g.lanes[l], app::SRC_STEPS);
        g.worlds[1].hear = 9;
        g.worlds[1].quantize = quantize;
        g.worlds[1].grid = app::QG_8;
    };
    const auto played = [&](Run& r, int lane, int at) {   // one hit of `lane`, as step `at` plays (-1: none)
        bool done = false;
        r.play(2, 32, [&](Run& x) { if (!done && at >= 0 && x.tp.gstep == at) { done = true; x.tp.live.push(app::LiveHit{(uint8_t)lane, 100}); } });
        return worldHitsOf(r, 2, 4);
    };
    for (uint8_t q : {0, 100}) {
        Run none(play::makeWorldsCoupled), hand(play::makeWorldsCoupled), other(play::makeWorldsCoupled);
        for (Run* r : {&none, &hand, &other}) setup(*r->pj, q);
        const auto a = played(none, 9, -1), b = played(hand, 9, 5), c = played(other, 8, 5);
        CHECK(a.empty() && c.empty(), "nobody plays the lane it hears: silence (%zu, %zu)", a.size(), c.size());
        CHECK(!b.empty() && b.front().first >= 5u * cap::kTicksPerStep, "QUANTIZE %d: a key on that lane is answered (%zu hits)", q, b.size());
        if (q) for (const auto& h : b) CHECK(h.first % (2 * cap::kTicksPerStep) == 0, "on its grid: tick %u", h.first);
    }
}

// A lane goes into a World, or comes out, on a bar line, whenever it was asked: up to there it plays as if it never would, from there as if it
// always had, so beat 1 sounds once. Each run asks at another place of the second bar; a World that runs ahead of the clock (QUANTIZE) too.
void testLaneTurnsOnTheBar() {
    constexpr int kLane = 8;
    static int quantize, asSteps, source, lean;
    void (*const build)(app::Project&) = [](app::Project& pj) {
        app::makeNewProject(pj);
        app::Ground& g = pj.grounds[0];
        g.rest = app::EN_PEAK;
        play::setWorld(g, 0, core::unit::Fireflies, (uint8_t)quantize, app::QG_8);
        play::tap(g, 0, 0, 1);   // (keeps the World going)
        play::tap(g, kLane, 0, 0);
        play::steps(g, kLane, 1);
        app::stepAt(g, kLane, 5).micro = -8;
        app::LaneHead& h = g.lanes[kLane];
        app::setSource(h, (uint8_t)source);
        if (source == app::SRC_EUCLID) h.euK = 5;
        if (source == app::SRC_PHRASE) {
            app::Phrase& ph = pj.phrases[0];
            ph.id = app::kOwnPhraseId0; ph.len = 12;
            for (int i = 0; i < 12; i += 5) { app::freshStep(ph.steps[i], app::kGatePerStep); app::setStepOn(ph.steps[i], true); }
            h.phrase = ph.id; h.len = ph.len;
        }
        if (source == app::SRC_FOLLOW) { h.follow = 2; app::setSource(g.lanes[2], app::SRC_STEPS); g.lanes[2].len = 16; for (int i = 0; i < 16; ++i) app::setStepOn(app::stepAt(g, 2, i), i % 3 == 0); }
        h.lean = (int8_t)lean;
        h.over = !asSteps;
    };
    for (const int src : {app::SRC_STEPS, app::SRC_EUCLID, app::SRC_PHRASE, app::SRC_FOLLOW}) for (lean = 0; lean >= -20; lean -= 20) for (quantize = 0; quantize <= 100; quantize += 50) {
        source = src;
        std::vector<Hit> whole[2];
        for (asSteps = 0; asSteps < 2; ++asSteps) { Run r(build); r.play(5); whole[asSteps] = r.lane(kLane); std::sort(whole[asSteps].begin(), whole[asSteps].end()); }
        CHECK(whole[0] != whole[1] && !whole[0].empty() && !whole[1].empty(), "source %d: the World plays otherwise than the lane's own", source);
        for (asSteps = 0; asSteps < 2; ++asSteps)
            for (int at = 0; at < kBar; at += 13) {
                Run r(build);
                const uint64_t frame = (uint64_t)(kBar + at) * kRate * 60 / (uint64_t)(r.pj->bpm * 4 * cap::kTicksPerStep);
                uint64_t f = 0;
                bool asked = false, waited = false;
                r.play(5, 32, [&](Run& now) {
                    if (!asked && f >= frame) { now.pj->grounds[0].lanes[kLane].over = asSteps != 0; asked = true; waited = app::seatWaits(*now.pj, now.tp, kLane); }
                    f += 32;
                });
                CHECK(waited && !app::seatWaits(*r.pj, r.tp, kLane), "asked at tick %d of the bar: it waits, then it is there", at);
                std::vector<Hit> have = r.lane(kLane);
                std::sort(have.begin(), have.end());
                bool one = false;
                for (int line = 2; line <= 3 && !one; ++line) {
                    std::vector<Hit> want;
                    for (const Hit& h : whole[asSteps]) if (h.tick < (uint32_t)(line * kBar)) want.push_back(h);
                    for (const Hit& h : whole[!asSteps]) if (h.tick >= (uint32_t)(line * kBar)) want.push_back(h);
                    one = have == want;
                }
                CHECK(one, "source %d, LEAN %d, QUANTIZE %d, %s, asked at tick %d of the bar: the change is on no one bar line", source, lean, quantize, asSteps ? "into the World" : "out of it", at);
            }
    }
}

// Lanes tapped in and out while the sine key is held wait for it, over bar lines too, and turn together on the first line after it is let go. One put
// back as it was before that never moves.
void testHeldLanesTurnTogether() {
    Run r(play::makeWorldsFireflies);
    app::Ground& g = r.pj->grounds[0];
    const auto bars = [&](int b) { return (uint64_t)b * 16 * kRate * 60 / r.pj->bpm / 4 + kRate / 8; };
    uint64_t f = 0;
    int firstOut[2] = {-1, -1};
    r.play(7, 32, [&](Run& now) {
        const auto at = [&](int bar) { return f >= bars(bar) && f < bars(bar) + 32; };
        if (at(1)) { now.tp.seatsHeld = 1; g.lanes[1].over = 0; g.lanes[3].over = 0; }
        if (at(2)) g.lanes[2].over = 0;
        if (at(3)) g.lanes[3].over = 1;
        if (at(4)) now.tp.seatsHeld = 0;
        for (int l = 1; l <= 2; ++l) if (firstOut[l - 1] < 0 && !now.tp.seat[l]) firstOut[l - 1] = now.tp.gstep;
        CHECK(now.tp.gstep < 0 || now.tp.seat[3], "the lane put back never leaves its World");
        f += 32;
    });
    CHECK(firstOut[0] == 5 * cap::kStepsPerBar && firstOut[1] == firstOut[0], "held over bars 2 to 5: out on steps %d and %d", firstOut[0], firstOut[1]);
}

// Three Worlds hear three lanes of the first, whose hits are made far ahead (QUANTIZE): the ring of heard hits has room to spare, with TEMP held as well
void testHeardRing() {
    int most = 0;
    for (const core::UnitId heard : {core::unit::Fireflies, core::unit::Sandpile, core::unit::Tombola}) for (const int quantize : {50, 100}) for (const bool temp : {false, true}) for (uint32_t seed = 1; seed <= 4; ++seed) {
        Run r(makeFullHouse);
        app::Ground& g = r.pj->grounds[0];
        g.rest = app::EN_PEAK;
        r.pj->bpm = 240;
        play::setWorld(g, 0, heard, (uint8_t)quantize, app::QG_4);
        g.worlds[0].seed = seed;
        for (uint8_t& k : g.worlds[0].knobs) k = 127;
        for (int c = 0; c < 3; ++c) play::tap(g, c, 0, c);
        for (int s = 1; s < cap::kWorldSlots; ++s) {
            play::setWorld(g, s, core::unit::Aftershock);
            g.worlds[s].hear = (uint8_t)(s - 1);
            play::tap(g, 2 + s * 2, s, 0);
        }
        if (temp) {
            memcpy(r.tp.temp.worldHome[0], g.worlds[0].knobs, sizeof(g.worlds[0].knobs));
            r.tp.temp.worldHome[0][cap::kWorldKnobs] = g.worlds[0].mischief;
            r.tp.temp.held = 1;
            r.tp.temp.worlds = 1;
        }
        r.play(8, 32, [&](Run& x) { most = std::max(most, x.seq->heardWaiting()); });
    }
    CHECK(most > 4 && most <= 28, "%d hits wait to be heard at once, in a ring of 32", most);
    printf("world lanes: %d hits wait to be heard at most\n", most);
}

int main() {
    testHeardRing();
    testHeldLanesTurnTogether();
    testTapsAndCombine();
    testLaneTurnsOnTheBar();
    testOwnPatternUnderneath();
    testBlockSizeInvariance();
    testQuantizeAndCoupling();
    testNeverHearsItself();
    testCycle();
    testMuteAndEnergy();
    testGhostSteps();
    testWorldZero();
    testABlocksShare();
    testInOrderAndOnTime();
    testListenerWaits();
    testHeardAfterTemp();
    testWorldPitch();
    testHeardStepsOnTime();
    testHandHeard();
    printf("world lanes: %d failed\n", fails);
    return fails ? 1 : 0;
}
