// The sequencer's step side on the v10 model (X03b, #137), on the sequencer alone (no UI, no audio): a step's pass conditions (FIRST, A of B,
// counted on the lane's own passes since its Ground landed), FOLLOW lanes (a target's hits on another sound, chains resolved, loops silent, a
// muted follower silenced and traced), and a full queue making room by rank (C1 rule 4) without losing an end.
//   ctest --test-dir tests/build -R steps
#include <stdio.h>

#include <algorithm>
#include <cmath>

#include <map>
#include <set>
#include <tuple>
#include <vector>

#include "WorldProjects.h"
#include "app/Binding.h"
#include "app/Accent.h"
#include "app/Sequencer.h"
#include "app/Transport.h"
#include "core/NoteEvent.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kBar = core::kTicksPerBar;
constexpr int kStep = cap::kTicksPerStep;

struct Hit {
    uint32_t tick;
    int lane, vel, pitch, rank;
};

struct Sink : app::NoteSink {
    std::vector<Hit> hits;
    std::vector<core::ProbeEvent> probes;
    std::set<int32_t> open;        // started, not ended yet
    uint64_t lastAt = 0, now = 0;  // (the block's start sample + offset: delivery must never go back in time)
    bool backwards = false;
    int32_t n = 0;
    void at(int offset) {
        const uint64_t t = now + (uint64_t)offset;
        if (t < lastAt) backwards = true;
        lastAt = t;
    }
    int32_t noteOn(const app::NoteStart& s, int offset) override {
        at(offset);
        starts.push_back(now + (uint64_t)offset);
        std::vector<int16_t> v;
        if (s.ahead != app::NoteStart::kNoAhead) {
            ++byHandle;
            if (s.ahead < slots && held[s.ahead].refs) for (int k = 0; k < held[s.ahead].n; ++k) v.push_back(held[s.ahead].l[k].value);
            releaseAhead(s.ahead);
        }
        got.push_back(v);
        hits.push_back({s.tick, s.lane, (int)(s.vel01 * 127.0f + 0.5f), s.pitch, s.rank});
        open.insert(n);
        return n++;
    }
    std::vector<uint64_t> starts;   // each note-on's sample
    // reserveAhead (X03b): a ring of `slots` lock sets, shared by a lane's starts with the same locks; a start's locks as noteOn got them
    struct Held { int refs = 0, lane = 0, n = 0; app::Lock l[app::kLocksPerStep]; };
    Held held[8];
    int slots = 0, byHandle = 0;
    std::vector<std::vector<int16_t>> got;   // per note-on: the lock values it named by handle
    uint8_t reserveAhead(int lane, const app::Lock* l, int n) override {
        int free = -1;
        for (int i = 0; i < slots; ++i) {
            Held& h = held[i];
            if (!h.refs) { if (free < 0) free = i; continue; }
            bool same = h.lane == lane && h.n == n;
            for (int k = 0; same && k < n; ++k) same = h.l[k].key == l[k].key && h.l[k].value == l[k].value;
            if (same) { ++h.refs; return (uint8_t)i; }
        }
        if (free < 0) return app::NoteStart::kNoAhead;
        held[free].refs = 1;
        held[free].lane = lane;
        held[free].n = n;
        for (int k = 0; k < n; ++k) held[free].l[k] = l[k];
        return (uint8_t)free;
    }
    void releaseAhead(uint8_t h) override { if (h < 8 && held[h].refs) --held[h].refs; }
    int heldRefs() const { int r = 0; for (const Held& h : held) r += h.refs; return r; }
    std::map<int32_t, uint64_t> ends;   // each note's end
    void noteOff(int, int32_t h, int offset) override { at(offset); open.erase(h); ends[h] = now + (uint64_t)offset; }
    static void probe(void* ctx, const core::ProbeEvent& e) { static_cast<Sink*>(ctx)->probes.push_back(e); }
};

struct Run {
    app::Project* pj = new app::Project;
    app::Transport tp;
    Sink sink;
    app::Sequencer* seq;
    uint32_t limit = ~0u;   // hits and probes at or past this tick are the next bar's (the last block may reach into it)
    template <class B> explicit Run(B build) {
        build(*pj);
        seq = new app::Sequencer(*pj, tp, sink);
        seq->setSampleRate(kRate);
        seq->setProbe(Sink::probe, &sink);
    }
    ~Run() { delete seq; delete pj; }
    // PLAY, then `bars` bars in blocks of `block` frames; `each(bar)` runs before every block
    template <class F> void play(int bars, int block, F each) {
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
        limit = (uint32_t)bars * kBar;
        const uint64_t perBar = (uint64_t)16 * kRate * 60 / pj->bpm / 4;
        for (uint64_t f = 0; f < bars * perBar; f += block) {
            each((int)(f / perBar));
            sink.now = f;
            seq->process(block, (uint32_t)(f * 1000 / kRate));
        }
    }
    void play(int bars, int block = 32) { play(bars, block, [](int) {}); }
    std::vector<uint32_t> ticks(int lane) const {
        std::vector<uint32_t> v;
        for (const Hit& h : sink.hits) if (h.lane == lane && h.tick < limit) v.push_back(h.tick);
        return v;
    }
    int count(core::ProbeKind k, int lane, int origin, int why = -1) const {
        int c = 0;
        for (const core::ProbeEvent& e : sink.probes)
            if (e.kind == k && e.a == lane && e.b == origin && (why < 0 || e.c == why) && e.tick < limit) ++c;
        return c;
    }
};

// The new project with every lane's steps off, Ground 0 one bar long
void blank(app::Project& pj) {
    app::makeNewProject(pj);
    pj.scale = 0;   // chromatic: a follower's pitch is the target's moved by the roots' difference
    for (app::Ground& g : pj.grounds)
        for (int l = 0; l < app::kLanes; ++l) {
            app::setSource(g.lanes[l], app::SRC_STEPS);
            g.lanes[l].arp.mode = 0;
            for (int i = 0; i < cap::kMaxSteps; ++i) app::setStepOn(app::stepAt(g, l, i), false);
        }
    pj.grounds[0].bars = 1;
}

