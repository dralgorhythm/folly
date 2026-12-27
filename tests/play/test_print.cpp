// PRINT and the hit ring (design L14, issue #169). Feel test 5, "what you heard is what you keep": a printed lane loops what just played, to the tick.
//   1. The demo set plays; ● prints every lane mid-pass; the next pass's hits on each lane equal the ring's window, one Ground later, tick and
//      velocity. Chance and Energy are frozen (nothing is drawn again), a lane's locks go with its steps, and the pass after that is the same again.
//   2. Off-grid hits (a world's, a played key's) become steps with timing offsets, −12..+11 ticks, and play back on their own ticks: late ones, and
//      early ones read a step ahead, across the lane's wrap and the Ground's.
//      ● pressed between a step's line and the next step's early start (#456): the printed next step still sounds early, in audio too.
//   3. One undo puts the Ground back byte for byte; nothing played prints nothing and leaves the undo alone; a Ground longer than a lane prints its
//      first pass and says so; locks that no longer fit are counted.
// Prints "feel 5 pass|fail" for the slice report's demo score (tools/slice_report.py).
#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "PlayRun.h"
#include "app/Print.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
static bool has(const char* s, const char* part) { return s && has(std::string(s), part); }

struct ProbeHit {
    uint32_t tick;
    int lane, vel;
    bool operator<(const ProbeHit& o) const { return std::tie(tick, lane, vel) < std::tie(o.tick, o.lane, o.vel); }
    bool operator==(const ProbeHit& o) const { return tick == o.tick && lane == o.lane && vel == o.vel; }
};
struct Probes {
    std::vector<ProbeHit> hits;
    static void on(void* ctx, const core::ProbeEvent& e) {
        if (e.kind == core::ProbeKind::Hit) ((Probes*)ctx)->hits.push_back({e.tick, e.a, e.c});
    }
    // lane li's hits with ticks in [from, to), shifted back by `by`
    std::vector<ProbeHit> in(int li, int64_t from, int64_t to, int64_t by = 0) const {
        std::vector<ProbeHit> v;
        for (const ProbeHit& h : hits)
            if (h.lane == li && (int64_t)h.tick >= from && (int64_t)h.tick < to) v.push_back({(uint32_t)((int64_t)h.tick - by), h.lane, h.vel});
        std::sort(v.begin(), v.end());
        return v;
    }
};

