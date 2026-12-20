#ifndef __APP_SEQUENCER_H
#define __APP_SEQUENCER_H

#include <stdint.h>

#include "app/HitRing.h"
#include "app/Landings.h"
#include "app/Model.h"
#include "app/Transport.h"
#include "core/Probe.h"
#include "core/Random.h"
#include "core/TickClock.h"

// The step clock: ticks (C1, core/TickClock.h: tempo and swing, placed through one stretch map), swing, Euclid rhythms with their tapped overlays, probability, chords (strummed or not), arpeggios, the project scale,
// queued pattern changes and songs. A port of the mockup's sched()/stepEvents()/patternEnd(), but sample-accurate: it runs at the start
// of every audio block, in the audio interrupt, and hands the instrument the notes that start or end inside that block with their
// sample offsets. Never allocates, bounded work per block.
namespace app {

// One note as the sequencer starts it. A CATHODE part gets a MIDI note (the scale already applied); a sampler part gets the pitch
// offset in semitones and plays the lane's own sample (pattern + lane say which).
struct NoteStart {
    uint8_t part;
    uint8_t pattern, lane;
    int8_t pitch;          // a synth lane: the MIDI note; a sampler lane: semitones from the sample's pitch
    uint8_t sampler;       // which of the two `pitch` is (the part's type when the step was read)
    float vel01;
    int8_t slice;          // a sampler lane: the slice it plays, -1 the sample as ever
    uint8_t sliceRev;      // 1: this hit plays its slice the other way round (RND REV)
    core::Tick tick;       // when it falls in musical time, ticks since PLAY (C1): what the hit list pins. A strum's notes share their step's
    uint8_t nLocks;
    Lock locks[kLocksPerStep];
};

class NoteSink {
   public:
    virtual ~NoteSink() {}
    // Returns a handle for the matching noteOff, or -1 if nothing started. A handle names THIS note, never just its pitch or its voice
    // slot: the sink makes it unique (a voice number plus a generation), so a late end cannot release a newer note that has the same
    // pitch or was given the same voice. noteOff for a note that is already gone (stolen, choked) does nothing.
    virtual int32_t noteOn(const NoteStart& n, int offset) = 0;
    virtual void noteOff(int part, int32_t handle, int offset) = 0;
    virtual void sliceCut(int part, int lane) {}   // a lane playing a loop by itself has stopped: what it was playing ends now
    // A step's effects locks (a send, the amp's knobs; Params.h PG_FXSEND / PG_FXAMP) take hold at the step and let go at its end. `lane` keeps one
    // set per lane; `token` names this set, so the end of an earlier step cannot let go of the next one. fxReleaseAll: the sequencer stopped.
    virtual void fxSet(int lane, int part, const Lock* locks, int n, uint32_t token, int offset) {}
    virtual void fxRelease(int lane, uint32_t token, int offset) {}
    virtual void fxReleaseAll() {}
};

class Sequencer {
   public:
    Sequencer(Project& pj, Transport& tp, NoteSink& sink) : pj_(pj), tp_(tp), sink_(sink) {}
    void setSampleRate(double sr) { sr_ = sr; }

    // The block [now, now + frames). `nowMs` stamps the lane hit flashes for the LEDs.
    void process(int frames, uint32_t nowMs);

