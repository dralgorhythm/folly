#include "app/Sequencer.h"

#include <string.h>

#include "core/NoteEvent.h"
#include "worlds/Registry.h"

namespace app {

using core::posOf;
using core::kPosPerStep;
using core::ProbeKind;
using core::Why;

static constexpr uint8_t kStepOrigin = (uint8_t)core::Origin::Step;
static constexpr uint8_t kWorldOrigin = (uint8_t)core::Origin::World;
static constexpr int kCopies = 2;   // a world slot, and its TEMP shadow's home copy
static constexpr uint8_t kFollowOrigin = (uint8_t)core::Origin::Follow;

uint32_t Sequencer::draw(int li, uint8_t purpose, uint32_t k) const {
    return core::nth(core::rnd(runSeed_, (uint8_t)li, core::tickOf(dice_, 0), purpose), k);
}

// (a sample count is far under 2^32 for the first 27 hours of a run: that conversion is one instruction on the M7, where the 64-bit one is
// a library call. The same number either way.)
static uint64_t down(double s) { return s > 0 ? (s < 4294967296.0 ? (uint64_t)(uint32_t)s : (uint64_t)s) : 0; }

// K3 board counters (Sequencer::Cycles): a span adds its cycles and a count to the current block's split. Compiled only with DBOY_SEQ_CYCLES.
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
namespace {
struct Span {
    uint32_t (*f)();
    uint32_t& sum;
    uint16_t& n;
    uint32_t t0;
    Span(uint32_t (*fn)(), uint32_t& s, uint16_t& c) : f(fn), sum(s), n(c), t0(fn ? fn() : 0) {}
    ~Span() { if (f) { sum += f() - t0; ++n; } }
};
}  // namespace
#define SEQ_SPAN(sum, count) Span seqSpan_(cyc_, cur_.sum, cur_.count)
#else
#define SEQ_SPAN(sum, count) (void)0
#endif

uint64_t Sequencer::lineSample(core::TickPos line) {
    if (line != lineKey_) { lineKey_ = line; lineAt_ = down(ticks_.sampleOf(line)); }   // (every change to ticks_ clears the key)
    return lineAt_;
}

uint64_t Sequencer::timeOf(const Ev& e) const {
    SEQ_SPAN(place, nPlace);
    const double s = ticks_.sampleOf(e.pos);
    uint64_t at;
    if (e.rule == Fixed || e.rule == Live) return e.at;
    if (e.rule == After) {
        const uint64_t d = down(s - ticks_.sampleOf(e.from));
        at = e.base + (d > 0 ? d : 1);
    } else if (e.rule == Near) {
        at = down(s + 0.5);
    } else {
        const double b = ticks_.sampleOf(e.from);
        at = down(b) + down(s - b + 0.5) + e.lag;
    }
    return at < e.minAt ? e.minAt : at;
}

void Sequencer::sink(int i, uint8_t slot) {
    for (;;) {
        int c = 2 * i + 1;
        if (c >= count_) break;
        if (c + 1 < count_ && before(heap_[c + 1], heap_[c])) ++c;
        if (!before(heap_[c], slot)) break;
        heap_[i] = heap_[c];
        i = c;
    }
    heap_[i] = slot;
}

void Sequencer::retime(core::TickPos from) {
    ++clockGen_;   // (every new anchor comes through here, so the worlds' due times follow it)
    bool moved = false;
    for (int i = 0; i < count_; ++i) {
        Ev& e = ev_[heap_[i]];
        if (e.pos >= from) { e.at = timeOf(e); moved = true; }
    }
    if (!moved) return;
    for (int i = count_ / 2 - 1; i >= 0; --i) sink(i, heap_[i]);   // heapify (seq is kept, so equal times keep their order)
}

void Sequencer::enter(uint8_t slot) {
    SEQ_SPAN(queue, nQueue);
    ev_[slot].seq = seq_++;
    int i = count_++;
    while (i > 0) {   // sift up
        const int p = (i - 1) / 2;
        if (!before(slot, heap_[p])) break;
        heap_[i] = heap_[p];
        i = p;
    }
    heap_[i] = slot;
}

void Sequencer::removeAt(int i) {
    SEQ_SPAN(queue, nQueue);
    const uint8_t slot = heap_[i], last = heap_[--count_];
    if (i < count_) {   // the last one fills the hole: up if it is earlier than the hole's parent, else down
        int j = i;
        while (j > 0 && before(last, heap_[(j - 1) / 2])) { heap_[j] = heap_[(j - 1) / 2]; j = (j - 1) / 2; }
        if (j == i) sink(i, last);
        else heap_[j] = last;
    }
    give(slot);
}

// A full queue (C1 rule 4): an end that cannot wait is delivered now (an early release, never a hanging note); a start makes room by dropping the
// queued start with the highest rank number above its own (Energy's order: the least essential goes), else it is dropped itself. A dropped
// start is never silent: the trace says why.
__attribute__((noinline, cold)) bool Sequencer::makeRoom(const Ev& in) {
    if (in.fx != 0) return false;
    if (!in.start) { sink_.noteOff(in.note.part, in.handle, 0); return false; }
    int worst = -1;
    for (int i = 0; i < count_; ++i) {
        const Ev& q = ev_[heap_[i]];
        if (q.fx == 0 && q.start && q.note.rank > in.note.rank && (worst < 0 || q.note.rank > ev_[heap_[worst]].note.rank)) worst = i;
    }
    const Ev& gone = worst < 0 ? in : ev_[heap_[worst]];
    probe(ProbeKind::Silenced, gone.note.tick, gone.note.lane, gone.ghost ? kWorldOrigin : kStepOrigin, (int)Why::QueueFull);
    if (worst < 0) { forget(in); return false; }
    forget(ev_[heap_[worst]]);
    removeAt(worst);
    return true;
}

void Sequencer::push(const Ev& in) {
    if (count_ >= kQueue && !makeRoom(in)) return;
    const uint8_t slot = take();
    ev_[slot] = in;
    enter(slot);
}

uint8_t Sequencer::pop() {
    SEQ_SPAN(queue, nQueue);
    const uint8_t first = heap_[0], last = heap_[--count_];
    if (count_ > 0) sink(0, last);   // the last one, sifted down from the root
    return first;
}

void Sequencer::dropStarts() {
    // STOP: notes not yet started are dropped; the ends of the ones sounding still come at their time, so every gate completes
    uint8_t keep[kQueue];
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        const uint8_t slot = heap_[i];
        if (!ev_[slot].start && ev_[slot].fx == 0) { ev_[slot].rule = Fixed; keep[n++] = slot; }   // (the effects locks go with it: below)
        else { forget(ev_[slot]); give(slot); }
    }
    count_ = 0;
    for (int i = 0; i < n; ++i) enter(keep[i]);   // rebuild the heap (renumbered in the order they lay in it, as ever)
    sink_.fxReleaseAll();
    for (int li = 0; li < kLanes; ++li)
        if (sliceMode(li) == SLICE_SYNC) sink_.sliceCut(laneSound(li), li);
}

void Sequencer::deliver(uint64_t end, uint32_t nowMs) {
    // everything due in this block, in time order (a start that is due now may queue an end that is also due now)
    while (count_ > 0 && top().at < end) {
        const uint8_t slot = pop();
        Ev& e = ev_[slot];   // (nothing takes a slot until this one is given back or entered again, so it stays whole)
        const int off = e.at > clock_ ? (int)(e.at - clock_) : 0;
        if (e.fx == 1) {
            sink_.fxSet(e.note.lane, e.note.part, e.note.locks, e.note.nLocks, e.token, off);
        } else if (e.fx == 2) {
            sink_.fxRelease(e.note.lane, e.token, off);
        } else if (e.start) {
            if (e.side) {   // a shadowed world's hit (TEMP): it sounds only from its side of the landing, and is counted when it does
                if (!sidePlays(e)) { forget(e); give(slot); continue; }
                const int li = e.note.lane;
                probe(ProbeKind::Hit, e.note.tick, li, kWorldOrigin, clampi((int)(e.note.vel01 * 127.0f + 0.5f), 1, 127));
                if (ring_) ring_->keep(li, e.note.tick, e.note.pattern, e.notch, (int)(e.note.vel01 * 127.0f + 0.5f), pj_.grounds[e.note.pattern].lanes[li].gate, kNoStep);
                tp_.hitAtMs[li] = nowMs;
                counted(li);
            }
            if (e.ghost) ghost_[e.note.lane] |= 1ull << (e.ghost - 1);
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
            int32_t h;
            if (laneSampler(e.note.lane)) { SEQ_SPAN(onSampler, nOnSampler); h = sink_.noteOn(e.note, off); }
            else { SEQ_SPAN(onSynth, nOnSynth); h = sink_.noteOn(e.note, off); }
#else
            const int32_t h = sink_.noteOn(e.note, off);
#endif
            if (h >= 0) {   // the start becomes its own end, in the same slot
                e.start = false;
                e.handle = h;
                if (e.rule == Live) {   // a lane key's note: its end a fixed time later, whatever the transport does
                    e.at = e.at + e.gate;
                    e.rule = Fixed;
                } else {
                    e.from = e.pos;
                    e.pos = e.pos + e.gate;
                    e.rule = After;
                    e.base = e.at;
                    e.lag = 0;
                    e.at = timeOf(e);
                }
                enter(slot);
                continue;
            }
        } else {
            SEQ_SPAN(off, nOff);
            sink_.noteOff(e.note.part, e.handle, off);
        }
        give(slot);
    }
}