// ---- 1. feel test 5 on the demo set, through the panel
static bool feelFive() {
    const int before = fails;
    // PLAY, then ● on every lane in the middle of Ground 1's first pass (4 bars: 64 steps, the window), then two more passes
    std::string text = "project demo\nseed 1\nbars 15\n1.1.0 key Play tap\n";
    for (int li = 1; li <= kLanes; ++li)   // (SHIFT: the lane is selected without playing it, design L9)
        text += "6.3.8 key Shift down\n6.3.8 lane " + std::to_string(li) + " tap\n6.3.8 key Shift up\n6.3.8 key Add tap\n";
    play::Script s;
    std::string err;
    if (!play::parseScript(text, "print", s, err)) { ok(false, "script: " + err); return false; }
    play::Runner r(s);
    Probes pr;
    r.seq->setProbe(&Probes::on, &pr);
    {   // chance on every other step of every lane, so the window holds hits the dice dropped: PRINT must not draw them again
        Ground& g = r.pj->grounds[0];
        for (int li = 0; li < kLanes; ++li)
            for (int i = 1; i < g.lanes[li].len; i += 2) stepAt(g, li, i).prob = 50;
    }
    const Ground ground0 = r.pj->grounds[0];
    uint32_t pressBlock = s.ev.back().block;
    int32_t end = -1;
    int endPos = 0;
    std::vector<std::vector<ProbeHit>> ring(kLanes);
    std::vector<std::string> toasts;
    size_t next = 0;
    for (uint32_t b = 0; b < s.end; ++b) {
        r.sv.now = r.msOf(b);
        if (b == pressBlock) {   // what the ring holds as ● is pressed (the same block, before the main loop's work)
            end = r.ring->lastStep();
            endPos = r.ring->lastPos();
            for (int li = 0; li < kLanes; ++li)
                for (int k = 0; k < r.ring->count(li); ++k) {
                    const RingHit& h = r.ring->at(li, k);
                    ring[li].push_back({ringTick(h), li, ringVel(h)});
                }
        }
        while (next < s.ev.size() && s.ev[next].block == b) {
            r.apply(s.ev[next]);
            if (s.ev[next].kind == play::KeyDown && s.ev[next].id == (uint8_t)Key::Add && r.ui->toast()) toasts.push_back(r.ui->toast());
            ++next;
        }
        r.ui->tick();
        r.seq->process(play::kBlock, r.sv.now);
    }
    const int W = r.pj->grounds[0].bars * cap::kStepsPerBar;
    ok(W == cap::kMaxSteps, "the demo's Ground 1 is a full lane long (" + std::to_string(W) + " steps)");
    ok(end > W && endPos == end % W, "● pressed mid-pass, after a full pass: step " + std::to_string(end) + " at " + std::to_string(endPos));
    // the window: hits on steps (end - W, end], each owned by its nearest step
    const int64_t half = cap::kTicksPerStep / 2, from = (int64_t)(end - W + 1) * cap::kTicksPerStep - half, to = (int64_t)(end + 1) * cap::kTicksPerStep - half;
    const int64_t pass = (int64_t)W * cap::kTicksPerStep;
    int printed = 0, frozen = 0;
    for (int li = 0; li < kLanes; ++li) {
        std::vector<ProbeHit> want;
        for (const ProbeHit& h : ring[li]) if ((int64_t)h.tick >= from && (int64_t)h.tick < to) want.push_back(h);
        std::sort(want.begin(), want.end());
        ok(want == pr.in(li, from, to), "lane " + std::to_string(li + 1) + ": the ring is what played (" + std::to_string(want.size()) + " hits)");
        // a step holds one hit: where two fell nearest one step (a world lane's flam, or a BOTH lane's step and world hit), the first kept stands
        std::vector<ProbeHit> kept;
        std::vector<int64_t> slots;
        const bool world = heardFrom(ground0.lanes[li]) == SRC_WORLD || heardFrom(ground0.lanes[li]) == SRC_FOLLOW;   // its hits of the step just read are to come: the time round before has that step
        for (ProbeHit h : ring[li]) {
            if (world && (int64_t)h.tick >= to - cap::kTicksPerStep) continue;
            if (world && (int64_t)h.tick < from && (int64_t)h.tick >= from - cap::kTicksPerStep) h.tick += (uint32_t)pass;
            if ((int64_t)h.tick < from || (int64_t)h.tick >= to) continue;
            const int64_t slot = ((int64_t)h.tick + half) / cap::kTicksPerStep;
            if (std::find(slots.begin(), slots.end(), slot) != slots.end()) continue;
            slots.push_back(slot);
            kept.push_back(h);
        }
        std::sort(kept.begin(), kept.end());
        const std::vector<ProbeHit> next1 = pr.in(li, to, to + pass, pass), next2 = pr.in(li, to + pass, to + 2 * pass, 2 * pass);
        ok(next1 == kept, "feel 5, lane " + std::to_string(li + 1) + ": the pass after PRINT is the ring's window (" + std::to_string(next1.size()) + " vs " +
                              std::to_string(kept.size()) + " hits)");
        ok(next2 == kept, "lane " + std::to_string(li + 1) + ": and so is the pass after that");
        const LaneHead& h = r.pj->grounds[0].lanes[li];
        if (want.empty()) {   // nothing played here: nothing printed, the lane as it was
            ok(memcmp(&h, &ground0.lanes[li], sizeof(h)) == 0, "lane " + std::to_string(li + 1) + ": nothing played, the lane is untouched");
            continue;
        }
        ++printed;
        ok(heardFrom(h) == SRC_STEPS && h.len == W, "lane " + std::to_string(li + 1) + ": a step lane, the Ground long");
        for (int i = 0; i < h.len; ++i) {
            const StepCore& st = stepAt(r.pj->grounds[0], li, i);
            if (stepOn(st) && st.prob != 100) ok(false, "a printed step plays for sure");
            if (stepOn(st) && energyLo(st) == 0 && energyHi(st) == cap::kRanks - 1) ++frozen;
        }
    }
    ok(printed >= 3, "several lanes printed: " + std::to_string(printed));
    ok(frozen > 0, "printed steps play at every Energy");
    ok(!toasts.empty() && has(toasts[0], "LANE 1 PRINTED"), "the toast says so: " + (toasts.empty() ? std::string("none") : toasts[0]));
    // chance frozen: the demo has chance steps that dropped hits in the window, and none of those come back
    int chance = 0;
    for (int li = 0; li < kLanes; ++li)
        for (int i = 0; i < ground0.lanes[li].len; ++i) if (stepOn(stepAt(ground0, li, i)) && stepAt(ground0, li, i).prob < 100) ++chance;
    printf("demo: %d lanes printed, %d chance steps before PRINT\n", printed, chance);
    return fails == before;
}