    uint64_t sampleClock() const { return clock_; }
    // The dice (C1, core/Random.h): every draw is rnd(run seed, lane, tick, purpose), so a lane's chances do not depend on any other lane, on
    // muting, or on the order of draws. The same dice on every PLAY (design L25): each PLAY starts from the held seed, which nothing advances on
    // its own, so chance steps and random arps replay the rehearsed take. Reseeding is deliberate (a card effect, later the Ground's stored seed,
    // X01/X02) and takes hold at the next PLAY.
    void reseed(uint32_t seed = kSeed) { seed_ = seed; }
    int pending() const { return count_; }
    int landingsWaiting() const { return landings_.waiting(); }   // taken from Transport::landings, not landed yet
    // The Energy level (app/Energy.h) this step plays at: what a world hit's rank and a step's window are cut against. Set at each step line.
    int energyLevel() const { return energy_; }
    // The main loop (P11 #235): the sound locks the next step's notes on lane `li` will carry (what step() puts in NoteStart::locks), so their
    // patch can be built before the step plays. 0 when that step plays no locked note there (or the lane is a sampler's: nothing to build).
    // Reads the transport the interrupt moves: a step that has just gone by gives the wrong locks, which the caller's check of the note's own
    // locks turns into a build in the interrupt, as without it.
    int locksAhead(int li, Lock* out) const;
    // The probe trace (core/Probe.h): each candidate hit ends as one Hit or one Silenced with its reason. Null: no trace (the board's default).
    void setProbe(core::ProbeSink sink, void* ctx) { probe_ = sink; probeCtx_ = ctx; }
    // The per-lane hit ring PRINT keeps from (app/HitRing.h): every step hit as decided, its timing offset included. Null: none kept (a MIDI export's
    // sequencer, a test that does not print). Owned by the caller; restarted on every PLAY.
    void setHitRing(HitRing* ring) { ring_ = ring; }
    const HitRing* hitRing() const { return ring_; }
    // Where a block's sequencer cycles go (board sessions, K3): built only with DBOY_SEQ_CYCLES (a CMake option, on for board-session builds
    // only), so a release, the host, WASM and the QEMU kernel rows run the code without a single extra instruction. The split of the costliest process() since resetWorstCycles().
    struct Cycles {
        uint32_t total = 0, step = 0, place = 0, queue = 0, onSynth = 0, onSampler = 0, off = 0;   // place: timeOf; queue: heap enter + pop.
        // step holds the places and queue entries it makes; the sink calls (noteOn by lane kind, noteOff) are deliver()'s
        uint16_t nStep = 0, nPlace = 0, nQueue = 0, nOnSynth = 0, nOnSampler = 0, nOff = 0;
    };
    void setCycleCounter(uint32_t (*fn)()) { cyc_ = fn; }
    const Cycles& worstCycles() const { return worst_; }
    void resetWorstCycles() { worst_ = Cycles{}; }

   private:
    uint32_t (*cyc_)() = nullptr;
    mutable Cycles cur_;   // (timeOf is const)
    Cycles worst_;
    // The queue stores musical positions (C1 rule 7): `at` is derived from `pos` through the tick clock, and re-derived when the tempo or swing
    // changes, so what is already queued follows a tempo change from its step on.
    // How `at` comes from `pos` (each rounds as the sample-time queue before the tick clock did, so a steady tempo places every note where it was):
    //   OnStep: the step's sample (from = the step's start, rounded down) plus the rounded distance to pos, plus lag
    //   After:  base (its start's sample) plus the distance from `from` (its start's pos) to pos, rounded down, at least a sample
    //   Near:   pos's sample, rounded to nearest (an effects lock letting go where the next step starts)
    //   Fixed:  `at` as it is: an end left over from a run that has stopped (its positions are that run's, not the next one's)
    // (These four exist only to reproduce the old rounding in phase A. At the cutover, which may move goldens, they collapse to one: position to
    // the nearest sample, with Fixed kept for a stopped run's leftovers.)
    enum Rule : uint8_t { OnStep, After, Near, Fixed };
    struct Ev {
        uint64_t at;          // absolute sample time, from pos through the tick clock. The heap's order
        core::TickPos pos;    // when, in musical time
        core::TickPos from;   // see Rule
        uint64_t base;        // After: the sample `from` sounded at
        uint64_t minAt;       // never before this
        uint32_t lag;         // samples after pos: a strum's spread is in ms, not in musical time
        uint8_t rule;
        uint32_t seq;         // order of pushing: equal times keep their order
        uint32_t gate;        // for a start: its length in TickPos units
        int32_t handle;       // for an end
        uint32_t token;       // an effects lock: the set it belongs to
        uint8_t fx;           // 0 a note (start or end), 1 an effects lock takes hold, 2 it lets go
        bool start;
        NoteStart note;
    };
    // A binary heap, so push and pop are O(log n) and a busy block stays cheap in the interrupt. The heap orders slot numbers, a byte each,
    // and the events stay where they were put (ev_): a sift moves bytes, not 128-byte events (K2: the copies were a third of a step block).
    static constexpr int kQueue = 256;
    static_assert(kQueue <= 256, "a queue slot is named by a byte");