__attribute__((noinline)) void Sequencer::playLive(int frames) {   // (out of line: the empty-ring look in process() is all a block without taps pays)
    LiveHit h;
    while (tp_.live.pop(h)) {
        const int li = h.lane;
        if (li >= kLanes) continue;
        const bool smp = laneSampler(li);
        Ev e;
        e.pos = 0;
        e.from = 0;
        e.base = 0;
        e.minAt = 0;
        e.lag = 0;
        e.rule = Live;
        e.start = true;
        e.handle = -1;
        e.fx = 0;
        e.ghost = 0;
        e.side = 0;   // (not a TEMP shadow's hit: deliver would drop it on the wrong side of a landing)
        e.notch = 0;
        e.token = 0;
        // the sample it was pressed on, a block later: the main loop reads keys between frames, so every tap waits the same one block
        e.at = clock_ + (uint64_t)(h.frame < frames ? h.frame : frames - 1);
        e.gate = (uint32_t)(stepSamples() + 0.5);   // one step long, at the project's tempo
        e.note = NoteStart{};
        e.note.part = laneSound(li);
        e.note.pattern = tp_.pat;
        e.note.lane = (uint8_t)li;
        e.note.vel01 = (float)(h.vel / 127.0 * laneLevel(li));
        e.note.slice = -1;
        e.note.sampler = smp ? 1 : 0;
        const Follow f = smp ? Follow::Free : laneFollowOf(head(li));   // a KEY or CHORD lane plays its BASE in the chord sounding now
        const int notch = head(li).base + (h.notch == kLiveBase ? 0 : h.notch);   // a note key (H04c): notches over BASE
        e.note.pitch = (int8_t)(smp ? 0 : clampi(f == Follow::Free ? scaled(laneRoot(li)) : harmonyNote(laneRoot(li), f, notch, chordAt(chord_.at)), 0, 127));
        e.note.tick = core::tickOf(tp_.gstep >= 0 ? (uint32_t)tp_.gstep : 0u, 0);
        e.note.nLocks = 0;
        tp_.hitAtMs[li] = lastMs_;
        probe(ProbeKind::Hit, e.note.tick, li, (uint8_t)core::Origin::Live, h.vel);
        push(e);
        if (h.rec && running_ && tp_.gstep >= 0) {
            // where it fell: in ticks from the last step played, on that step's own length (swing and tempo as they are now)
            const uint32_t g = (uint32_t)tp_.gstep;
            const double s0 = ticks_.sampleOfStep(g), s1 = ticks_.sampleOfStep(g + 1);
            const double into = s1 > s0 ? ((double)e.at - s0) / (s1 - s0) : 0.0;
            const int64_t t = (int64_t)g * cap::kTicksPerStep + (int64_t)(into * cap::kTicksPerStep + (into >= 0 ? 0.5 : -0.5));
            const int64_t slot = (t + cap::kTicksPerStep / 2) / cap::kTicksPerStep;   // the nearest step
            const int64_t ps = (int64_t)tp_.pstep - 1 + (slot - (int64_t)g);           // (pstep is one past the step played)
            if (ps >= 0) tp_.recorded.push(RecHit{(uint8_t)li, h.vel, (int8_t)(t - slot * cap::kTicksPerStep), (uint16_t)ps, h.notch});
        }
    }
}

void Sequencer::process(int frames, uint32_t nowMs) {
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
    struct Block {   // the block's split: started here, kept at every return if it is the costliest yet
        Sequencer& q;
        uint32_t t0;
        explicit Block(Sequencer& s) : q(s), t0(0) { if (q.cyc_) { q.cur_ = Cycles{}; t0 = q.cyc_(); } }
        ~Block() {
            if (!q.cyc_) return;
            q.cur_.total = q.cyc_() - t0;
            if (q.cur_.total > q.worst_.total) q.worst_ = q.cur_;
        }
    } block(*this);
#endif
    const uint64_t end = clock_ + (uint64_t)frames;
    if (tp_.live.waiting()) { lastMs_ = nowMs; playLive(frames); }   // (before the steps: a tap and a step on one sample keep that order)
    landings_.take(tp_.landings);   // (a change posted in this block can land on a step in it)
    if (landings_.waiting()) tempEarly(end);
    if (nGlide_) glide();
    if (running_ && tp_.playGen != gen_) {   // STOP and PLAY again between two blocks: the old run ends here
        dropStarts();
        running_ = false;
        ending_ = false;
        land(0, 0, true);   // what waited for this run's bar line lands now, before the new run
    }
    if (!tp_.playing) {
        readTempo();
        tp_.extSteps = 0;   // (a clock's steps are for this run)
        if (running_) { dropStarts(); running_ = false; ending_ = false; tp_.shownStep = -1; }
        land(0, 0, true);   // stopped: nothing waits for a bar line that will not come
        if (nGlide_) glidesEnd();
        tp_.energy = ground().rest;
        deliver(end, nowMs);
        clock_ = end;
        return;
    }
    if (!running_) {   // PLAY: the first step falls on the start of this block
        running_ = true;
        ending_ = false;
        gen_ = tp_.playGen;
        runSeed_ = seed_;   // (a reseed during a run waits for the next PLAY)
        readTempo();
        ramp_.reset();
        energy_ = ground().rest;   // (a run starts at rest: the first step reports no change)
        ticks_.start((uint32_t)(tp_.gstep + 1), (double)clock_, stepSamples(), swing());   // (gstep is -1 after a PLAY from the UI)
        lineKey_ = kNoLine;
        clockBpm_ = bpm();
        clockSwing_ = swing();
        ++clockGen_;
        startWorlds();
        startHarmony(core::tickOf((uint32_t)(tp_.gstep + 1), 0));
        early_ = 0;
        heardEarly_ = heardNow_ = 0;
        groundPass_ = 0;
        if (ring_) ring_->restart();
    }
    if (tp_.reread) rereadNext(nowMs);   // (a lane PRINT rewrote between two lines: its next step may start before its line)
    const int32_t stepBefore = tp_.gstep;
    for (;;) {
        const uint32_t next = (uint32_t)(tp_.gstep + 1);   // the step to play next (gstep is -1 before the first)
        if (!tp_.clockExt && (clockBpm_ != bpm() || clockSwing_ != swing()) && next >= ticks_.anchorStep()) {
            // a tempo or swing edit takes hold at the next step; what is queued from there on moves with it
            ticks_.setTempoAt(next, stepSamples(), swing());
            lineKey_ = kNoLine;
            clockBpm_ = bpm();
            clockSwing_ = swing();
            retime(posOf(core::tickOf(next, 0)));
        }
        const double at = ticks_.sampleOfStep(next);
        if (ending_) {   // a song that stops: the last step has sounded for its full length
            if (at < (double)end) {
                tp_.playing = 0;
                tp_.songPlaying = 0;
                tp_.pstep = 0;
                tp_.gstep = -1;
                tp_.shownStep = -1;
                tp_.songEnds = tp_.songEnds + 1;
                running_ = false;   // not a STOP: what is queued (a strum's last notes) still plays, where it was placed
                ending_ = false;
                for (int i = 0; i < count_; ++i) ev_[heap_[i]].rule = Fixed;
            }
            break;
        }
        if (tp_.clockExt) {   // a clock from outside: each step falls when it says, on this block; inside it, at the tempo's step length
            if (tp_.extSteps == 0) break;
            tp_.extSteps = (uint16_t)(tp_.extSteps - 1);
            ticks_.start(next, (double)clock_, stepSamples(), 0);
            lineKey_ = kNoLine;
            clockBpm_ = bpm();
            clockSwing_ = 0;
            retime(posOf(core::tickOf(next, 0)));
            step(nowMs);
            continue;
        }
        if (at >= (double)end) break;
        step(nowMs);
    }
    if (tp_.gstep >= 0 && (uint32_t)tp_.gstep >= worldStep_) runWorlds(end, nowMs, tp_.gstep != stepBefore);
    deliver(end, nowMs);
    clock_ = end;
}

void Sequencer::step(uint32_t nowMs) {
    SEQ_SPAN(step, nStep);
    tp_.gstep = tp_.gstep + 1;
    const uint32_t g = (uint32_t)tp_.gstep;
    const core::Tick tick = core::tickOf(g, 0);
    const core::TickPos at = posOf(tick);
    const int ps = tp_.pstep;
    cardsStep(tick, (uint32_t)ps);     // before the landings: a card landing on this line counts its steps from the next
    land(tick, (uint32_t)ps, false);   // before the step is read: a change on this line plays from it
    energize(tick, (uint32_t)ps);
    stepHarmony(tick, ps);   // (after land(): a Ground that landed on this line starts its progression)
    tp_.shownStep = (int16_t)ps;
    if (ring_) ring_->mark(tp_.gstep, ps);
    heardLanes_ = 0;   // the lanes some slot hears this step (most steps: none, and no lane pays for hear())
    static_assert(kLanes <= 32, "heardLanes_ is a lane mask");
    for (int s = 0; s < cap::kWorldSlots; ++s) if (ground().worlds[s].hear < kLanes) heardLanes_ |= 1u << ground().worlds[s].hear;
    heardNow_ = heardEarly_;   // the heard lanes whose step on this line was heard a step ahead (hearAhead)
    heardEarly_ = 0;
    // The step after this one, read now when it starts before its line (a negative timing offset) so it can sound there; on a wrap only when
    // the same Ground plays on (a queued Ground's first step plays on its line).
    const int nextPs = ps + 1 < groundLen() ? ps + 1 : tp_.nextPat < 0 ? 0 : -1;
    const Ground& gr = ground();   // model: the playing Ground, read once a step (its lanes' lengths, the offsets)
    gr_ = &gr;   // (playStep reads it too)
    const bool fill = energy_ >= EN_LIFT;   // a Euclid rhythm's added hits (rank 2)
    lifted_ = energy_ == EN_PEAK && gr.rest < EN_PEAK;   // FILL has lifted the band: each lane's Energy response (L13)
    uint32_t follow = 0;
    for (int li = 0; li < kLanes; ++li) follow |= (uint32_t)(gr.lanes[li].source == SRC_FOLLOW) << li;   // model:
    if (follow | followLanes_) findFollowers(follow);   // (most Grounds: no FOLLOW lane, and followers_ stays clear)
    dice_ = g;
    const uint32_t cardLanes = tp_.cards.carded;
    for (int li = 0; li < kLanes; ++li) {
        const int len = gr.lanes[li].len;   // model:
        const int mode = sliceMode(li);
        const bool syncing = mode == SLICE_SYNC;
        const uint8_t part = laneSound(li);
        bool playedEarly = false;
        if (early_) {   // (none, almost always: one test a step)
            const uint16_t bit = (uint16_t)(1u << li);
            playedEarly = (early_ & bit) != 0;
            early_ &= (uint16_t)~bit;
        }
        if (gr.lanes[li].source == SRC_FOLLOW) continue;   // model: its hits are its target's (echoNote, hitFollowers)
        if (laneMuted(li) || len == 0) {
            if (syncing) sink_.sliceCut(part, li);
            else if (len > 0 && stepPlays(li, ps % len, fill)) probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted);
            continue;
        }
        const int i = ps % len;
        ghost_[li] &= ~(1ull << i);   // this pass's world hits light it again as they sound
        const LaneHead& h = head(li);
        if (h.source == SRC_WORLD && h.combine != COMB_BOTH) continue;   // its steps only gate the world's hits (tapHit)
        if (syncing) { syncLane(li, nowMs, i); continue; }
        const bool carded = cardLanes >> li & 1;   // a card masks, halves, doubles or chops this lane (most steps: none)
        if (carded && tp_.cards.rate[li]) { ratedStep(li, len, mode, at, (uint32_t)ps, fill, nowMs); continue; }   // (no early read on a halved or doubled lane)
        if (!playedEarly && stepPlays(li, i, fill) && !(carded && cardMasked(li, (uint32_t)ps, tick))) {
            const StepCore& sc = stepAt(gr, li, i);
            const int micro = sc.micro > 0 ? sc.micro : 0;
            if (passes(li, sc.cond, (uint32_t)ps, at, micro)) playStep(li, i, mode, at, micro, (uint32_t)ps, nowMs);   // (a negative offset not read a step ahead, at PLAY or a Ground change: on the line)
        }
        if (heardNow_) heardNow_ &= ~(1u << li);   // (spent on this line's step: one read early below hears as it is read)
        if (nextPs < 0) continue;
        const int j = nextPs == 0 || i + 1 >= len ? 0 : i + 1;   // ((ps + 1) % len)
        const StepCore& sj = stepAt(gr, li, j);
        const int early = sj.micro;
        if (early >= 0) {   // (a card's mask on the next step: not heard ahead, and traced on its own line)
            if ((heardLanes_ >> li & 1) && !(carded && (tp_.cards.mask[li] >> ((uint32_t)(ps + 1) % cap::kStepsPerBar) & 1)))
                hearAhead(li, j, (uint32_t)ps + 1, at + kPosPerStep + (core::TickPos)early * core::kPosPerTick, g + 1, fill);
            continue;
        }
        readEarly(li, j, mode, at + kPosPerStep, early, (uint32_t)ps + 1, g, fill, carded, nowMs);
    }
    tp_.pstep = (uint16_t)(ps + 1);
    if (tp_.pstep >= groundLen() && !patternEnd()) ending_ = true;   // a song that stops: let the last step sound, then stop
    readTempo();   // (the Ground the next step plays in: a new one's tempo holds from its first step)
}