void on(app::Ground& g, int lane, int step, uint8_t cond = app::COND_ALWAYS) {
    app::StepCore& s = app::stepAt(g, lane, step);
    app::setStepOn(s, true);
    s.prob = 100;
    s.micro = 0;
    s.cond = cond;
}

std::vector<uint32_t> at(std::initializer_list<uint32_t> t) { return std::vector<uint32_t>(t); }

void conditionTests() {
    Run r([](app::Project& pj) {
        blank(pj);
        app::Ground& g = pj.grounds[0];
        g.lanes[0].len = 4;  on(g, 0, 0, app::COND_FIRST);          // four passes a bar: only the very first
        g.lanes[1].len = 16; on(g, 1, 0, app::condAofB(2, 3));      // one pass a bar: the 2nd of every 3
        g.lanes[2].len = 4;  on(g, 2, 0, app::condAofB(1, 2));      // passes counted on across the bar line: 0, 8 in every bar
        g.lanes[3].len = 16; on(g, 3, 0);                           // a plain step: every bar
    });
    r.play(7);
    CHECK(r.ticks(0) == at({0}), "FIRST plays once, on the lane's first pass (%zu hits)", r.ticks(0).size());
    CHECK(r.ticks(1) == at({1u * kBar, 4u * kBar}), "2 of 3 plays on passes 1 and 4 (%zu hits)", r.ticks(1).size());
    std::vector<uint32_t> half;
    for (uint32_t b = 0; b < 7; ++b) { half.push_back(b * kBar); half.push_back(b * kBar + 8 * kStep); }
    CHECK(r.ticks(2) == half, "1 of 2 on a 4-step lane: every other pass, counted on across bars (%zu hits)", r.ticks(2).size());
    CHECK(r.ticks(3).size() == 7, "an unconditional step is untouched");
    const int cond = (int)core::Why::Condition, step = (int)core::Origin::Step;
    CHECK(r.count(core::ProbeKind::Silenced, 0, step, cond) == 7 * 4 - 1, "every pass FIRST skips is traced as Condition");
    CHECK(r.count(core::ProbeKind::Silenced, 1, step, cond) == 5, "and A of B's");

    // a Ground that lands starts its passes again: FIRST plays on its first pass
    Run q([](app::Project& pj) {
        blank(pj);
        for (int gi = 0; gi < 2; ++gi) { pj.grounds[gi].bars = 1; pj.grounds[gi].lanes[0].len = 16; on(pj.grounds[gi], 0, 0, app::COND_FIRST); }
    });
    q.play(4, 32, [&](int bar) { if (bar == 1 && q.tp.nextPat < 0 && q.tp.pat == 0) q.tp.nextPat = 1; });
    CHECK(q.ticks(0) == at({0, 2u * kBar}), "FIRST again on the Ground that landed (bar 2), not on the old one's second pass (%zu hits)", q.ticks(0).size());
}

// A note may last bars: gate 127 is 127 32nds of a step, from 128 each is a whole step (app::gateLen), 64 at most
void gateTests() {
    CHECK(app::gateOf(100) == 100 && app::gateOf(160) == 129 && app::gateLen(app::gateOf(5 * 32 + 10)) == 5 * 32 && app::gateOf(9999) == app::lim::kGate.hi, "a length to its nearest gate");
    Run r([](app::Project& pj) {
        blank(pj);
        app::Ground& g = pj.grounds[0];
        const int len[] = {1, 4, 5, 24, 64};
        for (int l = 0; l < 5; ++l) { g.lanes[l].len = 64; on(g, l, 0); app::stepAt(g, l, 0).gate = app::gateOf(len[l] * app::kGatePerStep); }
        g.bars = 4;
    });
    r.play(9);
    const double step = kRate * 60.0 / r.pj->bpm / 4;
    for (size_t i = 0; i < r.sink.hits.size(); ++i) {
        const Hit& h = r.sink.hits[i];
        if (h.tick >= 4 * kBar) continue;
        const int want[] = {1, 4, 5, 24, 64};
        const double held = (double)(r.sink.ends[(int32_t)i] - r.sink.starts[i]) / step;
        CHECK(fabs(held - want[h.lane]) < 0.3, "lane %d: held %.2f steps, not %d", h.lane, held, want[h.lane]);
    }
    CHECK(r.ticks(4) == at({0, 4u * kBar, 8u * kBar}), "a note of four bars, then the next (%zu hits)", r.ticks(4).size());
    Run q([](app::Project& pj) {   // ten lanes that hold every step for four bars: more ends than the queue has slots
        blank(pj);
        for (int l = 0; l < app::kLanes; ++l)
            for (int i = 0; i < 16; ++i) { on(pj.grounds[0], l, i); app::stepAt(pj.grounds[0], l, i).gate = app::lim::kGate.hi; }
    });
    q.play(5);
    for (int l = 0; l < app::kLanes; ++l) CHECK(q.ticks(l).size() == 5 * 16, "lane %d: every hit starts, the notes held longest go (%zu)", l, q.ticks(l).size());
}

