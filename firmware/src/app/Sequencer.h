#ifndef __APP_SEQUENCER_H
#define __APP_SEQUENCER_H

#include <stdint.h>

#include "core/Cold.h"

#include "app/EventQueue.h"
#include "app/Harmony.h"
#include "app/PlayKeys.h"
#include "app/HitRing.h"
#include "app/LockShelf.h"
#include "app/Landings.h"
#include "app/Model.h"
#include "app/Row.h"
#include "app/Thin.h"
#include "app/Performers.h"
#include "app/Transport.h"
#include "audio/AudioRenderer.h"
#include "app/WorldSlots.h"
#include "core/Probe.h"
#include "core/Random.h"
#include "core/TickClock.h"
#include "worlds/WorldHost.h"

// The step clock: runs in the audio interrupt at the start of every block and hands the instrument each note that
// starts or ends in it, with its sample offset. Never allocates; bounded work per block.
namespace app {

struct NoteStart {
    uint8_t part;
    uint8_t pattern, lane;
    int8_t pitch;   // a synth lane: the MIDI note; a sampler lane: semitones from the sample's pitch
    uint8_t sampler;
    uint8_t value;   // a world hit's value, 0..127, for LISTEN; else 0
    // A chord step's root, for a sound that plays only that (app/ChordSound.h). The first note: kChordRoot, it is the
    // root, or the semitones from it to the root. The others: kChordOther. 0: not a chord. No distance reaches either
    // constant (tests/app/test_chord_sound.cpp).
    static constexpr int8_t kChordRoot = 127, kChordOther = -128;
    int8_t toRoot = 0;   // beside `value`: one store clears both
    // 1: played by hand; its dice go by when it was pressed (Transport::handAtMs)
    uint8_t hand = 0;
    float vel01;
    int8_t slice;   // -1: the whole sample
    uint8_t sliceRev;   // HIT_FLIPPED: its slice plays reversed (RND REV); HIT_LOOP_BACK
    uint8_t sliceAt = 0;   // where in its loop, in kLoopParts
    core::Tick tick;   // since PLAY; a strum's notes share it
    uint8_t rank;   // a world hit's, which Energy cuts on; 0 a step's
    // Its sound locks as the sink holds them (NoteSink::reserveAhead). The sink lets go at noteOn; the sequencer must
    // release a start that never gets there (releaseAhead). On an effects lock event (Ev::fx 1): a set in fxShelf_.
    static constexpr uint8_t kNoAhead = 0xFF;
    uint8_t ahead = kNoAhead;
};
static_assert(sizeof(NoteStart) == 24, "a bigger NoteStart costs every queued event's copy (see value)");

class NoteSink {
   public:
    virtual ~NoteSink() {}
    // Returns a handle for noteOff, or -1 if nothing started. The sink must make it unique to THIS note (a voice number
    // plus a generation), and noteOff for a note already gone must do nothing.
    virtual int32_t noteOn(const NoteStart& n, int offset) = 0;
    virtual void noteOff(int part, int32_t handle, int offset) = 0;
    // these sounds' values are about to jump: their sounding notes must keep the old ones through their tails
    virtual void keepSounding(uint32_t sounds) {}
    // a lane playing a loop has stopped: its sound ends now
    virtual void sliceCut(int part, int lane) {}
    // A step's effects locks, one set per lane; `token` names the set, so an earlier step's end can't let go of the
    // next one.
    virtual void fxSet(int lane, int part, const Lock* locks, int n, uint32_t token, int offset) {}
    virtual void fxRelease(int lane, uint32_t token, int offset) {}
    virtual void fxReleaseAll() {}
    // A step's locks, read ahead of its line: kept until noteOn or releaseAhead. kNoAhead: not kept, the start plays
    // unlocked.
    virtual uint8_t reserveAhead(int lane, const Lock* locks, int n) { return NoteStart::kNoAhead; }
    virtual void releaseAhead(uint8_t handle) {}
};

class Sequencer {
   public:
    // The board's first one (the instrument's) sits in AXI SRAM (memory/FirstFast.h), not in SDRAM. MIDI export makes
    // its own in place.
    static void* operator new(size_t bytes);
    static void* operator new(size_t, void* at) { return at; }
    static void operator delete(void* p);
    // `far`: farBytes() for the queue. Without it they are taken from the heap, which the board allows only at its
    // start.
    Sequencer(Project& pj, Transport& tp, NoteSink& sink, void* far = nullptr)
        : pj_(pj), tp_(tp), sink_(sink), q_(far), worlds_(pj, tp, ticks_), harm_(pj, tp), performers_(pj, tp) {}
    static constexpr size_t farBytes() { return Queue::kFarBytes; }
    void setSampleRate(double sr) {
        sr_ = sr;
        clockBpm_ = -1;
    }

    void process(int frames, uint32_t nowMs);