void Sequencer::energize(core::Tick t, uint32_t place) {
    const uint8_t was = energy_;
    energy_ = ramp_.step(place, tp_.fillLanded, ground().rest);
    tp_.energy = energy_;
    if (energy_ != was) {
        const uint32_t v = energy_ * 65535u / EN_PEAK;
        probe(ProbeKind::Energy, t, energy_, (int)(v >> 8), (int)(v & 0xff));
    }
}

// Whether step `place`'s hit on lane li is its last in the bar: no later step before the bar line (or the Ground's wrap) would sound at this
// Energy (chance aside). At most a bar of steps, and only for a lifted lane that ratchets.
bool Sequencer::lastHitOfBar(int li, uint32_t place, bool lift) const {
    const int len = laneLen(li);
    for (uint32_t p = place + 1; p % cap::kStepsPerBar != 0 && p < (uint32_t)groundLen(); ++p) {
        const int i = (int)(p % (uint32_t)len);
        const StepCore& sc = core(li, i);
        if (stepPlays(li, i, lift) && !belowWindow(sc, energy_) && !aboveWindow(sc, energy_) && condPlays(sc.cond, energy_)) return false;
    }
    return true;
}

// A step's pass conditions (L2): FIRST plays on the lane's first pass since the Ground landed, A of B on pass A of every B. (The FILL conditions
// are Energy's, P03.) Any other condition passes here.
static bool passPlays(uint8_t cond, uint32_t pass) {
    if (cond == COND_FIRST) return pass == 0;
    if (cond < kCondAofB) return true;
    const uint32_t b = (uint32_t)condB(cond);
    return pass % b == (uint32_t)(condA(cond) - 1);
}

void Sequencer::findFollowers(uint32_t lanes) {
    const Ground& g = ground();
    followLanes_ = lanes;
    memset(followers_, 0, sizeof(followers_));
    for (uint32_t fl = lanes; fl; fl &= fl - 1) {
        const int f = __builtin_ctz(fl);
        int t = g.lanes[f].follow;
        for (int hop = 0; hop < kLanes && t < kLanes && g.lanes[t].source == SRC_FOLLOW; ++hop) t = g.lanes[t].follow;   // to the chain's end
        if (t < kLanes && t != f && g.lanes[t].source != SRC_FOLLOW) followers_[t] |= (uint16_t)(1u << f);
    }
}

void Sequencer::echoNote(const Ev& src, int target, int raw) {
    for (uint32_t fl = followers_[target]; fl; fl &= fl - 1) {
        const int f = __builtin_ctz(fl);
        if (laneMuted(f)) continue;
        Ev e = src;   // same place, gate and velocity: the target's hit, on f's sound, from f's root (its own scale step as the target's note)
        const bool smp = laneSampler(f);
        int pitch = raw - rootOf(target) + rootOf(f);
        if (!smp) pitch = scaled(pitch);
        e.note.part = laneSound(f);
        e.note.lane = (uint8_t)f;
        e.note.pitch = (int8_t)clampi(pitch, smp ? -48 : 0, smp ? 48 : 127);
        e.note.sampler = smp ? 1 : 0;
        e.note.slice = -1;
        e.note.sliceRev = 0;
        e.note.nLocks = 0;   // (the target's locks name its engine's parameters, not f's)
        e.note.ahead = NoteStart::kNoAhead;
        e.ghost = 0;
        push(e);
    }
}

void Sequencer::hitFollowers(int li, const HitInfo& h, uint32_t nowMs) {
    for (uint32_t fl = followers_[li]; fl; fl &= fl - 1) {
        const int l = __builtin_ctz(fl);
        if (laneMuted(l)) { probe(ProbeKind::Silenced, h.t, l, kFollowOrigin, (int)Why::Muted); continue; }
        probe(ProbeKind::Hit, h.t, l, kFollowOrigin, h.vel);
        tp_.hitAtMs[l] = nowMs;
        counted(l);
        if (ring_) ring_->keep(l, h.t, h.ground, h.note, h.vel, h.gate, kNoStep);   // (no step of its own to copy locks from)
        if (heardLanes_ >> l & 1) hear(l, h.t, h.vel, h.value, h.rank, h.from);
    }
}

bool Sequencer::condPasses(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro) {
    if (passPlays(cond, lanePass(li, place))) return true;
    probe(ProbeKind::Silenced, core::tickAt(line + (core::TickPos)((int64_t)micro * (int64_t)core::kPosPerTick)), li, kStepOrigin, (int)Why::Condition);
    return false;
}

// Lane li's next step j, starting before its line (micro < 0), read a step ahead: the step before reads it (step), or a lane rewritten between
// two lines does (rereadNext). Its dice are its own step's, as if read on its line; its line then skips it.
void Sequencer::readEarly(int li, int j, int mode, core::TickPos line, int micro, uint32_t place, uint32_t g, bool fill, bool carded, uint32_t nowMs) {
    if (!stepPlays(li, j, fill) || (carded && cardMasked(li, place, core::tickOf(g, 0)))) return;
    if (!passes(li, stepAt(*gr_, li, j).cond, place, line, micro)) return;
    dice_ = g + 1;
    playStep(li, j, mode, line, micro, place, nowMs);
    dice_ = g;
    early_ |= (uint16_t)(1u << li);
}

// Lanes the main loop rewrote since the last step line (tp_.reread: PRINT). The step before has read each one's next step as it was, so a next
// step that now starts before its line is read here: on its tick, or (its start already gone) at once, never later than its line (#456).
// The conditions are step()'s.
void Sequencer::rereadNext(uint32_t nowMs) {
    const uint16_t lanes = tp_.reread;
    tp_.reread = 0;
    if (!running_ || tp_.gstep < 0 || tp_.clockExt) return;   // (before the first line, or a clock from outside: the line reads it)
    const int ps = tp_.pstep - 1;   // the step just read
    const int nextPs = ps + 1 < groundLen() ? ps + 1 : tp_.nextPat < 0 ? 0 : -1;
    if (ps < 0 || nextPs < 0) return;   // (a queued Ground's first step plays on its line)
    const uint32_t g = (uint32_t)tp_.gstep;
    const core::TickPos next = posOf(core::tickOf(g + 1, 0));
    const Ground& gr = ground();
    gr_ = &gr;
    const bool fill = energy_ >= EN_LIFT;
    for (int li = 0; li < kLanes; ++li) {
        if (!(lanes >> li & 1) || (early_ >> li & 1)) continue;
        const int len = gr.lanes[li].len;
        if (len == 0 || gr.lanes[li].source == SRC_FOLLOW || laneMuted(li)) continue;
        const LaneHead& h = head(li);
        if (h.source == SRC_WORLD && h.combine != COMB_BOTH) continue;
        const int mode = sliceMode(li);
        if (mode == SLICE_SYNC) continue;
        const bool carded = tp_.cards.carded >> li & 1;
        if (carded && tp_.cards.rate[li]) continue;
        const int i = ps % len;
        const int j = nextPs == 0 || i + 1 >= len ? 0 : i + 1;
        const int micro = stepAt(gr, li, j).micro;
        if (micro < 0) readEarly(li, j, mode, next, micro, (uint32_t)ps + 1, g, fill, carded, nowMs);
    }
}