// A lane key's note on a lane that holds: it ends when the key is up, a step after its start at the soonest, playing or stopped
void keyTests() {
    for (const bool playing : {false, true}) {
        Run r([](app::Project& pj) { blank(pj); });
        const double step = kRate * 60.0 / r.pj->bpm / 4;
        r.tp.playing = playing;
        r.tp.playGen = r.tp.playGen + 1;
        const auto key = [&](uint8_t k, bool up) { app::LiveHit h{2, 100, 0, 0, 0}; h.key = k; h.up = up; r.tp.live.push(h); };
        for (int b = 0; b < (int)(40 * step / 32); ++b) {
            const int s = (int)(b * 32 / step), was = (int)((b - 1) * 32 / step);
            if (b && s != was) {
                if (s == 2) key(4, false);
                if (s == 4) key(5, false);
                if (s == 9) key(4, true);
                if (s == 16) key(5, true);
                if (s == 20) { key(4, false); key(4, true); }   // a tap
                if (s == 22) key(4, false);                      // and the same key again, held
                if (s == 30) key(4, true);
            }
            r.sink.now = (uint64_t)b * 32;
            r.seq->process(32, (uint32_t)(b * 32000ull / kRate));
        }
        const double want[] = {7, 12, 1, 8};
        CHECK(r.sink.hits.size() == 4 && r.sink.open.empty(), "four notes, none left on (%zu, %zu)", r.sink.hits.size(), r.sink.open.size());
        for (size_t i = 0; i < 4 && i < r.sink.hits.size(); ++i) {
            const double held = (double)(r.sink.ends[(int32_t)i] - r.sink.starts[i]) / step;
            CHECK(fabs(held - want[i]) < 0.1, "%s: note %zu held %.2f steps, not %.0f", playing ? "playing" : "stopped", i, held, want[i]);
        }
    }
}

// STOP: a short gate completes, a long one is let go within four steps
void stopTests() {
    Run r([](app::Project& pj) {
        blank(pj);
        for (int li : {2, 3}) {
            app::StepCore& st = app::stepAt(pj.grounds[0], li, 0);
            app::setStepOn(st, true);
            st.gate = app::gateOf((li == 2 ? 64 : 3) * app::kGatePerStep);
        }
    });
    const double step = kRate * 60.0 / r.pj->bpm / 4;
    r.tp.playing = true;
    r.tp.playGen = r.tp.playGen + 1;
    for (int b = 0; b < (int)(12 * step / 32); ++b) {
        if (b * 32 >= 2 * step) r.tp.playing = false;
        r.sink.now = (uint64_t)b * 32;
        r.seq->process(32, (uint32_t)(b * 32000ull / kRate));
    }
    CHECK(r.sink.hits.size() == 2 && r.sink.open.empty(), "both notes end after STOP (%zu, %zu left on)", r.sink.hits.size(), r.sink.open.size());
    double longest = 0, shortest = 99;
    for (size_t i = 0; i < r.sink.hits.size(); ++i) {
        const double held = (double)(r.sink.ends[(int32_t)i] - r.sink.starts[i]) / step;
        longest = std::max(longest, held);
        shortest = std::min(shortest, held);
    }
    CHECK(fabs(longest - 6) < 0.1 && fabs(shortest - 3) < 0.2, "64 steps end 4 after STOP at 2, and 3 steps in full: %.2f, %.2f", longest, shortest);
}

void followTests() {
    Run r([](app::Project& pj) {
        blank(pj);
        app::Ground& g = pj.grounds[0];
        g.lanes[3].root = 48;
        for (int i = 0; i < 16; i += 4) on(g, 3, i);
        app::setStepNotch(pj, g, 3, 4, 7);
        app::stepAt(g, 3, 8).vel = 50;
        app::setSource(g.lanes[5], app::SRC_FOLLOW); g.lanes[5].follow = 3; g.lanes[5].root = 60;
        app::setSource(g.lanes[6], app::SRC_FOLLOW); g.lanes[6].follow = 5; g.lanes[6].root = 36;   // a chain: 6 follows 5 follows 3
        on(g, 6, 2);                                                                       // its own steps are not read
        app::setSource(g.lanes[7], app::SRC_FOLLOW); g.lanes[7].follow = 8;
        app::setSource(g.lanes[8], app::SRC_FOLLOW); g.lanes[8].follow = 7;                        // a loop: nothing to follow
        app::setSource(g.lanes[9], app::SRC_FOLLOW); g.lanes[9].follow = 9;                        // itself: nothing
        pj.sounds[4].mute = 1;
        app::setSource(g.lanes[4], app::SRC_FOLLOW); g.lanes[4].follow = 3;                        // a muted follower
    });
    r.play(2);
    std::map<uint32_t, Hit> t3, t5, t6;
    for (const Hit& h : r.sink.hits) if (h.tick < r.limit && (h.lane == 3 || h.lane == 5 || h.lane == 6)) (h.lane == 3 ? t3 : h.lane == 5 ? t5 : t6)[h.tick] = h;
    CHECK(t3.size() == 8 && t5.size() == 8 && t6.size() == 8, "the follower and the chain play every hit (%zu %zu %zu)", t3.size(), t5.size(), t6.size());
    bool same = true;
    for (const auto& kv : t3) {
        const Hit& a = kv.second;
        const auto b = t5.find(kv.first), c = t6.find(kv.first);
        same = same && b != t5.end() && c != t6.end() && b->second.vel == a.vel && c->second.vel == a.vel
               && b->second.pitch == a.pitch + 12 && c->second.pitch == a.pitch - 12;
    }
    CHECK(same, "on the target's ticks and velocities, each from its own root");
    CHECK(r.ticks(7).empty() && r.ticks(8).empty() && r.ticks(9).empty(), "a loop of FOLLOWs, or a lane following itself, plays nothing");
    CHECK(r.ticks(4).empty(), "a muted follower plays nothing");
    const int follow = (int)core::Origin::Follow;
    CHECK(r.count(core::ProbeKind::Hit, 5, follow) == 8 && r.count(core::ProbeKind::Hit, 6, follow) == 8, "a follower's hits are traced as Follow");
    CHECK(r.count(core::ProbeKind::Silenced, 4, follow, (int)core::Why::Muted) == 8, "the muted follower's are traced as Muted");

    // a lane following a world lane gets its hits too (rank and all)
    Run w([](app::Project& pj) {
        play::makeWorldsFireflies(pj);
        app::Ground& g = pj.grounds[0];
        app::setSource(g.lanes[9], app::SRC_FOLLOW);
        g.lanes[9].follow = 0;
    });
    w.play(2);
    std::vector<std::pair<uint32_t, int>> a, b;
    for (const Hit& h : w.sink.hits) {
        if (h.tick >= w.limit) continue;
        if (h.lane == 0) a.push_back({h.tick, h.rank});
        if (h.lane == 9) b.push_back({h.tick, h.rank});
    }
    CHECK(!a.empty() && a == b, "a world lane's follower plays its hits, ranks kept (%zu vs %zu)", a.size(), b.size());
}