    uint64_t sampleClock() const { return clock_; }
    // Every draw is rnd(run seed, lane, tick, purpose) (core/Random.h), so a lane's chances depend on no other lane,
    // and every PLAY replays the same take. A reseed takes hold at the next PLAY.
    void reseed(uint32_t seed = kSeed) { seed_ = seed; }
    uint32_t runSeed() const { return runSeed_; }
    int pending() const { return q_.count(); }
    // Audio interrupt: a step line, the dearest work, falls in the coming block: what can wait should.
    bool lineAhead(int frames) const {
        return running_ && tp_.gstep >= 0 && ticks_.sampleOfStep((uint32_t)(tp_.gstep + 1)) < (double)clock_ + frames;
    }
    // CLOCK is INT again while it plays: go on from the outside clock's place, `ticks` of its ticks before the next
    // step.
    void clockInside(int ticks);
    // A world slot that follows lane li hears this hit once, on its next tick: a step the hand writes ahead of its line
    // is not heard again there.
    void handHeard(int li, int vel, int pitch);   // `pitch`: as NoteStart's
    // Lanes that play the sounds Folly finds as it listens (engines::kReadsStrip), a bit each: the Worlds that hear one
    // are told those sounds, and never its hits. `oldest`: the first that can still be played, by number; 0 none.
    void listening(uint32_t lanes, int oldest) {
        finds_ = lanes;
        worlds_.names(lanes, (uint8_t)oldest);
    }
    // One of them, once it is told low (0), middle or high from the others: it began at `sample` of sampleClock().
    // `source`: the lane it was heard on, -1 for the line input.
    void found(double sample, int vel, int number, int channel, int source = -1);
    // REC is on. `pitch`: a note, or a sampler's semitones; kLiveBase: the lane's own sound
    void midiKeyDown(int li, int vel, int pitch);
    static constexpr int kHeldSteps = 16 * cap::kMaxSteps;
    void midiKeyUp(int li, int pitch);
    bool begun() const { return running_ && tp_.playGen == gen_; }
    // Where tick `n` of the clock sent out falls, six to a step, unswung. Good up to the next step line: a tempo change
    // can move the rest.
    double clockTickAt(uint32_t n) const {
        const uint32_t s = n / 6;
        const double at = ticks_.sampleUnswung(s);
        return n % 6 ? at + (ticks_.sampleUnswung(s + 1) - at) * (n % 6) / 6.0 : at;
    }
    // Where the block just worked out starts, in beats since PLAY, wrapping at kPlaceBeats
    DBOY_COLD float placeBeat(int frames) const {
        const int step = tp_.gstep < 0 ? 0 : tp_.gstep;
        const float in =
            (float)((double)clock_ - frames - ticks_.sampleUnswung((uint32_t)step)) / (float)ticks_.stepSamples();
        // 16: fx::lane::kPlaceBeats
        const float beat = ((float)(step & (int)(16 * cap::kStepsPerBeat - 1)) + in) / (float)cap::kStepsPerBeat;
        return beat < 0.0f ? beat + 16.0f : beat < 16.0f ? beat : beat - 16.0f;
    }
    // The chord the song is in, as fx/lane/LaneFx.h's Place::chord wants it
    DBOY_COLD void songChord(uint8_t* out, int most) {
        const HeardChord& c = harm_.sounding();
        const int root = 48 + mod(pj_.key + c.root, 12);
        const core::Tick now = core::tickOf(tp_.gstep >= 0 ? (uint32_t)tp_.gstep : 0u, 0);
        for (int k = 0; k < most; ++k)
            out[k] = (uint8_t)(k < c.all && k < kMaxChordNotes ? harm_.carried(root + c.iv[k], now) : 0);
    }
    DBOY_COLD BarNow barNow(int frames) const {
        BarNow b;
        b.playing = begun() && tp_.playing;
        if (!b.playing || tp_.gstep < 0 || tp_.gstep % cap::kStepsPerBar) return b;
        const double in = ticks_.sampleUnswung((uint32_t)tp_.gstep) - ((double)clock_ - frames);
        if (in < 0.0 || in >= frames) return b;
        b.at = (int)in;
        b.bar = tp_.gstep / cap::kStepsPerBar;
        return b;
    }
    // The last block's step line changed the sounds: bind its notes after that.
    bool soundsLanded() const { return soundsLanded_; }
    void rings(bool on) { rings_ = on; }   // the last block, stopped, still had a voice or an echo in it
    int landingsWaiting() const { return tp_.due.waiting(); }   // taken from Transport::landings, not landed yet
    int energyLevel() const { return energy_; }
    // Main loop: the sound locks lane `li`'s next step will carry, to build its patch early (0: none, or a sampler
    // lane). The interrupt moves the transport meanwhile, so the caller must check the note's own locks and build in
    // the interrupt when they differ.
    int locksAhead(int li, Lock* out) const;
    // Each candidate hit ends as one Hit, or one Silenced with its reason.
    void setProbe(core::ProbeSink sink, void* ctx) {
        probe_ = sink;
        probeCtx_ = ctx;
        harm_.setProbe(sink, ctx);
        worlds_.setProbe(sink, ctx);
        performers_.setProbe(sink, ctx);
    }
    // What PRINT keeps from. The caller owns it; restarted on every PLAY. null: none
    void setHitRing(HitRing* ring) { ring_ = ring; }
    const HitRing* hitRing() const { return ring_; }
    // DBOY_SEQ_CYCLES builds only: the costliest process() since resetWorstCycles().
    struct Cycles {
        // place: timeOf; queue: heap enter + pop; read: stepRead
        uint32_t total = 0, step = 0, place = 0, queue = 0, onSynth = 0, onSampler = 0, off = 0, read = 0;
        uint16_t nStep = 0, nPlace = 0, nQueue = 0, nOnSynth = 0, nOnSampler = 0, nOff = 0, nRead = 0;
    };
    void setCycleCounter(uint32_t (*fn)()) { cyc_ = fn; }
    const Cycles& worstCycles() const { return worst_; }
    void resetWorstCycles() { worst_ = Cycles{}; }