// ---- 2. timing offsets: a synthetic ring (off-grid hits, as a world or a played key makes them) printed into a lane, then played
struct Rig {
    Project* pj = new Project;
    Transport tp;
    play::HitRecorder rec;
    Sequencer* seq = nullptr;
    Probes pr;
    HitRing ring;
    Rig(int bars) {
        makeNewProject(*pj);
        pj->grounds[0].bars = (uint8_t)bars;
        seq = new Sequencer(*pj, tp, rec);
        seq->setSampleRate(play::kRate);
        seq->setProbe(&Probes::on, &pr);
    }
    ~Rig() { delete seq; delete pj; }
    void run(int steps) {
        tp.playing = 1;
        tp.playGen = tp.playGen + 1;
        const double stepSamples = play::kRate * 60.0 / pj->bpm / 4.0;
        const uint64_t blocks = (uint64_t)(steps * stepSamples / play::kBlock) + 1;
        for (uint64_t b = 0; b < blocks; ++b) seq->process(play::kBlock, (uint32_t)b);
    }
};

static void offsets() {
    for (int bars : {1, 4}) {
        Rig r(bars);
        const int W = bars * cap::kStepsPerBar, lane = 2;
        // the ring as it stood after one pass, ● on its last step: hits early and late around their steps, one on a line, one on the first
        // step's early edge (heard at the end of the pass before), two that fall on one step (the first stands), one outside the window
        HitRing ring;
        ring.restart();
        const int T = cap::kTicksPerStep;
        const int32_t end = 2 * W - 1;   // the second pass's last step: the window is that pass
        const uint32_t base = (uint32_t)(W * T);
        struct In { int64_t tick; int vel; };
        const std::vector<In> in = {{(int64_t)base - 12, 90},              // step 0, 12 early (heard at the end of the first pass)
                                    {(int64_t)base + 1 * T + 11, 80},      // step 1, 11 late
                                    {(int64_t)base + 4 * T, 100},          // step 4, on the line
                                    {(int64_t)base + 7 * T - 5, 70},       // step 7, 5 early
                                    {(int64_t)base + 7 * T + 3, 60},       // ... and a second hit on step 7: merged
                                    {(int64_t)base + (W - 1) * T + 6, 50}, // the last step, 6 late
                                    {(int64_t)base - 2 * T, 40}};          // a step before the window: not printed
        for (const In& h : in) ring.keep(lane, (core::Tick)h.tick, 0, 3, h.vel, 16, kNoStep);
        ring.mark(end, W - 1);
        PrintPlan plan;
        planPrint(ring, 0, lane, W, 16, plan);
        const std::string tag = std::to_string(bars) + " bar(s): ";
        ok(plan.hits == 5 && plan.merged == 1 && plan.cut == 0 && plan.len == W, tag + "five printed, one merged: " + std::to_string(plan.hits) + " " +
                                                                                   std::to_string(plan.merged));
        ok(plan.steps[0].micro == -12 && plan.steps[1].micro == 11 && plan.steps[4].micro == 0 && plan.steps[7].micro == -5 && plan.steps[W - 1].micro == 6,
           tag + "each offset is the hit's distance from its nearest step");
        ok(plan.steps[7].vel == 70 && stepNote(plan.steps[0]) == 3 && plan.steps[0].gate == 16, tag + "the first hit on a step stands, with its note and gate");
        applyPrint(*r.pj, r.pj->grounds[0], lane, plan, nullptr, 0);
        r.run(3 * W + 2);
        // pass p (from 1: PLAY's first pass can't read step 0 early) plays exactly the window's hits, a pass apart; pass 0 plays step 0 on its line
        std::vector<ProbeHit> want;
        for (const In& h : in)
            if (h.tick >= (int64_t)base - 12 && h.vel != 60) want.push_back({(uint32_t)(h.tick - base + 2 * (int64_t)W * T), lane, h.vel});
        std::sort(want.begin(), want.end());
        const int64_t from = 2 * (int64_t)W * T - 12;
        ok(r.pr.in(lane, from, from + (int64_t)W * T) == want, tag + "printed then played: every hit on its own tick, the early ones read a step ahead");
        const std::vector<ProbeHit> first = r.pr.in(lane, 0, (int64_t)W * T - 12);
        ok(!first.empty() && first[0].tick == 0 && first[0].vel == 90, tag + "at PLAY, an early first step plays on its line");
        ok(r.rec.problems.empty(), tag + "the sink saw nothing wrong");
    }
}