// A full queue: at a fast tempo a wide strum (five notes 120 ms apart) is queued many steps ahead, so strummed chords on every step lane hold the
// queue at 256 with starts and long gates' ends, beside a world's ranked hits. Starts that find it full make room by rank; no end is lost and
// delivery never goes back in time.
void queueTests() {
    Run r([](app::Project& pj) {
        play::makeWorldsSandpile(pj);
        pj.bpm = 600;
        app::Ground& g = pj.grounds[0];
        for (int l = 4; l < app::kLanes; ++l) {   // (lanes 0 to 3 stay on the sandpile's channels)
            app::setSource(g.lanes[l], app::SRC_STEPS);
            g.lanes[l].len = 16;
            for (int i = 0; i < g.lanes[l].len; ++i) {
                on(g, l, i);
                app::stepAt(g, l, i).gate = 127;   // about four steps
                app::setLock(g, app::stepPos(l, i), app::lockKeyOfStep(app::LS_CHORD), 10);   // MIN9, five notes
                app::setLock(g, app::stepPos(l, i), app::lockKeyOfStep(app::LS_STRUM), 120);
                app::setLock(g, app::stepPos(l, i), 3, (int16_t)(l * 16 + i));   // a sound lock: one set per lane step
            }
        }
    });
    r.sink.slots = 8;   // (the starts name their locks by handle: a dropped one must let its set go)
    r.play(4);
    r.tp.playing = 0;
    for (int k = 0; k < 4000; ++k) { r.sink.now += 32; r.seq->process(32, 0); }   // STOP: every end still comes
    int full = 0, worldDrops = 0;
    for (const core::ProbeEvent& e : r.sink.probes) {
        if (e.kind != core::ProbeKind::Silenced || e.c != (int)core::Why::QueueFull) continue;
        ++full;
        if (e.b == (int)core::Origin::World) ++worldDrops;
    }
    // A queued ranked start that makes room is traced where the start that took its place was read: its QueueFull is not followed by its own
    // Hit, as a refused newcomer's is (a world hit is traced as it is offered, after its push)
    int evicted = 0;
    const auto& p = r.sink.probes;
    for (size_t k = 0; k < p.size(); ++k) {
        if (p[k].kind != core::ProbeKind::Silenced || p[k].c != (int)core::Why::QueueFull || p[k].b != (int)core::Origin::World) continue;
        const bool ownHit = k + 1 < p.size() && p[k + 1].kind == core::ProbeKind::Hit && p[k + 1].a == p[k].a && p[k + 1].tick == p[k].tick;
        if (!ownHit) ++evicted;
    }
    CHECK(full > 0, "(the scene fills the queue)");
    CHECK(full > worldDrops, "(steps' starts are refused too: %d of %d)", full - worldDrops, full);
    CHECK(evicted > 0, "a full queue gives a queued ranked world hit's place to a step's rank-0 start (%d evicted, %d world drops)", evicted, worldDrops);
    CHECK(r.sink.open.empty(), "every note that started ended (%zu open)", r.sink.open.size());
    CHECK(!r.sink.backwards, "delivery never goes back in time after a start was taken out of the heap");
    CHECK(r.sink.byHandle > 0, "(the steps' starts name their locks by handle)");
    CHECK(r.sink.heldRefs() == 0, "every refused or evicted start let its locks go (%d held)", r.sink.heldRefs());
}

// LEAN: a lane sounds a set part of a step early or late. Only the moment it sounds moves: the hits' own ticks, dice and chords, what PRINT keeps
// and what a world hears stay as they were. One Ground with every way a lane gets its hits, played straight and then with a lean on each lane.
constexpr int kLeanLanes = 9;
constexpr uint16_t kLeanPhrase = 900;
void leanGround(app::Project& pj) {
    blank(pj);
    pj.bpm = 120;
    pj.swing = 0;
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;
    for (int l = 0; l < app::kLanes; ++l) {
        g.lanes[l].len = 16;
        g.lanes[l].energy = 0;
        if (pj.sounds[l].engine == core::unit::Sampler) pj.sounds[l].engine = core::unit::Fm;
    }
    for (int i = 0; i < 16; i += 2) on(g, 0, i);                       // steps, one early, one late, one by chance
    app::stepAt(g, 0, 4).micro = app::lim::kMicro.lo;                   // (NUDGE and LEAN add up: a whole step at the most, and the lane keeps its feel)
    app::stepAt(g, 0, 6).micro = app::lim::kMicro.hi;
    app::stepAt(g, 0, 10).prob = 50;
    for (int i = 0; i < 16; i += 4) on(g, 1, i);                       // a chord, and a step of three hits
    app::setLock(g, app::stepPos(1, 4), app::lockKeyOfStep(app::LS_CHORD), 1);
    app::stepAt(g, 1, 8).energy = app::packEnergy(0, cap::kRanks - 1, 3);
    app::Phrase ph{};
    ph.id = kLeanPhrase;
    snprintf(ph.name, sizeof(ph.name), "LEANT");
    ph.len = 16;
    for (int i = 0; i < 16; ++i) { ph.steps[i] = app::stepAt(g, 5, 0); app::setStepOn(ph.steps[i], !(i % 3)); ph.steps[i].vel = 100; ph.steps[i].prob = 100; }
    app::keepPhrase(pj, ph);
    app::setSource(g.lanes[2], app::SRC_PHRASE); g.lanes[2].phrase = kLeanPhrase;
    play::setWorld(g, 0, core::unit::Fireflies);
    play::tap(g, 3, 0, 0);                                             // a world's hits
    play::tap(g, 4, 0, 1, app::COMB_BOTH); on(g, 4, 6);                // and steps besides
    app::setSource(g.lanes[5], app::SRC_FOLLOW); g.lanes[5].follow = 0;        // echoes of steps, of a phrase through a chain, of a world
    app::setSource(g.lanes[6], app::SRC_FOLLOW); g.lanes[6].follow = 7;
    app::setSource(g.lanes[7], app::SRC_FOLLOW); g.lanes[7].follow = 2;
    app::setSource(g.lanes[8], app::SRC_FOLLOW); g.lanes[8].follow = 3;
}
struct Sounded {
    uint32_t tick;
    int pitch, vel;
    uint64_t at;
};
std::vector<Sounded> sounded(const Run& r, int lane) {
    std::vector<Sounded> v;
    for (size_t i = 0; i < r.sink.hits.size(); ++i) {
        const Hit& h = r.sink.hits[i];
        if (h.lane == lane && h.tick < r.limit) v.push_back({h.tick, h.pitch, h.vel, r.sink.starts[i]});
    }
    std::stable_sort(v.begin(), v.end(), [](const Sounded& a, const Sounded& b) { return std::tie(a.tick, a.pitch) < std::tie(b.tick, b.pitch); });
    return v;
}
constexpr double kLeanTick = kRate * 60.0 / 120 / 4 / kStep;   // samples a tick at 120 BPM