    // ---- The model, read only through these (cutover X03 phase 1). The v10 flip rewrites this block and the few lines in Sequencer.cpp
    // marked "model:"; the timing, dice and queue code above and below never name a model type. A lane is the playing pattern's lane li.
    // What one step asks for, whatever stores it (today a Step; from v10 a StepCore plus its step-extra locks in the Ground's pool).
    struct StepRead {
        int note, vel, gate, prob;    // gate in 32nds of a step, prob in %
        int chord, inv, spread, strum;   // strum in ms
    };
    // v10: lane = sound; the playing Ground's lane head, steps and lock pool. Locks reach the instrument in today's keys (runtimeLock).
    __attribute__((always_inline)) const Ground& ground() const { return pj_.grounds[tp_.pat < kGrounds ? tp_.pat : 0]; }   // (inline: every read below starts here, in the step block)
    const LaneHead& head(int li) const { return ground().lanes[li]; }
    const StepCore& core(int li, int i) const { return stepAt(ground(), li, i); }
    int laneLen(int li) const { return head(li).len; }
    bool laneMuted(int li) const { return pj_.sounds[li].mute != 0; }
    uint8_t laneSound(int li) const { return (uint8_t)li; }   // what NoteStart::part and the sink's calls name
    bool laneSampler(int li) const { return pj_.sounds[li].engine == core::unit::Sampler; }
    int laneRoot(int li) const { return head(li).root; }
    double laneLevel(int) const { return 1.0; }   // a sound's level is COLOUR LEVEL, the instrument's gain (the converter folds today's lane level in)
    const Arp& laneArp(int li) const { return head(li).arp; }
    int laneSample(int li) const { return pj_.sounds[li].params[0]; }
    int laneSlice(int li, int i) const { return pj_.sounds[li].params[lanePageIndex(PG_SLC) * kParamsPerPage + i]; }   // the SLICE page knob i
    int sliceMode(int li) const { return laneSampler(li) ? laneSlice(li, SLC_MODE) : (int)SLICE_OFF; }
    bool stepPlays(int li, int i, bool fill) const { return app::stepPlays(ground(), li, i, fill); }
    // One step, read once: what it asks for, and (locks given) the locks the instrument plays, in today's keys (a step extra or a value the
    // instrument has no place for is left out). One search of the Ground's pool finds the step's locks; both come from that run.
    StepRead stepRead(int li, int i, Lock* locks = nullptr, int* nLocks = nullptr) const {
        const StepCore& s = core(li, i);
        const Ground& g = ground();
        StepRead r{s.note, s.vel, s.gate, s.prob, 0, 0, 0, 0};
        const bool smp = laneSampler(li);
        int first = 0, m = 0;
        for (int k = 0, n = findLocks(g, stepPos(li, i), &first); k < n; ++k) {
            const StepLock& sl = g.locks[first + k];
            if (sl.key == lockKeyOfStep(LS_CHORD)) r.chord = sl.value;
            else if (sl.key == lockKeyOfStep(LS_INV)) r.inv = sl.value;
            else if (sl.key == lockKeyOfStep(LS_SPREAD)) r.spread = sl.value;
            else if (sl.key == lockKeyOfStep(LS_STRUM)) r.strum = sl.value;
            if (!locks || m >= kLocksPerStep) continue;
            int16_t v = sl.value;
            const int key = runtimeLock(sl.key, smp, &v);
            if (key >= 0) locks[m++] = Lock{(uint8_t)key, 0, v};
        }
        if (nLocks) *nLocks = m;
        return r;
    }
    int stepLocks(int li, int i, Lock* out) const {
        int n = 0;
        stepRead(li, i, out, &n);
        return n;
    }
    int16_t stepLockValue(int li, int i, uint8_t key, int16_t otherwise) const {
        Lock l[kLocksPerStep];
        for (int k = 0, n = stepLocks(li, i, l); k < n; ++k) if (l[k].key == key) return l[k].value;
        return otherwise;
    }
    int groundLen() const { return ground().bars * cap::kStepsPerBar; }   // steps before the playing Ground wraps
    int bpm() const { return pj_.bpm; }
    int swing() const { return tp_.clockExt ? 0 : pj_.swing; }   // a clock from outside sets the time
    int scaled(int pitch) const { return scaleNote(pitch, pj_.key, pj_.scale); }   // the project scale (synth lanes only)