// Step i of lane li (its slice mode `mode`), whose line is `line`, sounding `micro` ticks off it (its conditions passed): its chance, slice,
// notes and effects locks. Its dice are step dice_'s.
void Sequencer::playStep(int li, int i, int mode, core::TickPos line, int micro, uint32_t place, uint32_t nowMs) {
    const core::TickPos at = micro ? line + (core::TickPos)((int64_t)micro * (int64_t)core::kPosPerTick) : line;
    const core::Tick tick = core::tickAt(at);
    const int pat = tp_.pat;
    const uint8_t part = laneSound(li);
    const bool sliced = mode != SLICE_OFF;
    // Energy (app/Energy.h): the step's window and FILL conditions, then the lane's response when FILL has lifted the band (L13). A step read a
    // step early (a negative offset) is judged at this line's Energy.
    const StepCore& sc = stepAt(*gr_, li, i);
    const int energy = energy_;
    if (!playsAtAnyEnergy(sc)) {   // (most steps: one test)
        if (belowWindow(sc, energy) || aboveWindow(sc, energy)) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)(belowWindow(sc, energy) ? Why::BelowEnergy : Why::AboveEnergy));
            return;
        }
        if (!condPlays(sc.cond, energy)) { probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Condition); return; }
    }
    Lock all[kLocksPerStep];
    int nAll = 0;
    StepRead st;
    {
        SEQ_SPAN(read, nRead);   // K6: the step's fields and its locks (the lock pool search), inside step
        st = stepRead(li, i, all, &nAll);
    }
    int ratchets = ratchet(sc);
    if ((tp_.cards.carded >> li & 1) && tp_.cards.repeat[li] > ratchets) ratchets = tp_.cards.repeat[li];   // a card chops the lane (Chop It Up)
    if (lifted_) {
        const uint8_t resp = gr_->lanes[li].energy;
        if (resp & ER_ACCENT) st.vel = st.vel * 5 / 4 < 127 ? st.vel * 5 / 4 : 127;   // accent: a quarter again (medium, Jordan's pick), to the top
        if ((resp & ER_RATCHET) && ratchets < kFillRatchets && lastHitOfBar(li, place, true)) ratchets = kFillRatchets;
    }
    if (st.prob < 100 && !chance(li, core::purpose::Probability, 0, st.prob, 100)) {
        probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
        return;
    }
    int slice = -1;
    uint8_t sliceRev = 0;
    if (sliced) {   // a step plays the slice of its place in the lane, the one it locks, or (RANDOM) any
        int sample = laneSample(li);   // (or the one the step locks)
        for (int k = 0; k < nAll; ++k) if (all[k].key == lockKey(PG_SMP, 0)) { sample = all[k].value; break; }
        const SliceMap* m = findSlices(pj_, sample);
        if (m) {
            slice = pickSlice(*m, li, i, i, 0, sliceRev);
            if (m->s[slice].flags & SLICE_MUTED) { probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted); return; }
        }
    }
    tp_.hitAtMs[li] = nowMs;
    counted(li);
    if (ring_) ring_->keep(li, tick, pat < kGrounds ? pat : 0, st.note, st.vel, st.gate, i);   // what PRINT keeps (app/Print.h)
    const bool smp = laneSampler(li);
    // one step becomes one or more notes: a single note, a chord (all at once, or strummed), or an arpeggio spread over the step
    const Follow f = smp ? Follow::Free : laneFollowOf(head(li));   // a sampler lane reads the note as a pitch offset in semitones
    int notes[kMaxChordNotes];
    const int nn = f == Follow::Free ? chordNotes((smp ? 0 : laneRoot(li)) + st.note, clampi(st.chord, 0, kChordCount - 1), st.inv, st.spread, notes)
                                     : pitchedNotes(li, f, st, chordAt(core::tickAt(line)), notes);   // KEY, CHORD: in key already, never scaled
    const bool scale = !smp && f == Follow::Free;   // the project scale: FREE synth lanes only
    const float vel01 = (float)(st.vel * laneLevel(li) / 127.0);
    const int hitVel = clampi((int)(vel01 * 127.0f + 0.5f), 1, 127);
    if ((heardLanes_ & ~heardNow_) >> li & 1) hear(li, tick, st.vel, 0, 0, kFromSteps);   // (a slot that follows this lane hears the step once, on its tick; heardNow_: it heard it a step ahead, hearAhead)
    const bool followed = followers_[li] != 0;
    const HitInfo hi{tick, (uint8_t)hitVel, 0, 0, kStepOrigin, kFromSteps, (uint8_t)(pat < kGrounds ? pat : 0), (int8_t)st.note, (uint8_t)st.gate, (uint8_t)i};   // (hitFollowers' view of this step's hit)
    Ev e;
    e.lag = 0;
    e.minAt = 0;
    e.base = 0;
    e.from = at < line ? at : line;   // (a step read early places from its own start: OnStep never places a note before `from`, #456)
    e.rule = OnStep;
    e.start = true;
    e.handle = -1;
    e.note.part = part;
    e.note.pattern = (uint8_t)pat;
    e.note.lane = (uint8_t)li;
    e.note.vel01 = vel01;
    e.note.slice = (int8_t)slice;
    e.note.sliceRev = sliceRev;
    e.note.rank = 0;
    e.note.value = 0;
    e.fx = 0;
    e.ghost = 0;
    e.side = 0;
    e.notch = 0;
    e.token = 0;
    // the sound locks go with each note; the effects locks (sends, amp) are the step's own: set at its start, let go at its end
    Lock fxl[kLocksPerStep];
    int nf = 0, ns = 0;
    for (int k = 0; k < nAll; ++k) {
        const Lock& lk = all[k];
        if (lockIsFx(lk.key)) fxl[nf++] = lk;
        else e.note.locks[ns++] = lk;
    }
    e.note.nLocks = (uint8_t)ns;
    if (nf) pushFxLocks(li, part, fxl, nf, at < line ? at : line, line + kPosPerStep);
    const uint64_t lineAt = lineSample(line);   // (the line's sample, read from the clock once per step for every lane: K4, step is memory-bound)
    // a note at `pos` (plus `lagSec`, a strum's), `gate` long; both in musical time, so the tick clock places them, swing and all
    auto emit = [&](core::TickPos pos, double lagSec, int pitch, uint32_t gate) {
        if (scale) pitch = scaled(pitch);
        e.note.pitch = (int8_t)clampi(pitch, smp ? -48 : 0, smp ? 48 : 127);
        e.note.sampler = smp ? 1 : 0;
        e.note.tick = core::tickAt(pos);
        e.pos = pos;
        e.lag = (uint32_t)(lagSec * sr_ + 0.5);
        e.gate = gate;
        e.at = pos == line ? lineAt + e.lag : timeOf(e);   // (on the line: timeOf's OnStep rule is down(b) + down(0.5) + lag, and minAt is 0)
        if (ns) reserve(e, ns);
        push(e);
    };
    const Arp& arp = laneArp(li);
    if (arp.mode > 0) {
        const int count = kArpRates[clampi(arp.rate, 0, kArpRateCount - 1)];
        const core::TickPos sub = kPosPerStep / (core::TickPos)count;   // (24 ticks hold every rate: 1 2 3 4 6 8)
        int seq[kMaxArpNotes];
        uint32_t k = 0;
        arpSeq(notes, nn, arp.mode, clampi(arp.oct, 1, 4), count, [&]() { return draw(li, core::purpose::Arp, k++) / 4294967296.0; }, seq);
        if (f != Follow::Free && head(li).stray)   // STRAY, each arpeggio note on its own tick
            for (int n = 0; n < count; ++n) seq[n] = strayed(li, head(li).stray, f, seq[n], core::tickAt(at + n * sub), 0);
        probe(ProbeKind::Hit, tick, li, kStepOrigin, hitVel);   // (an arpeggio already splits its step: a ratchet does not)
        if (followed) hitFollowers(li, hi, nowMs);
        for (int n = 0; n < count; ++n) {
            emit(at + n * sub, 0.0, seq[n], (uint32_t)(sub * arp.gate / 100));
            if (followed) echoNote(e, li, seq[n]);   // (its pitch before the scale; a KEY or CHORD lane's as it plays)
        }
    } else {
        uint32_t gate = (uint32_t)(kPosPerStep * st.gate / 32);
        if (f != Follow::Free && head(li).stray)   // STRAY, note k of the step on its k-th dice (a ratchet repeats the step's notes as they fell)
            for (int k = 0; k < nn; ++k) notes[k] = strayed(li, head(li).stray, f, notes[k], tick, (uint32_t)k);
        if (ratchets == 1) {
            probe(ProbeKind::Hit, tick, li, kStepOrigin, hitVel);
            if (followed) hitFollowers(li, hi, nowMs);
            for (int k = 0; k < nn; ++k) {
                emit(at, k * st.strum / 1000.0, notes[k], gate);
                if (followed) echoNote(e, li, notes[k]);
            }
        } else {   // a ratchet splits the step into even hits, each the step's notes, none longer than its share (32-bit: no division call)
            const uint32_t sub = (uint32_t)kPosPerStep / (uint32_t)ratchets;
            if (gate > sub) gate = sub;
            for (int r = 0; r < ratchets; ++r) {
                const core::TickPos pos = at + (core::TickPos)(r * sub);
                if (probe_) probe(ProbeKind::Hit, core::tickAt(pos), li, kStepOrigin, hitVel);
                if (followed) { HitInfo hr = hi; hr.t = core::tickAt(pos); hitFollowers(li, hr, nowMs); }
                for (int k = 0; k < nn; ++k) {
                    emit(pos, k * st.strum / 1000.0, notes[k], gate);
                    if (followed) echoNote(e, li, notes[k]);
                }
            }
        }
    }
}

void Sequencer::landDue(core::Tick t, uint32_t place, bool all) {
    landings_.land(place, all, [&](const core::Landing& l) {
        if (l.kind == core::LandKind::TempRelease) tempLand(t, l);
        else if (l.kind == core::LandKind::CardLand || l.kind == core::LandKind::CardLift) cardLand(t, l);
        else if (l.kind == core::LandKind::Chord) chordLand(t, l);
        else if (applyLanding(pj_, tp_, l)) probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
    });
}

// ---- cards (app/Cards.h). A card lands and lifts on its step line, like any change; a ramp steps and a spent LIFE lifts at each step line,
// before that line's landings, so a card's steps count from the line after it landed and a lift plays from the line it falls on.

void Sequencer::cardLand(core::Tick t, const core::Landing& l) {
    CardTable& c = tp_.cards;
    if (l.kind == core::LandKind::CardLand) {
        const CardDef* d = cardById(l.v);
        if (d && c.land(pj_, l.v, cardCtx(l.a))) probe(ProbeKind::CardLand, t, (int)d->slot, l.v >> 8, l.v & 0xff);
        return;
    }
    if (l.a >= kTableSlots) return;
    const uint16_t id = c.idAt((CardSlot)l.a);
    if (c.lift(pj_, (CardSlot)l.a, cardCtx(c.slot((CardSlot)l.a).coveredSel))) probe(ProbeKind::CardLift, t, l.a, id >> 8, id & 0xff);
}

void Sequencer::cardsMove(core::Tick t, uint32_t place) {
    CardTable& c = tp_.cards;
    uint16_t was[kTableSlots];
    for (int s = 0; s < kTableSlots; ++s) was[s] = c.idAt((CardSlot)s);
    for (uint32_t b = c.step(pj_, place, cardCtx(0)); b; b &= b - 1) {
        const int s = __builtin_ctz(b);
        probe(ProbeKind::CardLift, t, s, was[s] >> 8, was[s] & 0xff);
    }
}

// A lane a card halves (every other step line plays the next step, held twice as long) or doubles (two steps a line, the second half a step
// later). Masks, conditions, chance and Energy apply as on any step.
void Sequencer::ratedStep(int li, int len, int mode, core::TickPos at, uint32_t place, bool fill, uint32_t nowMs) {
    const core::Tick tick = core::tickAt(at);
    if (tp_.cards.rate[li] < 0) {
        if (place & 1) return;
        const int i = (int)((place / 2) % (uint32_t)len);
        if (stepPlays(li, i, fill) && !cardMasked(li, place, tick) && passes(li, core(li, i).cond, place, at, 0)) playStep(li, i, mode, at, 0, place, nowMs);
        return;
    }
    for (int k = 0; k < 2; ++k) {   // count-ok: two steps a line
        const int i = (int)((place * 2 + (uint32_t)k) % (uint32_t)len);
        const int micro = k * cap::kTicksPerStep / 2;
        if (stepPlays(li, i, fill) && !cardMasked(li, place, tick) && passes(li, core(li, i).cond, place, at, micro)) playStep(li, i, mode, at, micro, place, nowMs);
    }
}