void leanTests() {
    CHECK(app::lim::kLean.lo == -kStep / 2 && app::lim::kLean.hi == kStep / 2, "half a step each way");
    Run plain(leanGround);
    plain.play(4);
    // late and early, each lane alone (so an echo keeps its own feel while the lane it echoes stays put, and the other way about), and all at once
    for (int only = -1; only < kLeanLanes; ++only) for (const int lean : {-12, -5, 1, 12}) {
        Run r([&](app::Project& pj) { leanGround(pj); for (int l = 0; l < kLeanLanes; ++l) if (only < 0 || l == only) pj.grounds[0].lanes[l].lean = (int8_t)lean; });
        r.play(4);
        CHECK(!r.sink.backwards, "lean %d on %d: nothing is delivered back in time", lean, only);
        for (int l = 0; l < kLeanLanes; ++l) {
            const std::vector<Sounded> a = sounded(plain, l), b = sounded(r, l);
            CHECK(a.size() == b.size() && a.size() > 6, "lean %d on %d, lane %d: every hit still plays (%zu, %zu)", lean, only, l, a.size(), b.size());
            if (a.size() != b.size()) continue;
            const double want = only < 0 || l == only ? lean * kLeanTick : 0;
            const double near = l == 3 || l == 4 || l == 8 ? 32 : 1.5;   // (a world's hit sounds within the block its tick is worked out in, with or without a lean)
            for (size_t i = 0; i < a.size(); ++i) {
                CHECK(a[i].tick == b[i].tick && a[i].pitch == b[i].pitch && a[i].vel == b[i].vel, "lean %d on %d, lane %d: hit %zu is the same hit", lean, only, l, i);
                const double moved = (double)b[i].at - (double)a[i].at;
                const bool first = lean < 0 && a[i].tick < (uint32_t)kStep;   // nothing sounds before PLAY: the first step's hits come as early as they can
                CHECK(first ? moved <= near && moved >= want - near : fabs(moved - want) <= near, "lean %d on %d, lane %d, tick %u: moved %.1f samples, not %.1f", lean, only, l, a[i].tick, moved, want);
            }
        }
        // the trace, which is what the picture, PRINT and the hit lists read, is the straight one's
        auto trace = [](const Run& x) {
            std::multiset<std::tuple<uint32_t, int, int, int>> t;
            for (const core::ProbeEvent& e : x.sink.probes) if (e.kind == core::ProbeKind::Hit && e.tick < x.limit) t.insert({e.tick, e.a, e.b, e.c});
            return t;
        };
        CHECK(trace(plain) == trace(r), "lean %d on %d: the hits as traced do not move", lean, only);
    }
    // turned while it plays: no hit is lost or played twice
    {
        Run r(leanGround);
        r.play(4, 32, [&](int bar) { for (int l = 0; l < kLeanLanes; ++l) r.pj->grounds[0].lanes[l].lean = (int8_t)(bar == 1 ? -9 : bar == 2 ? 8 : 0); });
        CHECK(!r.sink.backwards, "turned while it plays: in order");
        for (int l : {0, 1, 2}) CHECK(sounded(r, l).size() == sounded(plain, l).size(), "turned while it plays, lane %d: %zu hits, not %zu", l, sounded(r, l).size(), sounded(plain, l).size());
    }
    // the light flips as the lane sounds
    for (const int lean : {0, 12, -12}) {
        Run r([&](app::Project& pj) { blank(pj); pj.bpm = 120; pj.swing = 0; pj.grounds[0].lanes[0].len = 16; on(pj.grounds[0], 0, 8); pj.grounds[0].lanes[0].lean = (int8_t)lean; });
        r.play(1);
        const double ms = r.sink.starts.empty() ? -1 : r.sink.starts[0] * 1000.0 / kRate;
        CHECK(ms > 0 && fabs((double)r.tp.hitAtMs[0] - ms) <= 3, "lean %d: lit at %u ms, sounds at %.1f", lean, r.tp.hitAtMs[0], ms);
    }
}