    void step(uint32_t nowMs);
    void playStep(int li, int i, int mode, core::TickPos line, int micro, uint32_t place, uint32_t nowMs);   // place: the step's place in the Ground
    void land(core::Tick t, uint32_t place, bool all) { if (landings_.waiting()) landDue(t, place, all); }   // (inline: a step with none stays in ITCM)
    void landDue(core::Tick t, uint32_t place, bool all);   // the landings due on this step line (all: every one, now)
    void energize(core::Tick t, uint32_t place);   // this step line's Energy, from the landed FILL hold and the Ground's rest
    bool lastHitOfBar(int li, uint32_t place, bool lift) const;   // no later step of this bar plays on lane li at this Energy
    void syncLane(int li, uint32_t nowMs, int laneStep);
    int pickSlice(const SliceMap& m, int li, int stepIx, int pos, uint32_t k, uint8_t& rev);
    void pushFxLocks(int li, int part, const Lock* locks, int n, core::TickPos here, core::TickPos until);
    static bool before(const Ev& a, const Ev& b) { return a.at < b.at || (a.at == b.at && a.seq < b.seq); }
    bool before(uint8_t a, uint8_t b) const { return before(ev_[a], ev_[b]); }
    const Ev& top() const { return ev_[heap_[0]]; }
    uint8_t take() { return nFree_ > 0 ? free_[--nFree_] : (uint8_t)used_++; }   // a free slot (the caller has checked count_ < kQueue)
    void give(uint8_t slot) { free_[nFree_++] = slot; }
    uint8_t pop();                // takes the earliest event off the heap; its slot is still the caller's (give it back, or enter it again)
    void enter(uint8_t slot);     // puts ev_[slot] on the heap, numbered as the newest
    void sink(int i, uint8_t slot);   // sifts `slot` down from heap position i
    bool patternEnd();            // false: a song that stops has ended
    void push(const Ev& e);
    void dropStarts();
    void deliver(uint64_t end);
    uint64_t timeOf(const Ev& e) const;
    void retime(core::TickPos from);   // a new anchor: what is queued at or after `from` moves with it
    double stepSamples() const { return sr_ * 60.0 / bpm() / 4.0; }
    uint32_t draw(int li, uint8_t purpose, uint32_t k = 0) const;   // step dice_'s dice for lane `li`; k: the k-th draw of one decision
    bool chance(int li, uint8_t purpose, uint32_t k, int pct, int of) const { return (int)core::below(draw(li, purpose, k), (uint32_t)of) < pct; }
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Project& pj_;
    Transport& tp_;
    NoteSink& sink_;
    double sr_ = 44100.0;
    uint64_t clock_ = 0;
    core::TickClock ticks_;       // where each step and each position inside one falls (samples), from PLAY
    bool running_ = false;
    bool ending_ = false;         // the last step of a song that stops has played; stop where the next would start
    uint32_t gen_ = 0;            // Transport::playGen when this run started
    uint32_t seq_ = 0;
    uint32_t fxToken_ = 0;
    Ev ev_[kQueue];               // the events, each in the slot it was given
    uint8_t heap_[kQueue];        // the slots in use, as a heap by (at, seq)
    uint8_t free_[kQueue];        // slots handed back
    int count_ = 0, nFree_ = 0, used_ = 0;   // events queued; slots in free_; slots ever handed out (the rest are fresh)
    static constexpr uint32_t kSeed = 0x9e3779b9u;
    uint32_t seed_ = kSeed;       // the seed every PLAY starts from
    uint32_t runSeed_ = kSeed;    // this run's
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    Landings landings_;
    EnergyRamp ramp_;
    uint8_t energy_ = EN_GROUND;
    bool lifted_ = false;         // this step: Energy at Peak above the Ground's rest (the lanes' Energy response)
    const Ground* gr_ = nullptr;  // this step's Ground (step() reads the volatile pattern once)
    HitRing* ring_ = nullptr;
    uint32_t dice_ = 0;           // the step whose dice are drawn: the one being read (a step read early for its negative offset keeps its own)
    uint16_t early_ = 0;          // a bit per lane: its next step started before its line, in the step before, so its line skips it
    static_assert(kLanes <= 16, "early_ has a bit per lane");
};

}  // namespace app

#endif