    // ---- Worlds A to D, and world zero (the transport).
    // Latched every world tick, 0..65535 read as 0..1.
    uint16_t reading(int slot, int i) const { return worlds_.reading(slot, i); }
    // World zero's (bar position, beat pulse, Energy), at the start of the block.
    uint16_t zeroReading(int i) const;
    void zeroReadings(uint16_t all[cap::kReadings]) const;
    // The tick the next block starts in, and how far into it (0..1). False: stopped, nothing written.
    bool songPlace(core::Tick& tick, float& part) const;
    // Bit i: a world hit sounded on lane `li`'s step i in its latest pass. The interrupt writes, the screen reads: a
    // torn read only draws one step a frame late.
    uint64_t ghostSteps(int li) const { return ghost_[li]; }
    // Call under an AudioHold.
    void worldView(int slot, worlds::SlotView& out) const { worlds_.view(slot, out); }
    uint32_t worldTicks(int slot) const { return worlds_.ticks(slot); }
    uint32_t heardLate() const { return worlds_.heardLate(); }
    int heardWaiting() const { return worlds_.heardWaiting(); }
    uint32_t locksUnkept() const { return locksUnkept_; }
    // As heard; an outside clock sets the time. Updated by readTempo.
    int bpm() const { return tempoHeard(pj_, tp_, groundBpm_); }
    int swing() const { return tp_.clockExt ? 0 : swingOf(pj_, groundSwing_); }

    bool handHolds() const {
        for (int i = 0; i < q_.count(); ++i)
            if (!q_.at(i).fx && q_.at(i).token) return true;
        return false;
    }

   private:
    uint32_t (*cyc_)() = nullptr;
    mutable Cycles cur_;   // timeOf is const
    Cycles worst_;
    // The queue stores musical positions (C1): `at` is worked out from `pos` through the tick clock, again on a tempo
    // change.
    //  OnStep: the sample of the step (`from`, rounded down) + the rounded distance to pos + lag
    //  After:  `base` + the distance from `from` to pos, rounded down, at least a sample
    //  Near:   pos's sample, rounded to nearest
    //  Fixed:  `at` as it is: an end left over from a run that has stopped
    //  Live:   a lane key's start, `at` as it is; its end `gate` samples after it
    enum Rule : uint8_t { OnStep, After, Near, Fixed, Live };
    struct Ev {
        uint64_t at;   // absolute samples: the heap's order
        core::TickPos pos;
        core::TickPos from;   // see Rule
        uint64_t base;   // After: the sample `from` sounded at
        uint64_t minAt;   // never before this
        uint32_t lag;   // samples after pos: a strum's spread is in ms
        uint8_t rule;
        uint32_t seq;   // keeps equal times in order
        uint32_t gate;   // for a start: its length in TickPos units
        int32_t handle;   // for an end
        uint32_t token;   // an effects lock: its set
        uint8_t fx;   // 0 a note (start or end), 1 an effects lock takes hold, 2 it lets go
        // a world hit: its lane step + 1, lit when it starts; 0 none. kLights: its lane leans, so its light flips now
        uint8_t ghost;
        // a shadowed world's hit (TEMP, app/Temp.h): sideTag(), decided when it is due (sidePlays). kRests: a hand
        // plays its lane, so it must not start. 0: any other event
        uint8_t side;
        int8_t notch;   // for PRINT (tapHit's notch)
        bool start;
        NoteStart note;
    };
    static constexpr int kQueue = cap::kEventQueue;
    using Queue = EventQueue<Ev, kQueue, cap::kEventsNear>;