// ACCENT: a lane's hits are lifted and lowered by where they fall, whatever plays the lane. Only how hard a hit sounds changes: when it sounds,
// its tick and pitch, and the trace PRINT and the pictures read, are the plain lane's.
void accentTests() {
    Run plain(leanGround);
    plain.play(6);
    auto trace = [](const Run& x) {
        std::multiset<std::tuple<uint32_t, int, int, int>> t;
        for (const core::ProbeEvent& e : x.sink.probes) if (e.kind == core::ProbeKind::Hit && e.tick < x.limit) t.insert({e.tick, e.a, e.b, e.c});
        return t;
    };
    for (const int acc : {-100, -40, 35, 100}) for (const int lean : {0, 7}) {
        Run r([&](app::Project& pj) { leanGround(pj); for (int l = 0; l < kLeanLanes; ++l) { pj.grounds[0].lanes[l].accent = (int8_t)acc; pj.grounds[0].lanes[l].lean = (int8_t)lean; } });
        r.play(6);
        CHECK(!r.sink.backwards, "accent %d: nothing is delivered back in time", acc);
        int up = 0, down = 0;
        std::set<int> liftedAt;   // where in the bar lane 0's lifted hits fell
        for (int l = 0; l < kLeanLanes; ++l) {
            const std::vector<Sounded> a = sounded(plain, l), b = sounded(r, l);
            CHECK(a.size() == b.size() && a.size() > 6, "accent %d, lane %d: every hit still plays (%zu, %zu)", acc, l, a.size(), b.size());
            if (a.size() != b.size()) continue;
            for (size_t i = 0; i < a.size(); ++i) {
                const uint32_t step = l == 1 ? a[i].tick / kStep : (a[i].tick + kStep / 2) / kStep;   // (lane 1: a step of three hits is one place, its line)
                const float want = app::accented(acc, step, a[i].vel / 127.0f) * 127.0f;
                CHECK(a[i].tick == b[i].tick && a[i].pitch == b[i].pitch, "accent %d, lane %d: hit %zu is the same hit", acc, l, i);
                if (!lean && l != 3 && l != 4 && l != 8) CHECK(a[i].at == b[i].at, "accent %d, lane %d, tick %u: it sounds when it did", acc, l, a[i].tick);
                CHECK(fabs(b[i].vel - want) <= 1.01 && b[i].vel <= 127 && b[i].vel >= 1, "accent %d, lane %d, tick %u: velocity %d, not %.1f (was %d)", acc, l, a[i].tick, b[i].vel, want, a[i].vel);
                up += b[i].vel > a[i].vel;
                down += b[i].vel < a[i].vel;
                if (l == 0 && b[i].vel > a[i].vel) liftedAt.insert((int)(step % 16));
            }
        }
        CHECK(up > 0 && down > 0, "accent %d: some hits lifted (%d), some lowered (%d)", acc, up, down);
        CHECK(acc > 0 ? liftedAt.size() > 4 : liftedAt.size() <= 4, "accent %d: threes cross the bar, the beats stay on it (%zu places in six bars)", acc, liftedAt.size());
        CHECK(trace(plain) == trace(r) || lean, "accent %d: the hits as traced are the plain lane's", acc);
    }
    // the law: nothing at 0, never past the ceiling, the floor at full
    CHECK(app::accented(0, 0, 0.5f) == 0.5f && app::accented(0, 1, 0.5f) == 0.5f, "0 changes nothing");
    CHECK(app::accented(100, 3, 0.6f) == 1.0f && app::accented(100, 3, 1.0f) == 1.0f, "a lift stops at the ceiling");
    CHECK(fabsf(app::accented(100, 4, 1.0f) - app::kAccentFloor) < 1e-6f && fabsf(app::accented(-100, 3, 1.0f) - app::kAccentFloor) < 1e-6f, "the rest fall to the floor");
    CHECK(app::accentLifts(-50, 8) && !app::accentLifts(-50, 6) && app::accentLifts(50, 6) && !app::accentLifts(50, 8), "under 0 the beats, over 0 every third step");
}

// A tap recorded on a lane that leans plays back where the finger was
void leanRecTests() {
    for (const int lean : {-12, -4, 0, 7, 12}) for (const int tick : {4 * kStep - 9, 4 * kStep, 4 * kStep + 8}) {
        auto build = [&](app::Project& pj) { blank(pj); pj.bpm = 120; pj.swing = 0; pj.grounds[0].lanes[0].len = 16; pj.grounds[0].lanes[0].lean = (int8_t)lean; };
        const uint64_t tap = (uint64_t)(tick * kLeanTick + 0.5);
        Run t(build);
        t.tp.playing = 1;
        t.tp.playGen = t.tp.playGen + 1;
        for (uint64_t f = 0; f < tap + 4096; f += 32) {
            if (tap / 32 * 32 == f) { app::LiveHit h{}; h.lane = 0; h.vel = 100; h.frame = (uint16_t)(tap - f); h.rec = 1; t.tp.live.push(h); }
            t.sink.now = f;
            t.seq->process(32, (uint32_t)(f * 1000 / kRate));
        }
        app::RecHit got;
        const bool any = t.tp.recorded.pop(got);
        CHECK(any, "lean %d, tick %d: the tap is recorded", lean, tick);
        if (!any) continue;
        Run back([&](app::Project& pj) { build(pj); on(pj.grounds[0], 0, got.place % 16); app::stepAt(pj.grounds[0], 0, got.place % 16).micro = got.micro; });
        back.play(1);
        CHECK(back.sink.starts.size() == 1 && fabs((double)back.sink.starts[0] - (double)tap) <= kLeanTick, "lean %d: tapped at %llu, plays at %llu", lean, (unsigned long long)tap,
              (unsigned long long)(back.sink.starts.empty() ? 0 : back.sink.starts[0]));
    }
}

// A tap on any step of a Ground that plays round is recorded there, on the last step too, whose place has gone round when it comes
void recEveryStepTests() {
    for (const int bars : {1, 2}) {
        Run t([&](app::Project& pj) { blank(pj); pj.bpm = 120; pj.swing = 0; pj.grounds[0].bars = (uint8_t)bars; });
        t.tp.playing = 1;
        t.tp.playGen = t.tp.playGen + 1;
        const int steps = bars * 16;
        for (int k = 0; k < 2 * steps; ++k) {
            const uint64_t tap = (uint64_t)((k * kStep + 6) * kLeanTick);
            for (; t.sink.now < tap + 64; t.sink.now += 32) {
                if (tap / 32 * 32 == t.sink.now) { app::LiveHit h{}; h.lane = 0; h.vel = 100; h.frame = (uint16_t)(tap % 32); h.rec = 1; t.tp.live.push(h); }
                t.seq->process(32, (uint32_t)(t.sink.now * 1000 / kRate));
            }
            app::RecHit got{};
            const bool any = t.tp.recorded.pop(got);
            CHECK(any && got.place == k % steps && got.micro >= 5 && got.micro <= 7, "%d bars, step %d: %s to step %d, %d ticks off", bars, k, any ? "recorded" : "lost, not recorded", got.place, got.micro);
        }
    }
}