// ---- 2b. ● between a step's line and the next step's early start (#456): the step before read the lane as it was, so the sequencer reads the
// printed next step again. Swung, on an odd step, as the demo found it. The note's sample is placed early too, not clamped to its line.
struct AtSink : play::HitRecorder {
    uint64_t clock = 0;
    std::vector<std::pair<int, uint64_t>> on;   // (lane, sample) of each note
    int32_t noteOn(const app::NoteStart& n, int offset) override {
        on.push_back({n.lane, clock + (uint64_t)offset});
        return HitRecorder::noteOn(n, offset);
    }
};
static void printMidStep() {
    Project* pj = new Project;
    makeNewProject(*pj);
    pj->grounds[0].bars = 1;
    pj->swing = 25;
    Transport tp;
    AtSink sink;
    Sequencer* seq = new Sequencer(*pj, tp, sink);
    seq->setSampleRate(play::kRate);
    Probes pr;
    seq->setProbe(&Probes::on, &pr);
    const int T = cap::kTicksPerStep, W = cap::kStepsPerBar, lane = 2, ref = 3, k = 4;   // ● after step k's line; step k + 1 (odd) printed 8 early
    HitRing ring;
    ring.restart();
    ring.keep(lane, (core::Tick)((W + k + 1) * T - 8), 0, 3, 90, 16, kNoStep);
    ring.keep(ref, (core::Tick)((W + k + 1) * T), 0, 3, 90, 16, kNoStep);   // the same step on its line: where the line falls, in samples
    ring.mark(2 * W - 1, W - 1);
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    uint64_t b = 0;
    for (; tp.gstep < k; ++b, sink.clock += play::kBlock) seq->process(play::kBlock, (uint32_t)b);
    for (int li : {lane, ref}) {
        PrintPlan plan;
        planPrint(ring, 0, li, W, 16, plan);
        applyPrint(*pj, pj->grounds[0], li, plan, nullptr, 0);
        tp.reread = (uint16_t)(tp.reread | 1u << li);   // (as Ui::addKey does)
    }
    ok(stepAt(pj->grounds[0], lane, k + 1).micro == -8, "#456: step " + std::to_string(k + 1) + " printed 8 ticks early");
    for (; tp.gstep < 2 * W + k + 2; ++b, sink.clock += play::kBlock) seq->process(play::kBlock, (uint32_t)b);
    const std::vector<ProbeHit> got = pr.in(lane, 0, 2 * W * T);
    ok(got.size() == 2 && got[0].tick == (uint32_t)((k + 1) * T - 8) && got[1].tick == (uint32_t)((W + k + 1) * T - 8),
       "#456: ● after step " + std::to_string(k) + "'s line: step " + std::to_string(k + 1) + " sounds 8 early this pass and the next (" +
           std::to_string(got.size()) + " hits, first at " + (got.empty() ? std::string("-") : std::to_string(got[0].tick)) + ")");
    std::vector<uint64_t> at[2];
    for (const auto& n : sink.on) if ((n.first == lane || n.first == ref) && at[n.first == ref].size() < 2) at[n.first == ref].push_back(n.second);
    const double stepSamples = play::kRate * 60.0 / pj->bpm / 4.0;
    bool early = at[0].size() == 2 && at[1].size() == 2;
    for (size_t p = 0; early && p < 2; ++p) {   // 8 ticks of the step before it, which swing 25 stretches to 1.25 steps: 0.42 of a step
        const double d = (double)at[1][p] - (double)at[0][p];
        early = d > 0.40 * stepSamples && d < 0.43 * stepSamples;
    }
    ok(early, "#456: and in samples, before its line by about 8 ticks, both passes");
    ok(sink.problems.empty(), "#456: the sink saw nothing wrong");
    delete seq;
    delete pj;
}