// ---- TEMP (app/Temp.h). A release lands like any change, on its step line; when that line falls inside a block, tempEarly lands it at the
// block's start instead (at most a block, 0.7 ms, early), so the values are home in the recompose that block's notes play from.

void Sequencer::tempEarly(uint64_t end) {
    if (!running_ || !tp_.playing || tp_.playGen != gen_ || tp_.clockExt || ending_ || !landings_.has(core::LandKind::TempRelease)) return;
    const uint32_t next = (uint32_t)(tp_.gstep + 1);
    if (ticks_.sampleOfStep(next) >= (double)end) return;
    const core::Tick t = core::tickOf(next, 0);
    landings_.landIf((uint32_t)tp_.pstep, false, [](const core::Landing& l) { return l.kind == core::LandKind::TempRelease; },
                     [&](const core::Landing& l) { tempLand(t, l); });
}

void Sequencer::tempLand(core::Tick t, const core::Landing& l) {
    TempLog& lg = tp_.temp;
    if (l.v == lg.cancelled) { lg.landed = (uint8_t)l.v; return; }   // taken back: TEMP was pressed again before it landed, the hold goes on
    if (nGlide_) glidesEnd();
    const bool glides = l.a && running_;
    for (int i = 0, n = lg.n; i < n; ++i) {
        const TempEdit& e = lg.e[i];
        if (glides && e.glide && e.wide == 2) {
            const int16_t now = (int16_t)tempGet(pj_, e);
            glides_[nGlide_++] = Glide{e.off, now, e.home, now};
        } else {
            tempPut(pj_, e, e.home);
        }
    }
    glideFrom_ = clock_;
    glideLen_ = (uint32_t)(stepSamples() * cap::kStepsPerBeat);   // a beat at the tempo it lands in
    if (!glideLen_) glideLen_ = 1;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        Shadow& sh = shadow_[s];
        if (!sh.on || sh.landed) continue;
        sh.landed = true;
        shadowLand_[s][sh.par] = t;
    }
    probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);   // (the log is read before the main loop may take it back)
    lg.landed = (uint8_t)l.v;
}

void Sequencer::glide() {
    if (tp_.temp.held) { glidesEnd(); return; }   // a new hold starts from home
    const double p = (double)(clock_ - glideFrom_) / (double)glideLen_;
    int k = 0;
    for (int i = 0; i < nGlide_; ++i) {
        Glide& g = glides_[i];
        const TempEdit e{g.off, 0, 2, 0};
        if (tempGet(pj_, e) != g.last) continue;   // the player turned it on the way: theirs now
        const int v = p >= 1.0 ? g.to : g.from + (int)((g.to - g.from) * p);
        tempPut(pj_, e, v);
        g.last = (int16_t)v;
        if (p < 1.0) glides_[k++] = g;
    }
    nGlide_ = k;
}

void Sequencer::glidesEnd() {
    for (int i = 0; i < nGlide_; ++i) {
        const TempEdit e{glides_[i].off, 0, 2, 0};
        if (tempGet(pj_, e) == glides_[i].last) tempPut(pj_, e, glides_[i].to);
    }
    nGlide_ = 0;
}

int Sequencer::locksAhead(int li, Lock* out) const {
    const int len = laneLen(li);
    if (len <= 0 || laneMuted(li) || laneSampler(li)) return 0;
    const int i = tp_.pstep % len;   // the step step() reads next
    if (!stepPlays(li, i, tp_.energy >= EN_LIFT)) return 0;   // (the last step line's Energy: a guess, as the step is)
    Lock all[kLocksPerStep];
    int ns = 0;
    for (int k = 0, n = stepLocks(li, i, all); k < n; ++k)
        if (!lockIsFx(all[k].key)) out[ns++] = all[k];
    return ns;
}

void Sequencer::pushFxLocks(int li, int part, const Lock* locks, int n, core::TickPos here, core::TickPos until) {
    if (n <= 0 || count_ + 2 > kQueue) return;   // (the pair or neither: a set without its release would hold on)
    // it takes hold at `here` (its step's line, or its note when that is earlier) and lets go at `until`, where the next step starts (the tick
    // clock swings both)
    Ev f;
    memset(&f, 0, sizeof(f));
    f.fx = 1;
    f.pos = f.from = here;
    f.rule = OnStep;
    f.at = timeOf(f);
    f.token = ++fxToken_ ? fxToken_ : ++fxToken_;
    f.note.part = (uint8_t)part;
    f.note.lane = (uint8_t)li;
    f.note.nLocks = (uint8_t)n;
    for (int k = 0; k < n; ++k) f.note.locks[k] = locks[k];
    push(f);
    f.fx = 2;
    f.pos = until;
    f.rule = Near;
    f.minAt = f.at + 1;
    f.at = timeOf(f);
    f.note.nLocks = 0;
    push(f);
}

// `d`: which draw of this step on this lane (a sync lane picks for several slices in one step)
// `stepIx`: the step whose locks count; `pos`: the place that picks the slice when none is locked
int Sequencer::pickSlice(const SliceMap& m, int li, int stepIx, int pos, uint32_t d, uint8_t& rev) {
    using namespace core;
    const int locked = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_SLICE), laneSlice(li, SLC_SLICE));
    int k = (locked > 0 ? locked - 1 : pos) % m.count;
    const int pct = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_RANDOM), laneSlice(li, SLC_RANDOM));
    if (pct > 0 && chance(li, purpose::SliceRandom, d, pct, 127)) k = (int)below(draw(li, purpose::SliceChoice, d), (uint32_t)m.count);
    const int revPct = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_REVRND), laneSlice(li, SLC_REVRND));
    rev = revPct > 0 && chance(li, purpose::SliceRev, d, revPct, 127) ? 1 : 0;
    return k;
}

// A lane in SYNC: the loop runs on the song's clock, not the lane's rhythm. Each slice falls where it falls in the loop, so the loop keeps its feel at any tempo.
// The lane's own steps (as on screen) still count: a step's locks reach the slices it holds, a locked slice replaces them, its PROB can drop them.
static constexpr double kOnTheGrid = 0.05;   // of a step. A slice this early was cut at the zero crossing before its beat: it plays at its own time, but is that beat's

void Sequencer::syncLane(int li, uint32_t nowMs, int laneStep) {
    const SliceMap* m = findSlices(pj_, laneSample(li));
    if (!m || !m->frames) return;
    const int steps = kSliceBeats[clampi(laneSlice(li, SLC_BEATS), 0, kSliceBeatChoices - 1)] * 4;
    const int pos = tp_.gstep % steps;
    const core::Tick tick = core::tickOf((uint32_t)tp_.gstep, 0);
    const core::TickPos stepAt = posOf(tick);
    // swing moves the odd steps late, which stretches an even step and squeezes an odd one: the tick clock places the slices on that map, so they
    // stretch and squeeze with it and stay in order
    Ev e;
    e.lag = 0;
    e.minAt = 0;
    e.base = 0;
    e.from = stepAt;
    e.rule = OnStep;
    e.start = true;
    e.handle = -1;
    e.fx = 0;
    e.ghost = 0;
    e.side = 0;
    e.notch = 0;
    e.token = 0;
    e.note.rank = 0;
    e.note.value = 0;
    e.note.part = laneSound(li);
    e.note.pattern = tp_.pat;
    e.note.lane = (uint8_t)li;
    e.note.sampler = 1;
    // `d`: this candidate's draw index in the step. `at` and `len` in steps. `si`: the lane step that owns it
    auto fire = [&](int si, int place, uint32_t d, double at, double len) {
        uint8_t rev = 0;
        const int k = pickSlice(*m, li, si, place, d, rev);
        if (m->s[k].flags & SLICE_MUTED) { probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted); return; }
        const StepRead st = stepRead(li, si);
        e.note.pitch = (int8_t)clampi(st.note, -48, 48);
        e.note.vel01 = (float)(st.vel * laneLevel(li) / 127.0);
        int ns = 0;
        Lock all[kLocksPerStep];
        for (int i = 0, n = stepLocks(li, si, all); i < n; ++i) {   // (the loop is the lane's: a step cannot play another sample's slices)
            const Lock& lk = all[i];
            if (!lockIsFx(lk.key) && lk.key != lockKey(PG_SMP, 0)) e.note.locks[ns++] = lk;
        }
        e.note.nLocks = 0;
        e.note.ahead = NoteStart::kNoAhead;
        if (ns) reserve(e, ns);
        e.note.slice = (int8_t)k;
        e.note.sliceRev = rev;
        e.pos = stepAt + (core::TickPos)(at * (double)kPosPerStep + 0.5);
        e.note.tick = core::tickAt(e.pos);
        e.gate = (uint32_t)(len * (double)kPosPerStep);
        e.at = timeOf(e);
        push(e);
        probe(ProbeKind::Hit, e.note.tick, li, kStepOrigin, clampi((int)(e.note.vel01 * 127.0f + 0.5f), 1, 127));
        tp_.hitAtMs[li] = nowMs;
        counted(li);
    };
    const int now = laneStep, after = (laneStep + 1) % laneLen(li);
    const int nowProb = stepRead(li, now).prob;
    const uint8_t sliceKey = lockKey(PG_SLC, SLC_SLICE);
    using core::purpose::Probability;
    if (stepLockValue(li, now, sliceKey, 0) > 0) {
        if (nowProb >= 100 || chance(li, Probability, 0, nowProb, 100)) fire(now, 0, 0, 0.0, 1.0);
        else probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
    }
    for (int k = 0; k < m->count; ++k) {
        const double place = (double)m->s[k].start * steps / m->frames;
        const int at = (int)place;
        if (at % steps != pos) continue;
        const int own = (int)(place + kOnTheGrid) > at ? after : now;
        if (stepLockValue(li, own, sliceKey, 0) > 0) continue;   // that step plays its own slice instead
        const int ownProb = stepRead(li, own).prob;
        if (ownProb < 100 && !chance(li, Probability, (uint32_t)k + 1, ownProb, 100)) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
            continue;
        }
        const double next = k + 1 < m->count ? (double)m->s[k + 1].start * steps / m->frames : (double)steps;
        fire(own, k, (uint32_t)k + 1, place - at, next - place);
    }
    Lock fxl[kLocksPerStep];
    int nf = 0;
    Lock all[kLocksPerStep];
    for (int k = 0, n = stepLocks(li, now, all); k < n; ++k) if (lockIsFx(all[k].key)) fxl[nf++] = all[k];
    pushFxLocks(li, laneSound(li), fxl, nf, stepAt, stepAt + kPosPerStep);
}