// A sampler loop in SYNC leans late; its slices are not known a step ahead, so an early lean leaves it where it is
void leanSyncTests() {
    auto build = [](app::Project& pj, int lean) {
        blank(pj);
        pj.bpm = 120;
        pj.swing = 0;
        app::Sound& so = pj.sounds[0];
        so.engine = core::unit::Sampler;
        so.params[0] = 0;
        int16_t* slc = &so.params[app::lanePageIndex(app::PG_SLC) * app::kParamsPerPage];
        slc[app::SLC_MODE] = app::SLICE_SYNC;
        app::SliceMap& m = *app::sliceMapFor(pj, 0);
        m.sample = 0;
        m.count = 4;
        m.frames = 4000;
        for (int k = 0; k < 4; ++k) { m.s[k].start = (uint32_t)k * 1000; m.s[k].flags = 0; }
        pj.grounds[0].lanes[0].len = 16;
        pj.grounds[0].lanes[0].lean = (int8_t)lean;
    };
    Run plain([&](app::Project& pj) { build(pj, 0); });
    plain.play(4);
    const std::vector<Sounded> a = sounded(plain, 0);
    CHECK(a.size() >= 4, "the loop plays its slices (%zu)", a.size());
    for (const int lean : {-12, 12}) {
        Run r([&](app::Project& pj) { build(pj, lean); });
        r.play(4);
        const std::vector<Sounded> b = sounded(r, 0);
        CHECK(a.size() == b.size(), "SYNC, lean %d: %zu slices, not %zu", lean, b.size(), a.size());
        const double want = lean > 0 ? lean * kLeanTick : 0;
        for (size_t i = 0; i < a.size() && i < b.size(); ++i) CHECK(fabs((double)b[i].at - (double)a[i].at - want) <= 1.5, "SYNC, lean %d: slice %zu moved %.1f", lean, i, (double)b[i].at - (double)a[i].at);
    }
}

}  // namespace

// Per-Ground tempo and swing (L1): the playing Ground's own BPM sets the step length, a Ground that follows the project plays at the project's,
// and the change holds from the new Ground's first step, which starts where the old tempo put it.
void tempoTests() {
    Run r([](app::Project& pj) {
        blank(pj);
        pj.bpm = 90;
        pj.swing = 0;
        for (int k = 0; k < 2; ++k) {
            app::Ground& g = pj.grounds[k];
            g.bars = 1;
            g.lanes[0].len = 16;
            for (int i = 0; i < 16; ++i) on(g, 0, i);
        }
        pj.grounds[0].bpm = 120;
        pj.grounds[0].swing = 0;
        pj.grounds[1].bpm = app::kFollowBpm;
        pj.grounds[1].swing = app::kFollowSwing;
    });
    r.tp.nextPat = 1;   // Ground 1 lands on the first wrap
    r.play(3);
    const std::vector<uint64_t>& s = r.sink.starts;
    CHECK(s.size() >= 24, "both Grounds' steps played (%zu)", s.size());
    if (s.size() < 24) return;
    const double own = kRate * 60.0 / 120 / 4, project = kRate * 60.0 / 90 / 4;
    for (int i = 1; i < 16; ++i) CHECK(std::abs((double)(s[i] - s[i - 1]) - own) <= 1.0, "Ground 0 at its own 120 BPM: step %d is %llu samples", i, (unsigned long long)(s[i] - s[i - 1]));
    CHECK(std::abs((double)(s[16] - s[15]) - own) <= 1.0, "the old tempo places the new Ground's first step");
    for (int i = 17; i < 24; ++i) CHECK(std::abs((double)(s[i] - s[i - 1]) - project) <= 1.0, "Ground 1 follows the project's 90 BPM: step %d is %llu samples", i, (unsigned long long)(s[i] - s[i - 1]));
}

// TEMPO and SWING edit what is heard (bpmHome, swingHome): on a Ground with its own tempo the knob turns that Ground's, and the steps follow;
// on one that follows the project it turns the project's, as before.
void tempoKnobTests() {
    for (const bool own : {true, false}) {
        Run r([own](app::Project& pj) {
            blank(pj);
            pj.bpm = 90;
            pj.swing = 0;
            app::Ground& g = pj.grounds[0];
            g.bars = 1;
            g.lanes[0].len = 16;
            for (int i = 0; i < 16; ++i) on(g, 0, i);
            g.bpm = own ? 120 : app::kFollowBpm;
            g.swing = own ? 0 : app::kFollowSwing;
        });
        const int was = own ? 120 : 90;
        size_t n0 = 0;
        r.play(3, 32, [&](int bar) {
            if (bar < 1 || n0) return;
            n0 = r.sink.starts.size();
            app::Project& pj = *r.pj;
            app::Ground& g = pj.grounds[0];
            app::StepEx ex;
            app::RecSettings rec;
            app::BindCtx x{pj, g, g.lanes[0], app::stepAt(g, 0, 0), ex, rec, 0, 0, 0};
            app::bindApply(app::bindDesc(app::BD::Tempo), x, +20);
            CHECK(app::bpmOf(pj, g) == was + 20, "TEMPO turned what plays: %d", app::bpmOf(pj, g));
            CHECK(own ? (g.bpm == 140 && pj.bpm == 90) : (g.bpm == app::kFollowBpm && pj.bpm == 110), "it wrote the %s tempo (Ground %d, project %d)", own ? "Ground's own" : "project's", g.bpm, pj.bpm);
        });
        const std::vector<uint64_t>& s = r.sink.starts;
        CHECK(n0 >= 8 && s.size() >= n0 + 12, "steps played before and after the turn (%zu, %zu)", n0, s.size());
        if (n0 < 8 || s.size() < n0 + 12) continue;
        const double before = kRate * 60.0 / was / 4, after = kRate * 60.0 / (was + 20) / 4;
        CHECK(std::abs((double)(s[5] - s[4]) - before) <= 1.0, "before the turn a step is %d BPM long", was);
        for (size_t i = n0 + 3; i < n0 + 12; ++i) CHECK(std::abs((double)(s[i] - s[i - 1]) - after) <= 1.0, "after it the steps are %d BPM long: step %zu is %llu samples", was + 20, i, (unsigned long long)(s[i] - s[i - 1]));
    }
}