// UNDO marks every lane to be read again: a lane that plays a phrase has its own steps underneath, and none of them sounds.
static void undoUnderPhrase() {
    Project* pj = new Project;
    makeNewProject(*pj);
    Ground& g = pj->grounds[0];
    g.bars = 1;
    const int lane = 2, W = cap::kStepsPerBar;
    for (int i = 0; i < W; ++i) { setStepOn(stepAt(g, lane, i), true); stepAt(g, lane, i).micro = -8; }
    Phrase& p = pj->phrases[0];
    p = Phrase();
    p.id = 7; p.len = (uint8_t)W;
    for (int i = 0; i < W; ++i) freshStep(p.steps[i], 64);
    setStepOn(p.steps[0], true);
    g.lanes[lane].phrase = p.id;
    lanePlays(g.lanes[lane], SRC_PHRASE);
    Transport tp;
    AtSink sink;
    Sequencer* seq = new Sequencer(*pj, tp, sink);
    seq->setSampleRate(play::kRate);
    Probes pr;
    seq->setProbe(&Probes::on, &pr);
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    int seen = -1;
    for (uint64_t b = 0; tp.gstep < 2 * W - 1; ++b, sink.clock += play::kBlock) {
        if (tp.gstep != seen) { seen = tp.gstep; tp.reread = (1u << kLanes) - 1; }   // (as Ui does after an UNDO, on every step)
        seq->process(play::kBlock, (uint32_t)b);
    }
    const int n = (int)pr.in(lane, 0, (2 * W - 1) * cap::kTicksPerStep).size();
    ok(n == 2, "UNDO on every step: the phrase's one hit a bar and none of the steps underneath (" + std::to_string(n) + ")");
    delete seq;
    delete pj;
}

