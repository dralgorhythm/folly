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
#include "worlds/WorldHost.h"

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
    uint8_t value;         // a world hit's value, 0..127 (design L4): what LISTEN's VALUE reads (audio/Listens.h); 0 for every other hit.
                           // (Here, in the padding before vel01: a bigger NoteStart costs every queued event's copy, seq.step +3.7% on QEMU.)
    float vel01;
    int8_t slice;          // a sampler lane: the slice it plays, -1 the sample as ever
    uint8_t sliceRev;      // 1: this hit plays its slice the other way round (RND REV)
    core::Tick tick;       // when it falls in musical time, ticks since PLAY (C1): what the hit list pins. A strum's notes share their step's
    uint8_t rank;          // 0 a step's; a world hit's rank (design L4), what Energy cuts on
    uint8_t nLocks;
    Lock locks[kLocksPerStep];
    // The step's locks as the sink holds them from the read (NoteSink::reserveAhead), or kNoAhead: `locks` above. The sink lets go of it at noteOn;
    // a reserved start that never gets there (dropped, stopped, silenced) is released by the sequencer (releaseAhead).
    static constexpr uint8_t kNoAhead = 0xFF;
    uint8_t ahead = kNoAhead;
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
    // A step's locks, read ahead of its line (X03b): the sink keeps them, a start names them by the handle (NoteStart::ahead), so a queued start
    // carries no Lock[]. Starts on one lane with the same locks share a handle (one reserve each, one release each). kNoAhead: nothing kept
    // (no room, or a sink that keeps none): the start carries its locks itself.
    virtual uint8_t reserveAhead(int lane, const Lock* locks, int n) { return NoteStart::kNoAhead; }
    virtual void releaseAhead(uint8_t handle) {}
};

class Sequencer {
   public:
    Sequencer(Project& pj, Transport& tp, NoteSink& sink) : pj_(pj), tp_(tp), sink_(sink) {}
    void setSampleRate(double sr) { sr_ = sr; clockBpm_ = -1; }   // (a run's tick clock takes the new step length at its next step)

    // The block [now, now + frames). `nowMs` stamps the lane hit flashes for the LEDs.
    void process(int frames, uint32_t nowMs);