// A start's locks by handle (C1 rule 2, X03b): every start gets its step's locks, by handle when the sink has room and inline when not; a chord's
// notes share one set; every reserve meets its release, at noteOn or when the start is dropped (STOP).
void aheadTests() {
    auto build = [](app::Project& pj) {
        blank(pj);
        app::Ground& g = pj.grounds[0];
        for (int l = 0; l < 2; ++l) {
            g.lanes[l].len = 16;
            for (int i = 0; i < 16; ++i) { on(g, l, i); app::setLock(g, app::stepPos(l, i), 3, (int16_t)(10 + i + l * 100)); }
        }
        app::setLock(g, app::stepPos(1, 0), app::lockKeyOfStep(app::LS_CHORD), 10);   // MIN9: five starts, one set
    };
    for (int slots : {8, 1}) {
        Run r(build);
        r.sink.slots = slots;
        r.play(2);
        int wrong = 0, bare = 0;
        for (size_t k = 0; k < r.sink.got.size(); ++k) {
            const Hit& h = r.sink.hits[k];
            const int want = 10 + (int)(h.tick / kStep % 16) + h.lane * 100;
            bool found = false;
            for (int16_t v : r.sink.got[k]) found |= v == want;
            if (r.sink.got[k].empty()) ++bare;
            else if (!found) ++wrong;
        }
        CHECK(wrong == 0, "slots %d: a start that names locks names its step's (%d of %zu wrong)", slots, wrong, r.sink.got.size());
        CHECK(r.sink.byHandle > 0, "slots %d: starts name their locks by handle", slots);
        // X03c: a queued start carries no Lock[]; a set the sink has no room for plays unlocked, and the sequencer counts each one
        if (slots == 1) CHECK(bare > 0 && (uint32_t)bare == r.seq->locksUnkept(), "a full ring: starts play unlocked, counted (%d bare, %u counted)", bare, r.seq->locksUnkept());
        else CHECK(bare == 0 && r.seq->locksUnkept() == 0, "room for every set: every start names its locks (%d bare)", bare);
        CHECK(r.sink.heldRefs() == 0, "slots %d: every reserve met its release (%d held)", slots, r.sink.heldRefs());
    }
    {   // STOP with starts queued (a strum's late notes): they are dropped, and their sets let go
        Run r([&](app::Project& pj) { build(pj); app::setLock(pj.grounds[0], app::stepPos(1, 0), app::lockKeyOfStep(app::LS_STRUM), 120); });
        r.sink.slots = 8;
        r.tp.playing = 1;
        r.tp.playGen = r.tp.playGen + 1;
        r.seq->process(64, 0);   // the first step read: lane 1's strum still queued
        r.tp.playing = 0;
        r.seq->process(64, 2);
        CHECK(r.sink.heldRefs() == 0, "STOP: dropped starts let their sets go (%d held)", r.sink.heldRefs());
    }
}

// Energy at Peak: a lane's response accents its hits wherever Peak came from. The roll is FILL's alone (tests/demo holds that side).
void peakTests() {
    const auto at = [](int rest, app::EnergyResponse resp, bool older = false) {
        Run r([&](app::Project& pj) {
            blank(pj);
            app::Ground& g = pj.grounds[0];
            g.rest = (uint8_t)rest;
            g.plainPeak = older;
            g.lanes[0].len = 16;
            g.lanes[0].energy = resp;
            for (int i = 0; i < 16; i += 4) on(g, 0, i);
        });
        r.play(2);
        return sounded(r, 0);
    };
    const std::vector<Sounded> ground = at(app::EN_GROUND, app::ER_BOTH), peak = at(app::EN_PEAK, app::ER_BOTH), off = at(app::EN_PEAK, app::ER_OFF),
                               older = at(app::EN_PEAK, app::ER_BOTH, true);
    CHECK(ground.size() == 8 && peak.size() == 8 && off.size() == 8 && older.size() == 8, "resting at Peak adds no roll: %zu hits, %zu at Ground", peak.size(), ground.size());
    for (size_t i = 0; i < peak.size() && i < ground.size() && i < off.size() && i < older.size(); ++i) {
        CHECK(peak[i].vel == std::min(127, ground[i].vel * 5 / 4) && peak[i].vel > ground[i].vel, "hit %zu at Peak plays at %d, %d at Ground", i, peak[i].vel, ground[i].vel);
        CHECK(older[i].vel == ground[i].vel, "an older song's Ground rests at the PEAK it had: %d, %d", older[i].vel, ground[i].vel);
        CHECK(off[i].vel == ground[i].vel, "a lane that doesn't answer stays as it is: %d, %d", off[i].vel, ground[i].vel);
    }
}

int main() {
    peakTests();
    conditionTests();
    gateTests();
    keyTests();
    stopTests();
    followTests();
    queueTests();
    tempoTests();
    tempoKnobTests();
    aheadTests();
    leanTests();
    leanRecTests();
    recEveryStepTests();
    accentTests();
    leanSyncTests();
    printf("%s\n", fails ? "FAILED" : "steps ok");
    return fails ? 1 : 0;
}