// ---- 3. the edges: locks, the pool, a Ground longer than a lane, undo and nothing to print
static void edges() {
    {   // locks go with their steps, to every place the step printed; the pool's other lanes keep theirs
        Project* pj = new Project;
        makeNewProject(*pj);
        Ground& g = pj->grounds[0];
        g.bars = 2;
        g.lanes[1].len = 16;
        setLock(g, stepPos(0, 3), 5, 111);                              // lane 0's: must stay
        setLock(g, stepPos(1, 2), 7, 222);
        setLock(g, stepPos(1, 2), lockKeyOfStep(LS_CHORD), 3);          // a chord is locks too
        setLock(g, stepPos(2, 9), 9, 333);                              // lane 2's: must stay, after the splice
        StepLock old[cap::kGroundLocks];
        int nOld = 0;
        for (int k = 0; k < g.nLocks; ++k) if (g.locks[k].pos >= stepPos(1, 0) && g.locks[k].pos < stepPos(2, 0)) old[nOld++] = g.locks[k];
        HitRing ring;
        ring.restart();
        const int T = cap::kTicksPerStep;
        ring.keep(1, 2 * T, 0, 0, 100, 16, 2);          // step 2 of lane 1, in Ground 0, the first time round the lane
        ring.keep(1, 5 * T, 1, 0, 100, 16, 5);          // a hit from another Ground: printed without locks
        ring.keep(1, 18 * T, 0, 0, 100, 16, 2);         // step 2 of Ground 0 again, the second time round
        ring.mark(31, 31);
        PrintPlan plan;
        planPrint(ring, 0, 1, 32, 16, plan);
        const int lost = applyPrint(*pj, g, 1, plan, old, nOld);
        ok(plan.hits == 3 && lost == 0 && g.lanes[1].len == 32, "three printed, the lane grows to the Ground");
        ok(lockValue(g, stepPos(1, 2), 7, -1) == 222 && lockValue(g, stepPos(1, 18), 7, -1) == 222 && lockValue(g, stepPos(1, 18), lockKeyOfStep(LS_CHORD), -1) == 3,
           "the step's locks, chord and all, at both places it printed");
        ok(lockValue(g, stepPos(1, 5), 7, -1) == -1, "a hit from another Ground takes no locks");
        ok(lockValue(g, stepPos(0, 3), 5, -1) == 111 && lockValue(g, stepPos(2, 9), 9, -1) == 333, "the other lanes keep theirs");
        bool sorted = true;
        for (int k = 1; k < g.nLocks; ++k)
            if (g.locks[k - 1].pos > g.locks[k].pos || (g.locks[k - 1].pos == g.locks[k].pos && g.locks[k - 1].key >= g.locks[k].key)) sorted = false;
        ok(sorted && g.nLocks == 6, "the pool stays sorted: " + std::to_string(g.nLocks));
        for (int k = g.nLocks; k < cap::kGroundLocks; ++k) if (g.locks[k].pos || g.locks[k].key || g.locks[k].value) { ok(false, "the pool's tail stays zero"); break; }
        // a full pool: the copies that don't fit are counted, never written over another lane's
        Ground full = g;
        clearLaneLocks(full, 1);   // the room lane 1 had is taken by others
        for (int i = 0; i < cap::kMaxSteps && full.nLocks < cap::kGroundLocks; ++i)
            for (int k = 0; k < cap::kLocksPerStep && full.nLocks < cap::kGroundLocks; ++k) setLock(full, stepPos(5 + i % 4, i), (uint8_t)k, 1);
        const int fullBefore = full.nLocks;
        const int lost2 = applyPrint(*pj, full, 1, plan, old, nOld);
        ok(lost2 > 0 && full.nLocks == cap::kGroundLocks && lockValue(full, stepPos(2, 9), 9, -1) == 333,
           "a full pool: " + std::to_string(lost2) + " locks counted lost, the others kept (" + std::to_string(fullBefore) + ")");
        delete pj;
    }
    {   // a Ground longer than a lane holds prints its first pass
        HitRing ring;
        ring.restart();
        const int T = cap::kTicksPerStep, W = 8 * cap::kStepsPerBar;
        ring.keep(0, 10 * T, 0, 0, 100, 16, kNoStep);
        ring.keep(0, (cap::kMaxSteps + 10) * T, 0, 0, 100, 16, kNoStep);
        ring.mark(W - 1, W - 1);
        PrintPlan plan;
        planPrint(ring, 0, 0, W, 16, plan);
        ok(plan.len == cap::kMaxSteps && plan.hits == 1 && plan.cut == 1 && plan.window == W, "8 bars: the first 64 steps, one hit cut and counted");
    }
    {   // through the panel: one undo puts it all back; with nothing played, ● says so and leaves the undo waiting
        play::Script s;
        std::string err;
        play::parseScript("project demo\nseed 1\nbars 5\n1.1.0 key Play tap\n", "undo", s, err);
        play::Runner r(s);
        r.ui->keyDown(Key::Add);
        r.ui->keyUp(Key::Add);
        ok(has(r.ui->toast(), "PLAYED NOTHING"), "stopped and never played: nothing to print: " + std::string(r.ui->toast() ? r.ui->toast() : ""));
        r.run(s);
        const Ground before = r.pj->grounds[r.tp.pat];
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.ui->keyDown(Key::Add);
        r.ui->keyUp(Key::Add);
        ok(has(r.ui->toast(), "LANE 3 PRINTED"), "after a run, ● prints the selected lane: " + std::string(r.ui->toast() ? r.ui->toast() : ""));
        ok(memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)) != 0, "and the Ground changed");
        r.ui->keyDown(Key::SongK);
        r.ui->keyUp(Key::SongK);
        ok(memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)) == 0, "UNDO puts the Ground back, byte for byte: " + std::string(r.ui->toast() ? r.ui->toast() : ""));
    }
}