    uint64_t sampleClock() const { return clock_; }
    // The dice (C1, core/Random.h): every draw is rnd(run seed, lane, tick, purpose), so a lane's chances do not depend on any other lane, on
    // muting, or on the order of draws. The same dice on every PLAY (design L25): each PLAY starts from the held seed, which nothing advances on
    // its own, so chance steps and random arps replay the rehearsed take. Reseeding is deliberate (a card effect, later the Ground's stored seed,
    // X01/X02) and takes hold at the next PLAY.
    void reseed(uint32_t seed = kSeed) { seed_ = seed; }
    uint32_t runSeed() const { return runSeed_; }   // this run's (audio/EngineLanes: DRIFT draws from it too)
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
        uint32_t total = 0, step = 0, place = 0, queue = 0, onSynth = 0, onSampler = 0, off = 0, read = 0;   // place: timeOf; queue: heap enter + pop; read: stepRead (K6)
        // step holds the places and queue entries it makes; the sink calls (noteOn by lane kind, noteOff) are deliver()'s
        uint16_t nStep = 0, nPlace = 0, nQueue = 0, nOnSynth = 0, nOnSampler = 0, nOff = 0, nRead = 0;
    };
    void setCycleCounter(uint32_t (*fn)()) { cyc_ = fn; }
    const Cycles& worstCycles() const { return worst_; }
    void resetWorstCycles() { worst_ = Cycles{}; }

    // ---- The world slots (W00, C2 host rules): world A and B as the playing Ground sets them up, and world zero (the transport).
    // Readings (L6) for LISTEN: latched every world tick, 0..65535 read as 0..1. World zero's are bar position, beat pulse and Energy.
    uint16_t reading(int slot, int i) const { return worlds_[slot].slot.readings[i]; }
    // World zero's are worked out when read (once a block by a LISTEN, L6), at the transport's tick at the start of the block: a pure function of
    // that tick and Energy, so nothing runs for it while nobody listens.
    uint16_t zeroReading(int i) const;
    // Ghost steps (design-audit 04 S3, "last bar, drawn as they happen"): bit i is set while a world hit sounded on lane `li`'s step i in its
    // latest pass. Written in the interrupt, read by the screen: a torn read only draws one step a frame late.
    uint64_t ghostSteps(int li) const { return ghost_[li]; }
    // A world slot as the WORLD page draws it (U04): its state and the rest of a face's input, copied whole. Call under an AudioHold.
    void worldView(int slot, worlds::SlotView& out) const { worlds::view(worlds_[slot].slot, worlds_[slot].next, out); }
    // World ticks a slot has run since PLAY (the diagnostics, and the test of the one-dear-thing-per-block rule)
    uint32_t worldTicks(int slot) const { return worlds_[slot].ticks; }
    // Hits a slot heard after their own tick (known later than its lead: the diagnostics, and X03b's test of the step lookahead)
    uint32_t heardLate() const { return heardLate_; }
    // The playing Ground's tempo and swing, or the project's where it follows them (kFollowBpm, kFollowSwing). The Ground's own are read at each
    // step line, at PLAY and while stopped (readTempo), so a Ground that lands with its own takes hold at its first step (process: the tick
    // clock's next step); an outside clock sets the time.
    int bpm() const { return groundBpm_ == kFollowBpm ? pj_.bpm : groundBpm_; }
    int swing() const { return tp_.clockExt ? 0 : groundSwing_ == kFollowSwing ? pj_.swing : groundSwing_; }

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
    enum Rule : uint8_t { OnStep, After, Near, Fixed, Live };   // Live: a lane key's start, `at` as it is; its end `gate` samples after it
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
        uint8_t ghost;        // a world hit: its lane step + 1, lit on the lane's ghost row when it starts; 0 none
        uint8_t side;         // a shadowed world's hit (TEMP, app/Temp.h): sideTag(); 0 an ordinary event. Decided when it is due (sidePlays)
        int8_t notch;         // a shadowed world's hit: what PRINT keeps when it sounds (tapHit's notch)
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
    __attribute__((always_inline)) int laneRoot(int li) const { return head(li).root; }   // (inline: -Os outlines it once it has enough callers, and the step block pays a call per lane)
    double laneLevel(int) const { return 1.0; }   // a sound's level is COLOUR LEVEL, the instrument's gain (the converter folds today's lane level in)
    const Arp& laneArp(int li) const { return head(li).arp; }
    int laneSample(int li) const { return pj_.sounds[li].params[0]; }
    int laneSlice(int li, int i) const { return pj_.sounds[li].params[lanePageIndex(PG_SLC) * kParamsPerPage + i]; }   // the SLICE page knob i
    int sliceMode(int li) const { return laneSampler(li) ? laneSlice(li, SLC_MODE) : (int)SLICE_OFF; }
    bool stepPlays(int li, int i, bool fill) const { return app::stepPlays(ground(), li, i, fill); }
    // One step, read once: what it asks for, and (locks given) the locks the instrument plays, in today's keys (a step extra or a value the
    // instrument has no place for is left out). One search of the Ground's pool finds the step's locks; both come from that run. A step whose
    // Ground::locked bit is clear holds none: no search.
    StepRead stepRead(int li, int i, Lock* locks = nullptr, int* nLocks = nullptr) const {
        const StepCore& s = core(li, i);
        const Ground& g = ground();
        StepRead r{s.note, s.vel, s.gate, s.prob, 0, 0, 0, 0};
        const bool smp = laneSampler(li);
        int first = 0, m = 0;
        const int n = mayHaveLocks(g, li, i) ? findLocks(g, stepPos(li, i), &first) : 0;   // (most steps hold none: no search of the cold pool)
#if DBOY_LOCKED_CHECK
        if (n == 0 && findLocks(g, stepPos(li, i), &first) != 0) __builtin_trap();   // host builds: a writer went round Ground::locked's keepers (Model.h)
#endif
        for (int k = 0; k < n; ++k) {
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
    int groundLen() const { return groundLen(tp_.pat < kGrounds ? tp_.pat : 0); }   // steps before the playing Ground wraps
    int groundLen(int gi) const { return pj_.grounds[gi].bars * cap::kStepsPerBar; }
    int rootOf(int li) const { return laneSampler(li) ? 0 : laneRoot(li); }   // what a step's note is counted from (a sampler: semitones)
    // Which pass of lane li step line `place` of the playing Ground is in, counted since the Ground landed (or PLAY): what COND_FIRST and A of B
    // read. A lane shorter than its Ground passes several times in each of the Ground's; `place` may be groundLen() (the next pass's first line).
    uint32_t lanePass(int li, uint32_t place) const {
        const uint32_t gl = (uint32_t)groundLen(), len = (uint32_t)laneLen(li);
        uint32_t gp = groundPass_;
        if (place >= gl) { place -= gl; ++gp; }
        return len ? gp * ((gl + len - 1) / len) + place / len : 0;
    }
    int scaled(int pitch) const { return scaleNote(pitch, pj_.key, pj_.scale); }   // the project scale (synth lanes only)

    void step(uint32_t nowMs);
    void readEarly(int li, int j, int mode, core::TickPos line, int micro, uint32_t place, uint32_t g, bool fill, bool carded, uint32_t nowMs);
    void rereadNext(uint32_t nowMs);   // lanes in tp_.reread: their next step, read again
    void playStep(int li, int i, int mode, core::TickPos line, int micro, uint32_t place, uint32_t nowMs);   // place: the step's place in the Ground
    // Step condition `cond` at step line `place` of lane li passes (FIRST, A of B); a step it holds back is traced `micro` ticks off `line`.
    // (inline: most steps' condition is none of these, one compare in the step block)
    bool passes(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro) {
        return (cond != COND_FIRST && cond < kCondAofB) || condPasses(li, cond, place, line, micro);
    }
    bool condPasses(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro);
    // ---- FOLLOW (L1): a lane whose SOURCE is FOLLOW plays every hit its target lane sounds, on its own sound. followers_[t]: the lanes that
    // follow lane t, a chain of FOLLOWs resolved to the lane at its end (a loop of FOLLOWs plays nothing). Worked out at each step line.
    void findFollowers(uint32_t lanes);   // lanes: a bit per FOLLOW lane
    void echoNote(const Ev& e, int target, int raw);    // the note `e` lane `target` queued (its pitch before the scale: raw), on each follower
    // One hit of lane li sounds: the trace, the LED flash, PRINT's ring and the input bus, for li and each lane that follows it
    struct HitInfo {
        core::Tick t;
        uint8_t vel, rank, value;
        uint8_t origin;   // core::Origin of li's own hit (a follower's is Follow)
        uint8_t from;     // for the input bus: the world slot that proposed it, or kFromSteps
        uint8_t ground;   // the Ground it plays in (PRINT's ring)
        int8_t note;      // what PRINT keeps: the step's note (a world hit's: 0, the root)
        uint8_t gate;
        uint8_t step;     // the lane step it came from, kNoStep none (a follower's is none: its own steps are not read)
    };
    // (inline: the lane's own hit stays in the step block; its followers, most lanes none, are hitFollowers)
    __attribute__((always_inline)) void hit(int li, const HitInfo& h, uint32_t nowMs) {
        probe(core::ProbeKind::Hit, h.t, li, h.origin, h.vel);
        tp_.hitAtMs[li] = nowMs;
        counted(li);
        if (ring_) ring_->keep(li, h.t, h.ground, h.note, h.vel, h.gate, h.step);   // what PRINT keeps (app/Print.h)
        if (heardLanes_ >> li & 1) hear(li, h.t, h.vel, h.value, h.rank, h.from);   // (a slot that follows this lane hears it once, on its tick)
        if (followers_[li]) hitFollowers(li, h, nowMs);
    }
    void hitFollowers(int li, const HitInfo& h, uint32_t nowMs);
    bool makeRoom(const Ev& in);   // a full queue: room for `in` (false: it is dropped), C1 rule 4 (cold, out of push)
    void removeAt(int i);
    // A start's sound locks go to the sink at the read (NoteSink::reserveAhead) and the start names them by handle: the queue carries none. No
    // room there: the start carries them itself, as before. `ns`: the locks in e.note.locks
    void reserve(Ev& e, int ns) {
        e.note.ahead = sink_.reserveAhead(e.note.lane, e.note.locks, ns);
        e.note.nLocks = e.note.ahead == NoteStart::kNoAhead ? (uint8_t)ns : 0;
    }
    // A reserved start that will never reach noteOn (dropped by a full queue, STOP, a shadow's wrong side) lets its locks go
    void forget(const Ev& e) { if (e.start && e.fx == 0 && e.note.ahead != NoteStart::kNoAhead) sink_.releaseAhead(e.note.ahead); }         // takes heap position i off the heap and gives its slot back
    void land(core::Tick t, uint32_t place, bool all) { if (landings_.waiting()) landDue(t, place, all); }   // (inline: a step with none stays in ITCM)
    void landDue(core::Tick t, uint32_t place, bool all);   // the landings due on this step line (all: every one, now)
    // ---- cards (app/Cards.h, design L15, L16, L26): the table lives in the transport; roles are resolved against these counts
    void cardLand(core::Tick t, const core::Landing& l);   // a CardLand or CardLift lands
    void chordLand(core::Tick t, const core::Landing& l);  // a tapped chord lands (H04b)
    void cardsStep(core::Tick t, uint32_t place) {         // a step line: the bar's hit counts roll over; ramps, a spent LIFE lifts on the bar line
        if (place % cap::kStepsPerBar == 0) for (int l = 0; l < kLanes; ++l) { lastBarHits_[l] = barHits_[l]; barHits_[l] = 0; }
        if (tp_.cards.any()) cardsMove(t, place);           // (most steps: an empty table)
    }
    void cardsMove(core::Tick t, uint32_t place);
    CardCtx cardCtx(uint8_t sel) const { return CardCtx{(uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), sel, lastBarHits_}; }
    void counted(int li) { ++barHits_[li]; }   // a lane's hit sounded (busiest: most hits in the last bar)
    void ratedStep(int li, int len, int mode, core::TickPos at, uint32_t place, bool fill, uint32_t nowMs);   // a lane a card halves or doubles
    bool cardMasked(int li, uint32_t place, core::Tick t) const {   // a card masks this step of the bar on lane li (probed)
        if (!(tp_.cards.mask[li] >> (place % cap::kStepsPerBar) & 1)) return false;
        probe(core::ProbeKind::Silenced, t, li, (uint8_t)core::Origin::Step, (int)core::Why::CardMask);
        return true;
    }
    void energize(core::Tick t, uint32_t place);   // this step line's Energy, from the landed FILL hold and the Ground's rest
    bool lastHitOfBar(int li, uint32_t place, bool lift) const;   // no later step of this bar plays on lane li at this Energy
    // ---- TEMP (app/Temp.h, design L12)
    void tempLand(core::Tick t, const core::Landing& l);   // a release lands on tick t: the log's values home (GLIDE: the listen points glide)
    void tempEarly(uint64_t end);   // a release whose line falls in this block lands at its start, so the block's recompose plays home on the line
    void glide();                   // the gliding values, one more block of their way home
    void glidesEnd();               // every glide at home now (STOP, a new TEMP)
    void shadows(int s);            // slot s's shadow: started when TEMP moved its knobs, kept or handed back (runWorlds, before the slot runs)
    static uint8_t sideTag(int s, int par, bool home) { return (uint8_t)(1 + s * 4 + par * 2 + (home ? 1 : 0)); }
    bool sidePlays(const Ev& e) const {   // a tagged hit sounds from its side of the landing: the tweaked copy before it, the home copy from it
        const int t = e.side - 1;
        const core::Tick land = shadowLand_[t >> 2][(t >> 1) & 1];
        return (t & 1) ? e.note.tick >= land : e.note.tick < land;
    }
    // ---- world slots (Sequencer.cpp, "worlds"). A slot runs `lead` ticks ahead of the transport (worlds::lead, C2), one tick as it falls due.
    struct WorldRun {
        worlds::Slot slot;
        core::Tick next = 0;          // the world tick it runs next (world time: the musical tick of what it proposes)
        core::Tick lead = 0;
        core::UnitId type = core::kNoUnit;  // the setup it was started from (an id this build lacks runs as an empty slot)
        uint8_t ground = 0;           // the Ground it was started from
        uint32_t seed = 0;            // ... and the seed (a reseed, a card's, restarts it on the bar line)
        core::Tick lastAt[cap::kWorldChannels] = {};   // where each channel's last hit was placed: a later one QUANTIZE pulls there merges away
        bool placed[cap::kWorldChannels] = {};
        uint32_t ticks = 0;
        bool waited = false;          // its tick was due in a block another slot's world ran in, and waited for this one
    };
    // Where a slot's next tick falls in samples, kept until the tick or the tick clock's anchors change (clockGen_), so a block with no tick
    // due costs a compare, not a trip through the tick clock.
    struct Due { core::Tick tick = ~0u; uint32_t gen = 0; uint64_t at = 0; };   // (at: the sample, floored: at < end the same for a whole end, with no double compare per block)
    // A hit a slot may hear (C2 input bus): the followed lane's hits as it played them, kept until every slot that hears that lane took it.
    struct HeardHit {
        core::Tick t;
        uint8_t lane, vel, value, rank;
        uint8_t from;    // the world slot that proposed it, kFromSteps for a step
        uint8_t taken;   // a bit per slot that has heard it (or may never); a shadow's home copy of slot s is bit kWorldSlots + s
        uint8_t side;    // a shadowed slot's proposal: its sideTag (TEMP); 0 an ordinary hit
    };
    static constexpr uint8_t kFromSteps = 0xff;
    static constexpr int kHeard = 32;   // a ring: two heard lanes' hits for the few steps a slot runs ahead
    void startWorlds();
    void startWorld(WorldRun& r, int s, int gi, core::Tick at);
    void setLeads(int gi);
    void runWorlds(uint64_t end, uint32_t nowMs, bool stepped);
    void nextWorldStep();
    bool due(core::Tick transportTick, uint64_t end, Due& d) const;
    void tickWorld(int s, bool home, uint32_t nowMs);   // home: the shadow's home copy of slot s (TEMP), silent until the landing
    void placeOf(uint32_t gstep, int& gi, int& ps) const;
    void tapHit(int s, int gi, int ps, const worlds::TimedHit& h, core::Tick at, uint32_t nowMs, uint8_t side);
    int worldPitch(int li, int gi, const LaneHead& lh, int value, core::Tick at, bool raised, int& notch);
    // ---- harmony (Sequencer.cpp, "harmony"; H03, design 14.3): the chord the band hears and the one dealt for the next bar line, each with its
    // tones worked out once when it is dealt, so a note reads a table and a lane's voicing is led once per chord.
    struct HeardChord {
        core::Tick at = 0;         // the bar line it sounds from (PLAY's step, for the first)
        core::Tick wanderAt = 0;   // the bar line its slot began on: WANDER's dice hold for the whole slot
        uint16_t bar = 0;          // bars into its Ground's progression
        uint16_t serial = 0;       // counts deals: a lane's led voicing is good while its chord's serial holds
        uint8_t ground = 0, slot = 0, degree = 0, flags = 0;   // flags: ChordFlag (Transport.h)
        uint8_t scale = 0;         // the scale its quality comes from: the project's, or its parallel when the slot borrows
        uint8_t pscale = 0xff;     // the project scale its tones were worked out under; 0xff: not yet (worked out on a pitched lane's first note)
        int root = 0;              // its root, semitones above the tonic
        int iv[kMaxChordNotes] = {};   // its tones above the root, stacked to a ninth (a triad reads the first three)
    };
    static constexpr core::Tick kNoAdvance = 0xffffffffu;
    static Follow laneFollowOf(const LaneHead& h) { const Follow f = (Follow)h.pitch; return f == Follow::Key || f == Follow::Chord ? f : Follow::Free; }   // AUTO: FREE until sounds carry roles
    // The chord sounding at tick t, its tones worked out (once per chord and SCALE: a Ground of FREE lanes never pays for them)
    const HeardChord& chordAt(core::Tick t) {
        HeardChord& c = queued_.at > chord_.at && t >= queued_.at ? queued_ : chord_;
        if (c.pscale != pj_.scale) dealTones(c);
        return c;
    }
    void startHarmony(core::Tick at);
    void stepHarmony(core::Tick tick, int ps);
    void deal(HeardChord& c, int gi, core::Tick at, const HeardChord* from, int startBar);
    void dealTones(HeardChord& c);
    void dealQueued(core::Tick at, int gi);
    void publishChords();
    int harmonyNote(int root, Follow f, int notch, const HeardChord& c) const;
    int pitchedNotes(int li, Follow f, const StepRead& st, const HeardChord& c, int* out);
    int chordVoicing(int li, const HeardChord& c, int tonic, int notch, int* out);
    int strayed(int li, int pct, Follow f, int note, core::Tick t, uint32_t k) const;
    void hearAhead(int li, int j, uint32_t place, core::TickPos pos, uint32_t dice, bool fill);
    void hear(int li, core::Tick t, int vel, int value, int rank, uint8_t from, uint8_t side = 0);   // side: a shadowed slot's sideTag, else 0
    int heardBy(int s, bool home, int li, core::Tick w, worlds::WorldHit* out, int cap);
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
    void deliver(uint64_t end, uint32_t nowMs);
    uint64_t timeOf(const Ev& e) const;
    uint64_t lineSample(core::TickPos line);   // down(ticks_.sampleOf(line)), kept for the step being read (lineKey_)
    void playLive(int frames);   // the lane keys played on HOME since the last block (Transport::live), each on its own sample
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
    uint32_t lastMs_ = 0;   // the block's time in ms (the lane LED flash of a key played)
    core::TickClock ticks_;       // where each step and each position inside one falls (samples), from PLAY
    static constexpr core::TickPos kNoLine = ~core::TickPos(0);
    core::TickPos lineKey_ = kNoLine;   // lineSample's memo: cleared wherever ticks_ changes
    uint64_t lineAt_ = 0;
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
    WorldRun worlds_[cap::kWorldSlots];
    Due due_[cap::kWorldSlots];
    uint32_t heardLanes_ = 0;     // the lanes a slot hears, set at each step line (step())
    uint32_t heardEarly_ = 0, heardNow_ = 0;   // heard lanes whose next step was heard a step ahead (hearAhead); this line's
    uint32_t heardLate_ = 0;
    uint32_t worldStep_ = 0;      // the first step any slot's next tick can fall due in: before it, a block skips the world section (seq.block)
    uint32_t clockGen_ = 0;       // counts the tick clock's new anchors (PLAY, a tempo or swing edit, an outside clock's step)
    // TEMP's shadow worlds (app/Temp.h): a slot whose knobs TEMP moved runs a home copy beside it, on the home knobs, until the landing hands
    // the lanes back to it. Each queued shadow hit names its slot and the shadow's parity, so a new shadow never judges an old one's hits.
    struct Shadow {
        bool on = false;
        bool landed = false;     // the release landed at shadowLand_: the copies run on until the tweaked one has proposed all before it
        uint8_t par = 0;         // which of the slot's two landing ticks this shadow's hits read
        uint8_t home[cap::kWorldKnobs + 1] = {};   // the home copy's knobs and MISCHIEF (TempLog::worldHome when it started)
    };
    WorldRun home_[cap::kWorldSlots];
    Due dueHome_[cap::kWorldSlots];
    Shadow shadow_[cap::kWorldSlots];
    core::Tick shadowLand_[cap::kWorldSlots][2] = {};   // per slot and parity: the landing tick (~0: not landed, the tweaked copy plays)
    static_assert(cap::kWorldSlots * 2 <= 8, "HeardHit::taken holds the home copies' bits too");
    // GLIDE: the listen points on their way home, over a beat from the landing
    struct Glide { uint32_t off; int16_t from, to, last; };
    Glide glides_[cap::kTempEdits];
    int nGlide_ = 0;
    uint64_t glideFrom_ = 0;
    uint32_t glideLen_ = 1;   // samples
    uint64_t earlyAt_ = ~0ull;   // the block tempEarly last looked at (process() calls it once a block)
    HeardHit heard_[kHeard] = {};
    uint8_t heardAt_ = 0;
    uint64_t ghost_[kLanes] = {};
    static_assert(cap::kMaxSteps <= 64, "a lane's ghost steps are one 64-bit row");
    static_assert(cap::kWorldSlots <= 8, "HeardHit::taken is a bit per slot");
    HitRing* ring_ = nullptr;
    uint32_t dice_ = 0;           // the step whose dice are drawn: the one being read (a step read early for its negative offset keeps its own)
    uint16_t early_ = 0;          // a bit per lane: its next step started before its line, in the step before, so its line skips it
    uint16_t followers_[kLanes] = {};   // FOLLOW: a bit per lane following lane i (findFollowers)
    uint32_t followLanes_ = 0;   // the lanes whose SOURCE was FOLLOW at the last step line (none: followers_ is all clear)
    uint32_t groundPass_ = 0;     // passes of the playing Ground since it landed or PLAY (lanePass)
    uint16_t groundBpm_ = kFollowBpm;     // the playing Ground's own tempo and swing (bpm, swing), as readTempo last read them
    uint8_t groundSwing_ = kFollowSwing;
    int clockBpm_ = -1, clockSwing_ = -1;   // the tempo and swing the tick clock runs at (process: a new one takes hold at the next step)
    void readTempo() { const Ground& g = ground(); groundBpm_ = g.bpm; groundSwing_ = g.swing; }
    HeardChord chord_, queued_;   // sounding, and dealt for the next bar line (queued_.at > chord_.at while one waits)
    core::Tick advanceAt_ = kNoAdvance;   // ADV_WORLD: the earliest hit on the progression's channel not yet spent on a change
    core::Tick advanceSpent_ = 0;         // the bar line of the last world-driven change: a hit before it (one burst) is spent
    uint16_t chordSerial_ = 0;
    int voice_[kLanes][kMaxChordNotes] = {};   // each CHORD lane's last led voicing, before SPREAD (voiceLead's prev)
    uint8_t voiceN_[kLanes] = {};
    uint16_t voiceSerial_[kLanes] = {}, voiceKey_[kLanes] = {};   // the chord and (notch, stack, spread) it was led for
    static_assert(kLanes <= 16, "early_ has a bit per lane");
    uint16_t barHits_[kLanes] = {};       // hits each lane sounded in this bar so far
    uint16_t lastBarHits_[kLanes] = {};   // ... and in the last whole bar (a card's busiest)
};

}  // namespace app

#endif