// model: the queued Ground takes over on the playing one's wrap. Songs went with the SONG key (design L11; DECK's ROW is their successor).
bool Sequencer::patternEnd() {
    tp_.pstep = 0;
    groundPass_ = tp_.nextPat >= 0 ? 0 : groundPass_ + 1;   // a Ground that lands starts its passes again (COND_FIRST, A of B)
    if (tp_.nextPat >= 0) {
        tp_.pat = (uint8_t)tp_.nextPat;
        tp_.nextPat = -1;
        tp_.patChanges = tp_.patChanges + 1;
    }
    return true;
}

// ---- worlds (W00): the host side of C2 that the sequencer owns. Each slot is started from the playing Ground's setup on a bar line (PLAY, a
// type change, a Ground landing), runs `lead` ticks ahead of the transport so QUANTIZE never needs a past tick, and is ticked once per tick as
// that tick falls due in an audio block (C2 rule 2: never a step's worth at once, so a dear world spreads over the blocks). Its hits go to every
// lane whose SOURCE is that slot and whose CHANNEL is the hit's, through the lane's COMBINE with its own steps and the Energy threshold on rank.

void Sequencer::startWorlds() {
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0;
    const core::Tick at = core::tickOf((uint32_t)(tp_.gstep + 1), 0);
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        startWorld(worlds_[s], s, gi, at);
        shadow_[s].on = shadow_[s].landed = false;   // (a shadow's queued hits went with STOP)
    }
    setLeads(gi);
    nextWorldStep();
    memset(heard_, 0, sizeof(heard_));
    memset(ghost_, 0, sizeof(ghost_));
}

void Sequencer::startWorld(WorldRun& r, int s, int gi, core::Tick at) {
    const WorldSetup& ws = pj_.grounds[gi].worlds[s];
    worlds::start(r.slot, worlds::find(ws.type), ws.seed, ws.knobs);
    r.slot.mischief = ws.mischief;
    worlds::setCycle(r.slot, ws.cycle);
    r.type = ws.type;
    r.ground = (uint8_t)gi;
    r.seed = ws.seed;
    r.next = at;
    if (at == core::tickOf((uint32_t)(tp_.gstep + 1), 0)) r.ticks = 0;   // (PLAY)
    memset(r.placed, 0, sizeof(r.placed));
}

// Each slot's lead from its QUANTIZE; then a slot another slot hears (through a lane it plays) runs at least as far ahead as its listener (C2 host
// rule), so what the listener hears is already proposed. A higher slot never feeds a lower one (sanitize keeps `hear` to lower slots' lanes).
void Sequencer::setLeads(int gi) {
    const Ground& g = pj_.grounds[gi];
    for (int s = 0; s < cap::kWorldSlots; ++s) worlds_[s].lead = worlds::lead(g.worlds[s].quantize, (core::Tick)qGridTicks(g.worlds[s].grid));
    for (int s = cap::kWorldSlots - 1; s > 0; --s) {
        const uint8_t li = g.worlds[s].hear;
        if (li >= kLanes || g.lanes[li].source != SRC_WORLD || g.lanes[li].world >= s) continue;
        WorldRun& heardSlot = worlds_[g.lanes[li].world];
        if (heardSlot.lead < worlds_[s].lead) heardSlot.lead = worlds_[s].lead;
    }
}

// A transport tick is due once its step has been read (so the lane state it meets is that step's) and it falls before the end of the block.
bool Sequencer::due(core::Tick t, uint64_t end, Due& d) const {
    if (tp_.gstep < 0 || t / cap::kTicksPerStep > (uint32_t)tp_.gstep) return false;
    if (d.tick != t || d.gen != clockGen_) { const double at = ticks_.sampleOf(posOf(t)); d = Due{t, clockGen_, at > 0 ? (uint64_t)at : 0}; }
    return d.at < end;
}

void Sequencer::runWorlds(uint64_t end, uint32_t nowMs, bool stepped) {
    // A before B: B may hear what A proposed this tick (coupling order). One dear thing per block (worlds/WorldHost.h): a step's notes, slot A's
    // tick or slot B's. A world tick due in a block that already placed a step or ran the other slot waits a block (0.7 ms; its hits keep their
    // ticks, and land late by that only when the slot's lead is too small to absorb it).
    // A shadowed slot's home copy (TEMP) is one more dear thing of its own, after its slot.
    constexpr int kStep = cap::kWorldSlots * kCopies;
    int busy = stepped ? kStep : -1;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        if (tp_.temp.worlds || shadow_[s].on) shadows(s);
        for (int h = 0; h < kCopies; ++h) {
            if (h && !shadow_[s].on) break;
            WorldRun& r = h ? home_[s] : worlds_[s];
            Due& d = h ? dueHome_[s] : due_[s];
            const int unit = s * 2 + h;
            while (due(r.next > r.lead ? r.next - r.lead : 0, end, d)) {
                // (a slot that waited goes past a step's block, never past another unit's tick: that one ticks at most every few blocks)
                if (busy >= 0 && busy != unit && r.slot.desc && !(r.waited && busy == kStep)) { r.waited = true; break; }
                tickWorld(s, h != 0, nowMs);
                r.waited = false;
                if (r.slot.desc) busy = unit;
            }
        }
    }
    nextWorldStep();
}

// TEMP's shadow of slot s (app/Temp.h). Started when TEMP holds and the main loop has marked the slot (before the slot latches the moved knobs at
// its next step: the copy is the world as it stood); handed back once the release has landed and the tweaked copy has proposed everything that can
// fall before the landing (QUANTIZE pulls a hit up to its lead early); dropped, the tweaked copy playing on, when TEMP + PRINT kept the tweak.
void Sequencer::shadows(int s) {
    Shadow& sh = shadow_[s];
    const TempLog& lg = tp_.temp;
    const bool marked = (lg.worlds >> s & 1) != 0;
    WorldRun& r = worlds_[s];
    if (!sh.on) {
        if (!marked || !lg.held || !running_ || !r.slot.desc) return;
        sh.on = true;
        sh.landed = false;
        sh.par ^= 1;
        shadowLand_[s][sh.par] = ~0u;
        memcpy(sh.home, (const void*)lg.worldHome[s], sizeof(sh.home));
        home_[s] = r;
        dueHome_[s] = due_[s];
        const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
        for (HeardHit& h : heard_) h.taken = (uint8_t)((h.taken & ~homeBit) | ((h.taken & bit) ? homeBit : 0));   // the copy has heard what its slot has
        return;
    }
    if (!sh.landed) {
        if (!marked && lg.held) sh.on = false;   // kept (TEMP + PRINT): the tweaked copy is the world now; its queued hits all play
        return;
    }
    if (r.next <= shadowLand_[s][sh.par] + r.lead) return;
    r = home_[s];   // the home copy plays on: its hits from the landing on are queued already
    due_[s] = dueHome_[s];
    sh.on = false;
    const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
    for (HeardHit& h : heard_) h.taken = (uint8_t)((h.taken & ~bit) | ((h.taken & homeBit) ? bit : 0));   // it has heard what the home copy has
}

void Sequencer::nextWorldStep() {
    worldStep_ = ~0u;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        for (int h = 0; h < kCopies; ++h) {
            if (h && !shadow_[s].on) break;
            const WorldRun& r = h ? home_[s] : worlds_[s];
            const uint32_t st = (r.next > r.lead ? r.next - r.lead : 0) / cap::kTicksPerStep;
            if (st < worldStep_) worldStep_ = st;
        }
    }
    if (tp_.temp.worlds && worldStep_ > (uint32_t)(tp_.gstep + 1)) worldStep_ = (uint32_t)(tp_.gstep + 1);   // (a slot TEMP marked starts its shadow soon)
}

uint16_t Sequencer::zeroReading(int i) const {
    static const worlds::WorldDesc* const zero = worlds::find(core::unit::Transport);
    core::Tick t = 0;
    if (running_ && tp_.gstep >= 0) {   // the tick the block starts on: its step, and how far into it the sample clock is
        const uint32_t g = (uint32_t)tp_.gstep;
        const double a = ticks_.sampleOfStep(g), b = ticks_.sampleOfStep(g + 1);
        const double sub = b > a && (double)clock_ > a ? ((double)clock_ - a) * cap::kTicksPerStep / (b - a) : 0.0;
        t = core::tickOf(g, sub < cap::kTicksPerStep ? (int)sub : cap::kTicksPerStep - 1);
    }
    const uint8_t knobs[cap::kWorldKnobs] = {(uint8_t)(energyLevel() * 127 / (cap::kRanks - 1))};
    worlds::WorldOut out{nullptr, 0, 0, 0, {}};
    zero->tick(nullptr, worlds::WorldIn{t, knobs, 0, 0, nullptr, 0}, out);
    return i >= 0 && i < cap::kReadings ? out.readings[i] : 0;
}

// The Ground and its step at global step `g`, for a tick up to a few steps either side of the playhead. After step(), the transport's pstep and pat
// are the next step's; the queued Ground lands on the wrap.
void Sequencer::placeOf(uint32_t g, int& gi, int& ps) const {
    gi = tp_.pat < kGrounds ? tp_.pat : 0;
    int len = groundLen(gi);
    int p = (int)tp_.pstep + ((int)g - (tp_.gstep + 1));
    if (p >= len) {
        p -= len;
        if (tp_.nextPat >= 0 && tp_.nextPat < kGrounds) gi = tp_.nextPat;
        len = groundLen(gi);
    }
    ps = ((p % len) + len) % len;   // (behind the playhead: a hit QUANTIZE pulled into the step just played)
}