// A lane that plays beside its World, kept and given back to it: the World's hits are in the steps now, and they sound once. And a Ground longer than a
// lane says how much of it was kept.
static void backToItsWorld() {
    play::Script s;
    std::string err;
    play::parseScript("project demo\nseed 1\nbars 6\n1.1.0 key Play tap\n", "back", s, err);
    play::Runner r(s);
    r.run(s);
    Ground& g = r.pj->grounds[r.tp.pat];
    LaneHead& h = g.lanes[2];
    ok(heardFrom(h) == SRC_WORLD && h.combine == COMB_BOTH, "the demo's hat plays beside its World");
    const int slot = h.world, channel = h.channel;
    r.ui->keyDown(Key::Shift);
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.ui->keyUp(Key::Shift);
    r.ui->keyDown(Key::Add);
    r.ui->keyUp(Key::Add);
    ok(heardFrom(h) == SRC_STEPS && has(r.ui->toast(), "LANE 3 PRINTED"), std::string("kept: ") + (r.ui->toast() ? r.ui->toast() : ""));
    r.ui->keyDown(Key::Osc1);   // the sine key held, and the lane's own: back into the World on show
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.ui->keyUp(Key::Osc1);
    ok(heardFrom(h) == SRC_WORLD && h.world == slot && h.channel == channel && !ownSounds(h), "back in its World, and its kept steps rest");
}

static void longGround() {
    play::Script s;
    std::string err;
    play::parseScript("project demo\nseed 1\nbars 10\n1.1.0 key Play tap\n", "long", s, err);
    play::Runner r(s);
    r.pj->grounds[0].bars = 8;
    r.run(s);
    r.ui->keyDown(Key::Add);
    r.ui->keyUp(Key::Add);
    ok(has(r.ui->toast(), "ONLY 4 BARS KEPT"), std::string("a Ground of 8 bars: ") + (r.ui->toast() ? r.ui->toast() : ""));
}

// ---- 4. PRINT never takes a step it has not heard (fresh audit, ergonomics 3): pressed at every beat from PLAY on, and into the next Ground, a lane is
// either left alone, and the panel says why, or it has a whole pass
static void wholePass() {
    int refused = 0, printed = 0;
    for (int to = 0; to < 2; ++to)
        for (int beat = 0; beat < 40; ++beat) {
            const int first = to * 4;   // (the demo's Ground 1 is four bars)
            const std::string at = std::to_string(first + beat / 4 + 1) + "." + std::to_string(beat % 4 + 1) + ".6";
            play::Script s;
            std::string err;
            play::parseScript("project demo\nseed 1\nbars " + std::to_string(first + beat / 4 + 1) + "\n1.1.0 key Play tap\n" + (to ? "1.2.0 key Right tap\n" : "") + at + " key Add tap\n", "pass", s, err);
            play::Runner r(s);
            const Ground was = r.pj->grounds[to];
            std::string said;
            size_t next = 0;
            for (uint32_t b = 0; b < s.end && next < s.ev.size(); ++b) {   // (up to the press, and what it says)
                r.sv.now = r.msOf(b);
                for (; next < s.ev.size() && s.ev[next].block == b; ++next) {
                    r.apply(s.ev[next]);
                    if (s.ev[next].id == (uint8_t)Key::Add && r.ui->toast()) said = r.ui->toast();
                }
                r.ui->tick();
                r.seq->process(play::kBlock, r.sv.now);
            }
            const std::string name = "Ground " + std::to_string(to + 1) + ", beat " + std::to_string(beat + 1) + ": ";
            const bool whole = r.ring->heard(to) >= was.bars * cap::kStepsPerBar;
            ok(to || whole == (beat >= was.bars * 4), name + "a pass from PLAY is the Ground's length");
            ok(r.tp.pat == to, name + "that Ground plays");
            ok(has(said.c_str(), whole ? "PRINTED" : "WHOLE PASS"), name + said);
            if (!whole) ok(!memcmp(&was, &r.pj->grounds[to], sizeof(was)), name + "refused, and not a step has changed");
            ++(whole ? printed : refused);
        }
    ok(refused && printed, "(both happened)");
}

int main() {
    const bool five = feelFive();
    offsets();
    printMidStep();
    undoUnderPhrase();
    edges();
    wholePass();
    backToItsWorld();
    longGround();
    printf("feel 5 %s\n", five ? "pass" : "fail");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