    struct StepRead {
        int note, vel, gate, prob;   // gate in 32nds of a step, prob in %
        int chord, inv, spread, strum;   // ms
    };
    // always_inline, here and in laneRoot: -Os outlines them, and the step block pays a call per lane
    __attribute__((always_inline)) const Ground& ground() const {
        return pj_.grounds[tp_.pat < kGrounds ? tp_.pat : 0];
    }
    const LaneHead& head(int li) const { return ground().lanes[li]; }
    const StepCore& core(int li, int i) const { return stepAt(ground(), li, i); }
    int laneLen(int li) const { return head(li).len; }
    bool laneMuted(int li) const { return app::laneOut(pj_, tp_, li); }
    bool laneSampler(int li) const { return pj_.sounds[li].engine == core::unit::Sampler; }
    __attribute__((always_inline)) int laneRoot(int li) const { return head(li).root; }
    int laneSample(int li) const { return pj_.sounds[li].params[0]; }
    int laneSlice(int li, int i) const { return pj_.sounds[li].params[lanePageIndex(PG_SLC) * kParamsPerPage + i]; }
    // RIDE (worlds/World.h, app/SequencerRide.cpp): the step a riding lane reads on a line, instead of the clock's own.
    // `k`: 0 this line, 1 the next. `ph`: a phrase lane's phrase.
    uint16_t ride_[cap::kWorldSlots][2] = {};   // each slot's answer for this line and the next (0: as written)
    static constexpr int kTwice = 2;   // kRideTwice, as a roll
    static constexpr uint16_t kPlayedAgain = 1u << kLanes;
    uint16_t rode_ = 0;   // the lanes that read this line so, and kPlayedAgain once it has been
    uint8_t ridePat_ = 0;
    static constexpr int16_t kNowhere = -1, kLate = -2, kLoopTurned = 0x1000;
    // a loop in SYNC aboard: the step the next line goes straight on with (+ kLoopTurned: backwards). kLate: this line
    // is played again, for a late key
    int16_t loopNext_[cap::kLanes] = {};
    uint16_t twice_ = 0;   // riding lanes whose step plays again half a step later
    int ridden(int li, uint32_t place, int k, const Phrase* ph);
    uint32_t ridersOf(int s) const;
    // HANDS: the lane keys down on each slot's page, and what waits for the next line
    struct Fingers {
        uint32_t down = 0;   // as worlds::Hand::keys
        uint32_t keys = 0;   // held from the line on, if `due`; 0: let go before it came
        bool due = false;
        // a key went down since the last line; the hold that is on began with one that did
        bool fresh = false, tap = false;
        worlds::Hand was;   // the hold before this line's, for two doors let go together
    };
    Fingers fingers_[cap::kWorldSlots];
    uint8_t again_ = 0;   // the slots whose riders play the line just gone again
    void askRide(core::Tick line);
    void handsAtPlay();
    void handKey(const LiveHit& h, uint64_t at);
    void takeHand(int s, core::Tick line);
    void rideAgain(uint32_t nowMs);
    int sliceMode(int li) const { return laneSampler(li) ? laneSlice(li, SLC_MODE) : (int)SLICE_OFF; }
    bool stepPlays(int li, int i, bool fill) const { return app::stepPlays(ground(), li, i, fill); }
    // `locks`: in run-time keys.
    StepRead stepRead(int li, int i, Lock* locks = nullptr, int* nLocks = nullptr) const {
        return stepRead(ground(), li, i, locks, nLocks);
    }
    StepRead stepRead(const Ground& g, int li, int i, Lock* locks, int* nLocks) const {
        const StepCore& s = stepAt(g, li, i);
        StepRead r{stepNote(s), s.vel, s.gate, s.prob, 0, 0, 0, 0};
        const bool smp = laneSampler(li);
        int first = 0, m = 0;
        // a clear Ground::locked bit: no search of the cold pool
        const int n = mayHaveLocks(g, li, i) ? findLocks(g, stepPos(li, i), &first) : 0;
#if DBOY_LOCKED_CHECK
        // a writer bypassed Ground::locked's keepers (Model.h)
        if (n == 0 && findLocks(g, stepPos(li, i), &first) != 0) __builtin_trap();
#endif
        // the song's kit is on: locks on another engine's or effect's values wait
        const bool rests = tp_.songKit.on;
        for (int k = 0; k < n; ++k) {
            const StepLock& sl = g.locks[first + k];
            if (rests && lockLost(tp_.songKit.lanes, li, sl.key)) continue;
            if ((unsigned)(sl.key - kLockStep) < kLockSteps) {
                if (sl.key == lockKeyOfStep(LS_CHORD)) r.chord = sl.value;
                else if (sl.key == lockKeyOfStep(LS_INV)) r.inv = sl.value;
                else if (sl.key == lockKeyOfStep(LS_SPREAD)) r.spread = sl.value;
                else r.strum = sl.value;
                continue;
            }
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
        for (int k = 0, n = stepLocks(li, i, l); k < n; ++k)
            if (l[k].key == key) return l[k].value;
        return otherwise;
    }
    int groundLen() const { return groundLen(tp_.pat < kGrounds ? tp_.pat : 0); }
    int groundLen(int gi) const { return pj_.grounds[gi].bars * cap::kStepsPerBar; }
    // Always on a bar line: a Ground made shorter under the playhead plays on to the end of its bar.
    bool wraps(int ps) const { return ps >= groundLen() && ps % cap::kStepsPerBar == 0; }
    // a sampler's notes are semitones
    int rootOf(int li) const { return laneSampler(li) ? 0 : laneRoot(li); }
    // KEY or CHORD sampler lanes play the harmony as semitones over the lane's tonic (a sample with a root:
    // SampleLib::keyShift).
    int smpTonic(int li) const { return laneTonic(laneRoot(li), pj_.key); }
    void toTonic(int li, int* notes, int n) const;   // out of line: the step block pays one flag test
    static constexpr int kAboveBits = 4;
    int keyChord(int li, const LaneHead& lane, int note, uint8_t marks, core::Tick t);
    // `above`: what a KEY lane's chord has over its degree (lens::stackedOn)
    int chordStep(NoteStart& first, int li, Follow f, bool scale, int notch, int above, core::Tick t, const int* notes,
                  int n, Lock* sl, int ns);
    // Lane li's pass at step line `place` since the Ground landed or PLAY, for FIRST and A of B. `place` may be
    // groundLen(): the next pass's first line.
    uint32_t lanePass(int li, uint32_t place) const {
        const uint32_t gl = (uint32_t)groundLen(), len = (uint32_t)laneLen(li);
        uint32_t gp = groundPass_;
        if (place >= gl) {
            place -= gl;
            ++gp;
        }
        return len ? lanePassOf(len, gl, place, gp) : 0;
    }
    static uint32_t lanePassOf(uint32_t len, uint32_t gl, uint32_t place, uint32_t gp) {
        return gp * ((gl + len - 1) / len) + place / len;
    }
    // groundPass_ after the wrap, if the Ground plays on
    uint32_t passAfter() const {
        return !rowOn_ || (tp_.jumpTo < 0 && row_.pass + 1 < pj_.row[row_.slot].times) ? groundPass_ + 1 : 0;
    }
    // added to a step number (no run is that long): the dice of DOUBLE's second step
    static constexpr uint32_t kSecondDice = 1u << 27;
    void speedLane(int li, int len, int rate, int nextPs, core::TickPos line, int mode, bool playedEarly, bool fill,
                   bool carded, uint32_t nowMs);
    bool lastSpeedHit(int li, uint32_t place, core::TickPos line) const;
    // ---- LEAN: a lane sounds `lean` ticks off its hits. Before the queue all goes by the hit's own tick; only the
    // event's place in the queue moves.
    // How many ticks early lane li's hit is needed (0 or less): its LEAN, or an earlier follower's
    __attribute__((always_inline)) int earliest(int li) const { return leans_ ? earliestLean(li) : 0; }
    int earliestLean(int li) const;
    // how far from `at` its hit sounds (added to a place; it wraps when early)
    core::TickPos leantBy(int li, core::TickPos at) const;
    __attribute__((always_inline)) void pushLeant(const Ev& e, core::TickPos at) {
        if (leans_) pushLeaning(e, at);
        else push(e);
    }
    void pushLeaning(const Ev& e, core::TickPos at);
    // not before the step line being played
    core::TickPos noSooner(int64_t pos) const { return pos > (int64_t)line_ ? (core::TickPos)pos : line_; }
    void flash(int li, uint32_t nowMs) {
        if (!leans_ || !head(li).lean) tp_.hitAtMs[li] = nowMs;
    }
    int scaled(int pitch) const { return pj_.key + lens::pulled(pitch - pj_.key, pj_.scale); }   // IN KEY
    bool moves(int li) const { return harm_.carries() && movesAlong(lensOf(li), pj_.sounds[li].role); }   // MOVE
    Follow lensOf(int li) const { return app::lensOf(head(li), pj_.sounds[li].role, laneSampler(li)); }

    void step(uint32_t nowMs);
    void stepLanes(uint32_t g, core::TickPos at, int ps, uint32_t only, uint32_t nowMs);
    void readEarly(int li, int j, int mode, core::TickPos line, int micro, uint32_t place, uint32_t g, bool fill,
                   bool carded, uint32_t nowMs);
    void rereadNext(uint32_t nowMs);
    void playStep(int li, int i, int mode, core::TickPos line, int micro, uint32_t place, uint32_t nowMs);
    template <bool kPhrase>
    void play(int li, int i, const StepCore& sc, int mode, core::TickPos line, int micro, uint32_t place,
              core::TickPos span, int chord, uint32_t nowMs);
    // FIRST, A of B; a step held back is traced `micro` ticks off `line`. Inline: most steps cost one compare.
    bool passes(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro) {
        return (cond != COND_FIRST && cond < kCondAofB) || condPasses(li, cond, place, line, micro);
    }
    bool condPasses(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro);
    // ---- FOLLOW LANE plays every hit its target sounds. followers_[t]: the lanes that follow t, a chain resolved to
    // its end (a loop plays nothing), as of the last step line.
    void findFollowers(uint32_t lanes);   // a bit per FOLLOW lane
    // `raw`: the pitch before the scale
    void echoNote(const Ev& e, int target, int raw, core::TickPos at);
    struct HitInfo {
        core::Tick t;
        uint8_t vel, rank, value;
        uint8_t origin;   // li's own hit's (a follower's is Follow)
        uint8_t from;   // the world slot, or WorldSlots::kFromSteps
        uint8_t ground;
        // for PRINT: the step's note as stored (a world hit's: the position it played; an OWN NOTES lane's 0)
        int8_t note;
        uint8_t gate;
        uint8_t step;   // the lane step it came from, or kNoStep
    };
    // inline: the lane's own hit stays in the step block
    __attribute__((always_inline)) void hit(int li, const HitInfo& h, uint32_t nowMs) {
        probe(core::ProbeKind::Hit, h.t, li, h.origin, h.vel);
        flash(li, nowMs);
        counted(li);
        if (ring_) ring_->keep(li, h.t, h.ground, h.note, h.vel, h.gate, h.step, 1, h.step == kNoStep);
        if (heardLanes_ >> li & 1) hear(li, h.t, h.vel, h.value, h.rank, h.from);
        if (followers_[li]) hitFollowers(li, h, nowMs);
    }
    void hitFollowers(int li, const HitInfo& h, uint32_t nowMs);
    bool makeRoom(const Ev& in);   // a full queue: false, `in` is dropped (C1). Kept cold, out of push
    void removeAt(int i);   // at heap position i
    void reserve(Ev& e, const Lock* locks, int ns) {
        e.note.ahead = sink_.reserveAhead(e.note.lane, locks, ns);
        if (e.note.ahead == NoteStart::kNoAhead) ++locksUnkept_;
    }
    // Must be called for a reserved start that will never reach noteOn, and an effects lock set that will never take
    // hold
    void forget(const Ev& e) {
        if (e.note.ahead == NoteStart::kNoAhead) return;
        if (e.start && e.fx == 0) sink_.releaseAhead(e.note.ahead);
        else if (e.fx == 1) fxShelf_.release(e.note.ahead);
    }
    // inline: a step with none stays in ITCM
    void land(core::Tick t, uint32_t place, bool all) {
        if (tp_.due.waiting()) landDue(t, place, all);
    }
    // Sounds or effects were written from inside a block: their players must look at all of them (KnobLog::touched).
    void moved() { tp_.knobs.touched = ~0u; }
    void openFlips();
    void landDue(core::Tick t, uint32_t place, bool all);   // all: also those of later lines
    void songGone();
    // ---- Cards (app/Performers.h)
    void kitLand(core::Tick t, const core::Landing& l);   // app/KitSwap.h
    void cardsStep(core::Tick t, uint32_t place) {   // a spent LIFE lifts on the bar line
        if (place % cap::kStepsPerBar == 0)
            for (int l = 0; l < kLanes; ++l) {
                lastBarHits_[l] = barHits_[l];
                barHits_[l] = 0;
            }
        if (tp_.cards.any()) {
            performers_.cardsMove(t, place, lastBarHits_);
            moved();
        }
    }
    __attribute__((always_inline)) void counted(int li) { ++barHits_[li]; }
    void ratedStep(int li, int len, int mode, core::TickPos at, uint32_t place, bool fill, uint32_t nowMs);
    // Lanes a card repeats (CardDo::Replay): the ring holds each lane's bars, taken as the card lands. After PLAY a
    // lane first plays that many bars itself.
    void replayStep(uint32_t g);
    void replayLane(int li, uint32_t place, int nextPs, core::TickPos line, bool playedEarly, uint32_t nowMs);
    bool cardMasked(int li, uint32_t place, core::Tick t) const {
        if (!(tp_.cards.mask[li] >> (place % cap::kStepsPerBar) & 1)) return false;
        probe(core::ProbeKind::Silenced, t, li, (uint8_t)core::Origin::Step, (int)core::Why::CardMask);
        return true;
    }
    void energize(core::Tick t, uint32_t place);   // from the landed FILL hold and the Ground's rest
    bool lastHitOfBar(int li, uint32_t place, bool lift) const;
    // a TEMP release: the log's values go home
    void tempLand(core::Tick t, const core::Landing& l);
    // a release due in this block lands at its start, so the block's recompose plays home on the line
    void tempEarly(uint64_t end);
    static void worldTap(void* ctx, int s, const WorldSlots::Placed& p, uint8_t side, uint32_t nowMs);
    void tapHit(int s, int gi, int ps, const worlds::TimedHit& h, core::Tick at, uint32_t nowMs, uint8_t side);
    void hearAhead(int li, int j, uint32_t place, core::TickPos pos, uint32_t dice, bool fill);
    // side: a shadowed slot's sideTag, else 0
    __attribute__((always_inline)) void hear(int li, core::Tick t, int vel, int value, int rank, uint8_t from,
                                             uint8_t side = 0) {
        worlds_.hear(running_, li, t, vel, value, rank, from, side);
    }
    // how high a World hears step i (WorldHit::value); `note` without a step: a Phrase's place
    uint8_t heightAt(int li, int i, int note) const;
    void handOn(int li, int vel, int notch);
    void hearStep(int li, core::Tick t, int vel, int i, int note);
    void syncLane(int li, uint32_t nowMs, int laneStep);
    const Phrase* phraseFor(int li);   // taken on a bar line (stepLanes); nullptr: silence
    void latchPhrase(int li);
    void phraseLane(int li, int len, uint32_t place, int nextPs, core::TickPos line, int mode, bool playedEarly,
                    uint32_t nowMs);
    void playRead(int li, int i, const StepCore& sc, int mode, core::TickPos line, int micro, uint32_t place,
                  core::TickPos span, int chord, uint32_t nowMs);
    void phraseHits(int li, const Phrase& ph, int i, uint32_t place, core::TickPos line, int mode, int early,
                    uint32_t nowMs);
    int pickSlice(const SliceMap& m, int li, int stepIx, int pos, uint32_t k, uint8_t& rev);
    void pushFxLocks(int li, int part, const Lock* locks, int n, core::TickPos here, core::TickPos until);
    Ev* pop();
    void again();
    void enter(Ev* e);
    bool patternEnd();   // false: a song that stops has ended
    void push(const Ev& e);
    void dropStarts();
    static constexpr uint8_t kRests = 0xff;   // Ev::side
    void restLanes(uint64_t end);
    void deliver(uint64_t end, uint32_t nowMs);
    uint64_t timeOf(const Ev& e) const;
    uint64_t lineSample(core::TickPos line);   // rounded down; kept for the step being read (lineKey_)
    struct KeyHeld {
        uint64_t at;
        uint16_t place;
        uint8_t lane, ground;
        bool on, rec;
        lens::Spelt sp;
    };
    double intoStep(uint64_t at) const;
    void keyLength(KeyHeld& k, uint64_t end);
    void keepHit(int li, int vel, int pitch, uint64_t at, uint8_t key, bool exact = false);
    int64_t tickPlayed(int li, uint64_t at) const;
    const HeardChord& chordOver(int li, uint64_t at, bool rec);
    int pressed(const LiveHit& h, const HeardChord& over);
    void spelt(LaneNote& n, int li, int pitch, const HeardChord& c);
    struct Reading {
        lens::Lane lane;
        lens::Chord chord;
    };
    Reading reading(int li, uint8_t home, const HeardChord& c);   // lane li's PITCH, and the chord it reads
    // a sampler's hit is semitones over this
    int under(int li) const { return !laneSampler(li) ? 0 : lensOf(li) == Follow::Free ? laneRoot(li) : smpTonic(li); }
    int read(int li, const LaneNote& n, const HeardChord& c);
    void keyUp(const LiveHit& h, uint64_t at);
    void heldEnds(uint32_t mine, uint64_t end);
    void strike(const LiveHit& h, uint64_t at, uint32_t token, int pitch);
    static constexpr uint32_t kLitToken = 1u + cap::kLanes;   // a lane key's are 1 to kLanes
    Lit lit_;
    uint8_t litTurn_ = 0;   // the one struck last
    uint8_t litVel_ = 0;
    bool litSoon_ = false;   // the sounding one went out: the next comes with the next eighth
    uint64_t litAt_ = 0;
    void light(const LiveHit& h, uint64_t at);
    void litStrike(uint64_t at);
    void litTurns(uint64_t end, bool stepped);
    void playLive(int frames);
    void retime(core::TickPos from);   // a new anchor: what is queued at or after `from` moves with it
    double stepSamples() const { return sr_ * 60.0 / bpm() / 4.0; }
    uint32_t draw(int li, uint8_t purpose, uint32_t k = 0) const;   // k: the k-th draw of one decision
    bool chance(int li, uint8_t purpose, uint32_t k, int pct, int of) const {
        return (int)core::below(draw(li, purpose, k), (uint32_t)of) < pct;
    }
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Project& pj_;
    Transport& tp_;
    NoteSink& sink_;
    double sr_ = 44100.0;
    uint64_t clock_ = 0;
    uint32_t lastMs_ = 0;
    core::TickClock ticks_;
    static constexpr core::TickPos kNoLine = ~core::TickPos(0);
    core::TickPos lineKey_ = kNoLine;   // lineSample's memo: must be cleared wherever ticks_ changes
    uint64_t lineAt_ = 0;
    double lineSampled_ = 0.0;   // before rounding down
    bool running_ = false;
    bool ending_ = false;   // a song's last step has played; stop where the next would start
    // The song row (app/Row.h). At a step line its changes land after the hand's; at the Ground's wrap it names the
    // next Ground. A Ground queued by hand plays once in between (rowAside_: none of the row's changes land).
    RowCursor row_;
    bool rowOn_ = false, rowAside_ = false, rings_ = false;
    bool rowEnters_ = false;
    bool soundsLanded_ = false;
    void knobsLeap(uint64_t end);
    void knobsGlide(int frames);
    uint8_t knobSlot_ = 0;   // whose knob moves are held
    bool rowFill_ = false;
    bool rowGoes_ = false;   // the song has gone and a Ground loops: what it moved goes home at the next step line
    bool movesLate_ = false;   // a song came on the bar before its knob moves were in: they are entered when they are
    // the hand has called the row off (one that gives way to another song plays to its line)
    bool rowRests() const { return tp_.rowNext != RowNext::None && !tp_.song.waits(); }
    void rowTurns();
    void rowGoTo();   // to Transport::startAt
    void rowBegins(bool over);
    void rowStart(int slot);
    void draftNext();
    void rowStep(core::Tick t, uint32_t place);
    void carry(core::Tick t, uint32_t place);
    int rowAfter() const;   // the Ground after this pass: itself, another, or kRowEnds
    static constexpr int kRowEnds = -1;
    bool wrapsSame() const { return tp_.nextPat < 0 && (!rowOn_ || rowAfter() == tp_.pat); }
    bool turnsAt(int ps) const { return tp_.rowNext != RowNext::None && ps % cap::kStepsPerBar == 0; }
    // the step after `ps`; -1: another Ground's or song's
    int placeAfter(int ps) const { return turnsAt(ps + 1) ? -1 : !wraps(ps + 1) ? ps + 1 : wrapsSame() ? 0 : -1; }
    // `song`: the row's from its slot. False: nothing came of it
    bool landOne(core::Tick t, const core::Landing& l, bool song = false);
    // `l` made by hand with REC on over the song (Transport::taken)
    void take(core::Tick t, const core::Landing& l);
    // a bit per landSubject (app/Take.h) the take set on this line: the row must leave those to the hand
    uint16_t took_ = 0;
    bool tookIt(const core::Landing& l) const;
    void rowEnter(core::Tick t, uint32_t place);   // what the slots before its cursor set is set
    // the slot's kit lands, or the player's own comes back (0). False: it is on already, or not staged
    bool rowKit(core::Tick t, uint8_t kit);
    void rowHome(core::Tick t);   // the song is over
    void rowStops();   // the same with nothing playing on: its kit stays while it rings
    void songLand(core::Tick t);   // on this bar line (app/SongSwap.h)
    bool songDue_ = false;   // at the next step line
    void rowLeave(core::Tick t);
    uint32_t gen_ = 0;   // Transport::playGen when this run started
    uint32_t fxToken_ = 0;
    LockShelf<kLanes * 2> fxShelf_;   // a step's and the next's per lane
    uint32_t locksUnkept_ = 0;
    Queue q_;
    static constexpr uint32_t kSeed = 0x9e3779b9u;
    uint32_t seed_ = kSeed;   // for the next PLAY
    uint32_t runSeed_ = kSeed;
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    uint8_t drops_ = 0;
    EnergyRamp ramp_;
    uint8_t energy_ = EN_GROUND;
    enum Peak : uint8_t { kBelowPeak, kRestPeak, kFillPeak };
    Peak peak_ = kBelowPeak;   // Energy at Peak: where the Ground rests, or lifted there by FILL
    const Ground* gr_ = nullptr;   // step() reads the volatile pattern once
    uint32_t heardLanes_ = 0;   // set at each step line
    uint32_t finds_ = 0;
    // heard lanes whose next step was heard a step ahead (hearAhead); this line's
    uint32_t heardEarly_ = 0, heardNow_ = 0;
    uint64_t ghost_[kLanes] = {};
    static constexpr uint8_t kLights = 0x80;   // in Ev::ghost, over a lane step + 1 (at most 64)
    static_assert(cap::kMaxSteps <= 64, "a lane's ghost steps are one 64-bit row");
    HitRing* ring_ = nullptr;
    uint32_t held_ = 0;
    int32_t replayFrom_[kLanes] = {};   // a lane waiting to be held: the step its bars are counted from
    // the step whose dice are drawn: a step read early keeps its own
    uint32_t dice_ = 0;
    uint16_t phraseId_[kLanes] = {};   // taken on its last bar line (stepLanes); its slot in pj_.phrases, -1 none
    int8_t phraseSlot_[kLanes] = {};
    core::TickPos line_ = 0;   // the step line being played, or the last one
    bool leans_ = false;
    uint16_t early_ = 0;   // a bit per lane: its next step started before its line, so its line must skip it
    uint16_t followers_[kLanes] = {};   // a bit per lane following lane i
    uint32_t followLanes_ = 0;   // none: followers_ is all clear
    uint32_t groundPass_ = 0;   // since it landed or PLAY (lanePass)
    uint16_t groundBpm_ = kFollowBpm;
    uint8_t groundSwing_ = kFollowSwing;
    // what the tick clock runs at (a new one takes hold at the next step)
    int clockBpm_ = -1, clockSwing_ = -1;
    TempoSlide slide_;
    uint8_t slidePat_ = 0;
    int heardBpm_ = 0;   // the last step's, an outside clock aside
    void readTempo(bool step) {   // `step`: for the next one of a run, else for its first
        const Ground& g = ground();
        groundBpm_ = g.bpm;
        groundSwing_ = g.swing;
        if (step && tp_.pat == slidePat_) ++slide_.at;
        else if (step) slide_.land(heardBpm_);
        else slide_ = rowOn_ && tp_.playing ? rowTempos(pj_, row_.slot, [](int, uint32_t) {}) : TempoSlide();
        slidePat_ = tp_.pat;
        const bool on = slide_.on(g);
        heardBpm_ = on ? slide_.bpm(pj_, g) : bpmOf(pj_, g);
        tp_.slideBpm = on ? (uint16_t)heardBpm_ : 0;
    }
    WorldSlots worlds_;
    Harmony harm_;
    Performers performers_;
    static_assert(kLanes <= 16, "early_ has a bit per lane");
    uint16_t barHits_[kLanes] = {};
    uint16_t lastBarHits_[kLanes] = {};
    // What the step block reads stays above, within an instruction's reach: a new member goes below.
    //
    // each lane key's note, and the step REC wrote it on; then the last MIDI key on each lane
    KeyHeld keyHeld_[cap::kLanes * 2] = {};
    int8_t midiPitch_[cap::kLanes] = {};
    LaneNote litAs_[Lit::kMost];
    // Lanes in and out of Worlds (Transport::seat). A bar line's changes are settled a few steps early
    // (WorldSlots::settles), before the World has said anything for that line, so exactly one of its first hits and the
    // lane's own first step sounds.
    struct Seats {
        uint8_t on[kLanes] = {}, channel[kLanes] = {};
    };
    Seats seats_, coming_;
    core::Tick turnAt_ = ~0u;   // the bar line coming_ is for, ~0: not settled
    uint16_t turns_ = 0;
    uint16_t inWorlds_ = 0;
    uint8_t seatGround_ = 0xff;
    // followers_ before the settled bar line and from it on: a hit read ahead goes to those who follow on its own tick
    uint16_t followersAt_[2][kLanes] = {};
    void seat(uint32_t g, int ps);
    void seatLine(uint32_t g, int in);
    void seatNow(uint32_t lanes);
    void seated();
    uint8_t playedBy(int li, const LaneHead& h) const { return inWorlds_ >> li & 1 ? (uint8_t)SRC_WORLD : h.under; }
    ThinRing thin_;
    bool thinned(int li, int i, const StepCore& sc) const {
        return gr_->lanes[li].rests && cuts_.of(*gr_, tp_.pat, li, nullptr).rests(sc, i);
    }
    bool thinWorld(int li, int gi, int s, const worlds::TimedHit& h, core::Tick at, int place, bool home);
    bool thinSilences(int li, int i, const StepCore& sc, core::TickPos line, int micro);
    void thinWork();
    mutable ThinCuts cuts_;
};

}   // namespace app

#endif