void Sequencer::tickWorld(int s, bool home, uint32_t nowMs) {
    WorldRun& r = home ? home_[s] : worlds_[s];
    const core::Tick w = r.next;
    int gi, ps;
    placeOf(w / cap::kTicksPerStep, gi, ps);
    if (w % core::kTicksPerBar == 0) {   // a bar line: a type change, a new seed or a Ground landing restarts the world; CYCLE and the leads follow edits
        const WorldSetup& ws = pj_.grounds[gi].worlds[s];
        if (gi != r.ground || ws.type != r.type || ws.seed != r.seed) startWorld(r, s, gi, w);
        else if (ws.cycle != r.slot.cycleBars) worlds::setCycle(r.slot, ws.cycle);
        if (s == 0 && !home) setLeads(gi);   // (once a bar for both slots, before A runs)
    }
    if (home) r.lead = worlds_[s].lead;   // (the home copy runs as far ahead as its slot)
    const uint8_t side = home ? sideTag(s, shadow_[s].par, true) : shadow_[s].on ? sideTag(s, shadow_[s].par, false) : 0;
    if (!r.slot.desc) {   // an empty slot (or a world this build lacks) costs nothing: it wakes on the next bar line to look again
        r.next = (w / core::kTicksPerBar + 1) * core::kTicksPerBar;
        return;
    }
    r.next = w + 1;
    ++r.ticks;
    const WorldSetup& ws = pj_.grounds[r.ground].worlds[s];
    if (w % cap::kTicksPerStep == 0) {   // knobs latch at the step boundary (C2), so a turn mid-step waits for the next
        const uint8_t* k = home ? shadow_[s].home : ws.knobs;   // (TEMP's home copy: the knobs as they were)
        memcpy(r.slot.knobs, k, sizeof(r.slot.knobs));
        r.slot.mischief = home ? shadow_[s].home[cap::kWorldKnobs] : ws.mischief;
    }
    worlds::WorldHit in[cap::kHitsPerChannelPerStep];
    const int nIn = ws.hear < kLanes ? heardBy(s, home, ws.hear, w, in, cap::kHitsPerChannelPerStep) : 0;
    worlds::TimedHit hits[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    constexpr int kRoom = cap::kWorldChannels * cap::kHitsPerChannelPerStep;
    int n = nIn ? worlds::tick(r.slot, w, hits, kRoom, in, (uint8_t)nIn) : worlds::tick(r.slot, w, hits, kRoom);
    if (r.slot.mischiefFired && !home) probe(ProbeKind::Mischief, w, s, 0, 0);
    if (!n) return;
    n = worlds::merge(hits, n);
    const core::Tick now = w > r.lead ? w - r.lead : 0;   // the transport tick this one is due at: nothing lands before it
    const core::Tick grid = (core::Tick)qGridTicks(ws.grid);
    for (int k = 0; k < n; ++k) {
        const worlds::TimedHit& h = hits[k];
        core::Tick at = worlds::quantize(h.tick, ws.quantize, grid);
        if (at < now) at = now;
        if (r.placed[h.channel] && r.lastAt[h.channel] == at) continue;   // QUANTIZE pulled two of a channel onto one tick: they merge (the first stands)
        r.placed[h.channel] = true;
        r.lastAt[h.channel] = at;
        const Progression& pg = pj_.grounds[gi].prog;   // ADV_WORLD: the progression moves on the bar line after this hit
        if (pg.advance == ADV_WORLD && pg.world == s && pg.channel == h.channel && at >= advanceSpent_ && at < advanceAt_) advanceAt_ = at;
        int hgi = gi, hps = ps;
        if (at / cap::kTicksPerStep != w / cap::kTicksPerStep) placeOf(at / cap::kTicksPerStep, hgi, hps);
        tapHit(s, hgi, hps, h, at, nowMs, side);
    }
}

// One world hit, offered to every lane tapping slot `s` on its channel. Each lane's candidate ends as one Hit or one Silenced (C1, core/Probe.h).
// `side`: a shadowed slot's hit (TEMP), decided when it falls due (sidePlays) and counted then; the home copy's says nothing while it is silent.
void Sequencer::tapHit(int s, int gi, int ps, const worlds::TimedHit& h, core::Tick at, uint32_t nowMs, uint8_t side) {
    const Ground& g = pj_.grounds[gi];
    const bool fill = tp_.fill != 0;
    const bool home = side && ((side - 1) & 1);
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& lh = g.lanes[li];
        if (lh.source != SRC_WORLD || lh.world != s || lh.channel != h.channel) continue;
        if (laneMuted(li)) { if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::Muted); continue; }
        if (!worlds::sounds(h.rank, (uint8_t)energyLevel())) { if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::BelowEnergy); continue; }
        const int i = lh.len ? ps % lh.len : 0;
        const bool stepOn = lh.len && app::stepPlays(g, li, i, fill);
        const bool plays = lh.combine == COMB_AGREE ? stepOn : lh.combine == COMB_STEPS_SILENCE ? !stepOn : true;   // WORLD and BOTH: always
        if (!plays) { if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::Combine); continue; }
        const bool smp = laneSampler(li);
        Ev e;
        memset(&e, 0, sizeof(e));
        e.pos = e.from = posOf(at);
        e.rule = Near;
        e.start = true;
        e.handle = -1;
        e.gate = (uint32_t)(kPosPerStep * lh.gate / 32);
        e.ghost = (uint8_t)(i + 1);
        e.note.part = laneSound(li);
        e.note.pattern = (uint8_t)gi;
        e.note.lane = (uint8_t)li;
        int notch = 0;
        e.note.pitch = (int8_t)(smp ? 0 : clampi(worldPitch(li, gi, lh, h.value, at, energy_ > g.rest, notch), 0, 127));   // (a sampler: the sample as it is)
        e.note.sampler = smp ? 1 : 0;
        e.note.vel01 = (float)(h.vel / 127.0);
        e.note.slice = -1;
        e.note.tick = at;
        e.note.rank = h.rank;
        e.note.value = h.value;
        e.side = side;
        e.notch = (int8_t)notch;
        e.at = timeOf(e);
        push(e);
        if (followers_[li]) { e.ghost = 0; echoNote(e, li, smp ? 0 : e.note.pitch); }   // (its pitch is already in the key: followers move it by the roots; a shadow copy's echoes keep its side)
        if (!side) {
            // PRINT keeps the notch over BASE (a FREE lane: the root), no step to copy locks from
            hit(li, HitInfo{at, h.vel, h.rank, h.value, kWorldOrigin, (uint8_t)s, (uint8_t)gi, (int8_t)notch, lh.gate, kNoStep}, nowMs);
        } else if (heardLanes_ >> li & 1) {
            hear(li, at, h.vel, h.value, h.rank, (uint8_t)s, side);   // a side's hit is traced at deliver, if it plays
        }
    }
}

// The note a world hit plays on lane `li` (design section 14.4). FREE (and AUTO, while no sound carries a role): the lane's root in the project
// scale, as before. KEY and CHORD: the hit's value picks a notch within RANGE of BASE (wider by REACH while Energy is above the Ground's rest), a scale degree or a
// chord tone of the chord sounding at its tick, and STRAY may move it one notch off. `notch` gets what PRINT keeps.
int Sequencer::worldPitch(int li, int gi, const LaneHead& lh, int value, core::Tick at, bool raised, int& notch) {
    const Follow f = laneFollowOf(lh);
    if (f == Follow::Free) { notch = 0; return scaled(lh.root); }
    notch = hitNotch(value, lh.base, lh.range + (raised ? lh.reach : 0)) - lh.base;
    const core::Tick bar = at - at % core::kTicksPerBar;
    if (bar > chord_.at && queued_.at < bar) dealQueued(bar, gi);   // a hit run ahead past the bar line, before its step dealt the chord there
    return strayed(li, lh.stray, f, harmonyNote(lh.root, f, lh.base + notch, chordAt(at)), at, 0);
}

// Keep a lane's hit for the slots that follow it. Only lanes some slot hears are kept, so the ring holds a few steps of two lanes at most.
// `side`: a shadowed slot's proposal (its sideTag): which copy of a listener hears it is decided when it is heard (heardBy).
// A heard lane's next step, a step ahead of its line (X03b; W00: a slot running `lead` ticks ahead hears a step on its own tick, not late, for leads
// up to a step): if it will play by what is known now (its conditions, this line's Energy, its chance on its own dice), the slots hear it now
// and its line does not hear it again. A FILL or a landing on that line can still change what plays: the slot heard it as it stood a step before.
void Sequencer::hearAhead(int li, int j, uint32_t place, core::TickPos pos, uint32_t dice, bool fill) {
    if (!stepPlays(li, j, fill)) return;
    const StepCore& sc = stepAt(*gr_, li, j);
    if ((sc.cond == COND_FIRST || sc.cond >= kCondAofB) && !passPlays(sc.cond, lanePass(li, place))) return;
    if (!playsAtAnyEnergy(sc) && (belowWindow(sc, energy_) || aboveWindow(sc, energy_) || !condPlays(sc.cond, energy_))) return;
    const StepRead st = stepRead(li, j);
    const uint32_t keep = dice_;
    dice_ = dice;
    const bool plays = st.prob >= 100 || chance(li, core::purpose::Probability, 0, st.prob, 100);
    dice_ = keep;
    if (!plays) return;
    hear(li, core::tickAt(pos), st.vel, 0, 0, kFromSteps);
    heardEarly_ |= 1u << li;
}

void Sequencer::hear(int li, core::Tick t, int vel, int value, int rank, uint8_t from, uint8_t side) {
    if (!running_) return;
    const Ground& g = ground();
    uint8_t taken = 0;
    bool any = false;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        if (g.worlds[s].hear != li) continue;
        // a slot never hears itself, nor a slot after it
        const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
        if (from != kFromSteps && from >= s) { taken |= (uint8_t)(bit | homeBit); continue; }   // (coupling order)
        any = true;
    }
    if (!any) return;
    heard_[heardAt_] = HeardHit{t, (uint8_t)li, (uint8_t)vel, (uint8_t)value, (uint8_t)rank, from, taken, side};
    heardAt_ = (uint8_t)((heardAt_ + 1) % kHeard);
}

// What slot `s` hears on world tick `w`: lane `li`'s hits up to w it has not heard yet. A hit known lead ahead (the other slot's proposals; a step
// lane's step when the slot runs no further ahead than the step is read) arrives on its own tick; one known later arrives now, late by that much.
int Sequencer::heardBy(int s, bool home, int li, core::Tick w, worlds::WorldHit* out, int cap) {
    int n = 0;
    const uint8_t bit = (uint8_t)(1u << (home ? cap::kWorldSlots + s : s));
    for (HeardHit& h : heard_) {
        if (!h.vel || h.lane != li || (h.taken & bit) || h.t > w) continue;
        h.taken |= bit;
        if (h.t < w) ++heardLate_;
        if (h.side) {   // a shadowed slot's proposal: a home copy hears the home side, a tweaked copy the tweaked side, a slot with no shadow what plays
            const int tg = h.side - 1;
            const bool fromHome = (tg & 1) != 0;
            const bool hears = home ? fromHome : shadow_[s].on ? !fromHome : fromHome == (h.t >= shadowLand_[tg >> 2][(tg >> 1) & 1]);
            if (!hears) continue;
        }
        if (n < cap) out[n++] = worlds::WorldHit{0, h.vel, h.value, h.rank};
    }
    return n;
}

// ---- harmony (H03, design 14.3). The progression moves on bar lines: every RATE bars (ADVANCE BAR), or on the first bar line after a hit on its
// world channel (ADVANCE WORLD). The next bar's chord is dealt a step before its line, so a step read early and the HARMONY page see it coming.
// A Ground that lands (or PLAY) starts its progression; WANDER swaps a slot for its close relative on the Ground's dice, once per slot.

void Sequencer::startHarmony(core::Tick at) {
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0;
    advanceAt_ = kNoAdvance;
    advanceSpent_ = 0;
    deal(chord_, gi, at, nullptr, tp_.pstep / cap::kStepsPerBar);
    queued_ = chord_;
    memset(voiceN_, 0, sizeof(voiceN_));
    memset(voiceSerial_, 0, sizeof(voiceSerial_));
    publishChords();
}

void Sequencer::stepHarmony(core::Tick tick, int ps) {
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0;
    if (ps % cap::kStepsPerBar == 0 && tick != chord_.at) {   // a bar line: the queued chord sounds (dealt now if no step dealt it: a Ground landing)
        if (queued_.at == tick && queued_.ground == gi) chord_ = queued_;
        else deal(chord_, gi, tick, chord_.ground == gi ? &chord_ : nullptr, 0);
        queued_ = chord_;
        publishChords();
    }
    if ((ps + 1) % cap::kStepsPerBar == 0) {   // the next step starts a bar: deal its chord (on the queued Ground when this one wraps into it)
        const int next = ps + 1 >= groundLen() && tp_.nextPat >= 0 && tp_.nextPat < kGrounds ? tp_.nextPat : gi;
        dealQueued(tick + (core::Tick)cap::kTicksPerStep, next);
    }
}

// Deal into `c` the chord for the bar line at `at` on Ground `gi`, following `from` (the chord before it on the same Ground), or starting the
// progression `startBar` bars in (PLAY part way through a Ground).
void Sequencer::deal(HeardChord& c, int gi, core::Tick at, const HeardChord* from, int startBar) {
    const Progression& p = pj_.grounds[gi].prog;
    const int len = clampi(p.length, 1, cap::kChordSlots), rate = p.rate > 0 ? p.rate : 1;
    const int bar = from ? from->bar + 1 : startBar;
    int slot;
    core::Tick start;
    if (p.advance == ADV_WORLD) {
        const bool go = from && advanceAt_ != kNoAdvance && advanceAt_ + (core::Tick)cap::kTicksPerStep <= at;   // (a hit in a bar's last step: the bar after)
        if (go) { advanceAt_ = kNoAdvance; advanceSpent_ = at; }   // one change per burst: every hit before this bar line is spent
        slot = from ? (from->slot + (go ? 1 : 0)) % len : 0;
        start = from && !go ? from->wanderAt : at;
    } else {
        slot = (bar / rate) % len;
        start = at - (core::Tick)((bar % rate) * core::kTicksPerBar);
    }
    const ChordSlot& s = p.slots[slot];
    c.flags = (s.flags & kSlotBorrow) ? kChordBorrow : 0;
    c.degree = s.degree;
    if (p.wander && (int)core::below(core::rnd(runSeed_, (uint8_t)kLanes, start, core::purpose::Wander), 100) < p.wander) {
        c.degree = (uint8_t)wanderDegree(c.degree);
        c.flags |= kChordWandered;
    }
    c.at = at;
    c.wanderAt = start;
    c.bar = (uint16_t)bar;
    c.ground = (uint8_t)gi;
    c.slot = (uint8_t)slot;
    c.pscale = 0xff;   // (its tones: on the first note that needs them, chordAt)
    c.serial = ++chordSerial_ ? chordSerial_ : ++chordSerial_;   // (0 is no chord: a lane's voicing starts unled)
}

void Sequencer::dealTones(HeardChord& c) {
    c.pscale = pj_.scale;
    c.scale = (uint8_t)((c.flags & kChordBorrow) ? parallelScale(pj_.scale) : pj_.scale);
    const int sc = scaleSteps(c.scale) == 12 ? kScaleMajor : c.scale;   // (OFF stacks MAJOR's chords: diatonicChord)
    c.root = degreeNote(0, sc, c.degree);
    diatonicChord(c.scale, c.degree, kMaxChordNotes, c.iv);
    c.serial = ++chordSerial_ ? chordSerial_ : ++chordSerial_;   // (new tones: a lane's led voicing is led again)
}

// A tapped chord (H04b, design 14.5): it replaces the chord dealt for this line (on a bar line the one queued a step ahead, which sounds from here),
// or with SHIFT the one sounding. The progression moves on at its next change as it would have. With REC (v bit 0) it is written into the slot
// it replaced, so the Ground's progression keeps it.
void Sequencer::chordLand(core::Tick t, const core::Landing& l) {
    HeardChord& c = queued_.at == t && queued_.at > chord_.at ? queued_ : chord_;
    const uint8_t degree = (uint8_t)(l.a & 7) < lim::kChordDegree.hi + 1 ? (uint8_t)(l.a & 7) : 0;
    const bool borrow = (l.a & core::kChordTapBorrow) != 0;
    c.degree = degree;
    c.flags = borrow ? kChordBorrow : 0;
    c.pscale = 0xff;   // (its tones: on the next note that needs them, chordAt)
    c.serial = ++chordSerial_ ? chordSerial_ : ++chordSerial_;
    if (l.v & 1) {
        ChordSlot& s = pj_.grounds[c.ground < kGrounds ? c.ground : 0].prog.slots[c.slot < cap::kChordSlots ? c.slot : 0];
        s.degree = degree;
        s.flags = (uint8_t)(borrow ? s.flags | kSlotBorrow : s.flags & ~kSlotBorrow);
    }
    publishChords();
    probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
}

void Sequencer::dealQueued(core::Tick at, int gi) {
    if (queued_.at == at && queued_.ground == gi) return;   // (a world hit run ahead dealt it already)
    deal(queued_, gi, at, chord_.ground == gi ? &chord_ : nullptr, 0);
    publishChords();
}

void Sequencer::publishChords() {
    tp_.chordSlot = chord_.slot;
    tp_.chordDegree = chord_.degree;
    tp_.chordFlags = chord_.flags;
    tp_.queuedSlot = queued_.slot;
    tp_.queuedDegree = queued_.degree;
    tp_.queuedFlags = queued_.flags;
}

// A KEY or CHORD lane's note for `notch`: KEY counts the project scale from the lane's tonic (laneTonic), CHORD counts tones of `c`'s triad,
// past the top an octave up. Table reads and 32-bit integer maths only.
int Sequencer::harmonyNote(int root, Follow f, int notch, const HeardChord& c) const {
    const int tonic = laneTonic(root, pj_.key);
    return f == Follow::Key ? degreeNote(tonic, pj_.scale, notch) : tonic + c.root + chordTone(c.iv, kTriad, notch);
}

// A step on a KEY or CHORD lane (its note counts notches over BASE). KEY: the degree, or for a chord step the scale's own chord on that degree
// (as many notes as the step's chord type, its inversion and spread), so a chord step stays in key. CHORD: a chord tone; a chord step, or any
// step with the arp on, plays the whole chord, STACK deep, led from the lane's last voicing and SPREAD.
int Sequencer::pitchedNotes(int li, Follow f, const StepRead& st, const HeardChord& c, int* out) {
    const int notch = head(li).base + st.note;
    const int ct = clampi(st.chord, 0, kChordCount - 1);
    if (f == Follow::Chord) {
        if (ct == 0 && laneArp(li).mode == 0) { out[0] = harmonyNote(laneRoot(li), f, notch, c); return 1; }
        return chordVoicing(li, c, laneTonic(laneRoot(li), pj_.key), notch, out);
    }
    const int root = harmonyNote(laneRoot(li), f, notch, c);
    const int n = kChords[ct].count;
    if (n < kTriad) return chordNotes(root, ct, st.inv, st.spread, out);   // a single note, a fifth, an octave
    int iv[kMaxChordNotes];
    return voiceChord(root, iv, diatonicChord(pj_.scale, notch, n, iv), st.inv, st.spread, out);
}

// A CHORD lane's chord: `c` stacked to the Ground's STACK, led to the inversion nearest the lane's last one (its top line moves by step), inside a
// window from the lane's tonic in BASE's octave so a loop never drifts, then SPREAD. Led once per chord and notch; later steps read it back.
int Sequencer::chordVoicing(int li, const HeardChord& c, int tonic, int notch, int* out) {
    const Progression& p = pj_.grounds[c.ground].prog;
    const int n = kTriad + clampi(p.stack, lim::kStack.lo, lim::kStack.hi);
    const int oct = 12 * floorDiv(notch, n);
    const uint16_t key = (uint16_t)((notch & 0xff) | n << 8 | (p.spread & 0xf) << 12);
    if (voiceSerial_[li] != c.serial || voiceKey_[li] != key) {
        int v[kMaxChordNotes];
        const int lo = tonic + oct;
        voiceN_[li] = (uint8_t)voiceLead(voice_[li], voiceN_[li], tonic + c.root + oct, c.iv, n, lo, lo + 19, v);   // (19: a ninth fits any inversion)
        memcpy(voice_[li], v, sizeof(v));
        voiceSerial_[li] = c.serial;
        voiceKey_[li] = key;
    }
    memcpy(out, voice_[li], sizeof(int) * (size_t)voiceN_[li]);
    spreadVoicing(out, voiceN_[li], p.spread);
    return voiceN_[li];
}

// STRAY (design 14.2): with chance `pct` the note moves one notch off the harmony, a scale step on CHORD, a semitone on KEY (app::stray). The dice
// are the run seed's on the note's tick; the k-th note of one step (a chord) draws nth(.., 2k) and its direction nth(.., 2k + 1). Every stray is
// marked in the probe trace with the note it left.
__attribute__((noinline)) int Sequencer::strayed(int li, int pct, Follow f, int note, core::Tick t, uint32_t k) const {
    if (!pct) return note;
    const uint32_t r0 = core::rnd(runSeed_, (uint8_t)li, t, core::purpose::Stray);
    if ((int)core::below(core::nth(r0, 2 * k), 100) >= pct) return note;
    const int off = stray(note, f, pj_.key, pj_.scale, 0, core::nth(r0, 2 * k + 1) & 1 ? 1 : -1);
    probe(ProbeKind::Stray, t, li, (int8_t)(off - note), clampi(note, 0, 127));   // (feel test 7: a stray sits one notch from an allowed note)
    return off;
}

}  // namespace app
