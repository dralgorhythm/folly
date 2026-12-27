#ifndef __APP_WORLDSLOTS_H
#define __APP_WORLDSLOTS_H

#include <stdint.h>


#include "app/Model.h"
#include "app/Transport.h"
#include "core/Probe.h"
#include "core/Tick.h"
#include "core/TickClock.h"
#include "worlds/WorldHost.h"

// The world slots (W00): the host side of C2 that the sequencer owns (sequencer cut 3, architecture 2026-12-21). Each slot is started from the
// playing Ground's setup on a bar line (PLAY, a type change, a Ground landing), runs `lead` ticks ahead of the transport so QUANTIZE never needs a
// past tick, and is ticked once per tick as that tick falls due in an audio block (C2 rule 2: never a step's worth at once, so a dear world spreads
// over the blocks). Here: the slots, their leads and due times, TEMP's shadow copies, the input bus (what a slot hears) and QUANTIZE. What a
// placed hit does to the lanes (COMBINE, Energy, the event it queues) is the Sequencer's: run() hands it each placed hit, in coupling order.
namespace app {

class WorldSlots {
   public:
    static constexpr uint8_t kFromSteps = 0xff;   // HeardHit::from: a step lane's hit, not a slot's proposal
    static constexpr int kCopies = 2;             // a world slot, and its TEMP shadow's home copy

    WorldSlots(Project& pj, Transport& tp, const core::TickClock& ticks) : pj_(pj), tp_(tp), ticks_(ticks) {}
    void setProbe(core::ProbeSink sink, void* ctx) { probe_ = sink; probeCtx_ = ctx; }

    // Readings (L6) for LISTEN: latched every world tick, 0..65535 read as 0..1
    // C2 `ride`, 0 unless the slot runs the playing Ground's world: on a new Ground's first line the slot still holds the last one's (it starts
    // again when it next ticks, after the step). The copy TEMP tweaks answers.
    uint16_t ride(int slot, core::Tick t) const {
        const Run& r = slots_[slot];
        if (!r.slot.desc || !r.slot.desc->ride) return 0;   // (asked of every slot on every line)
        return r.ground == tp_.pat && r.type == pj_.grounds[r.ground].worlds[slot].type ? worlds::ride(r.slot, t) : (uint16_t)0;
    }
    // HANDS: what is held on slot `s`'s page, for its home copy as well: whichever plays on has it
    const worlds::Hand& hand(int s) const { return slots_[s].slot.hand; }
    void hold(int s, const worlds::Hand& h);   // (app/SequencerRide.cpp)
    void press(int s, uint8_t keys) {
        slots_[s].slot.pressed |= keys;
        if (shadow_[s].on) home_[s].slot.pressed |= keys;
    }
    uint16_t reading(int slot, int i) const { return slots_[slot].slot.readings[i]; }
    void view(int slot, worlds::SlotView& out) const { worlds::view(slots_[slot].slot, slots_[slot].next, out); }   // (under an AudioHold)
    uint32_t ticks(int slot) const { return slots_[slot].ticks; }
    uint32_t heardLate() const { return heardLate_; }
    int heardWaiting() const;   // hits in the ring that a World has still to hear (the test of its size)
    // The first step any slot's next tick can fall due in: before it, a block skips the world section (seq.block)
    uint32_t firstStep() const { return worldStep_; }
    int settles() const { return settles_; }   // how many steps before a bar line the first of its hits may be placed, one at least
    void newAnchor() { ++clockGen_; }   // the tick clock took a new anchor: every cached due time is stale

    void start(core::Tick at);   // PLAY: every slot from the playing Ground's setup, on the step at `at`

    // The block of `frames` before `end`: the slots' ticks that have fallen due, and each placed hit to `tap` (a plain function: the Sequencer's) before the next
    // tick runs. The slot whose World tick is earliest goes first (the lower one on a tie: coupling order), a slot after what is due of the World it hears,
    // TEMP's home copies last: the notes are the same at any tempo and block size. A step's block (`stepped`) runs no World, any other so many ticks and no
    // more; what is over waits for the blocks after it (its hits keep their ticks, and land late by that only when the lead is too small to absorb it).
    // A lead that grows at once is the longest wait: PLAY, or a new Ground, with QUANTIZE at 1/4 has 49 ticks a slot to run before its first line is whole.
    struct Placed {
        worlds::TimedHit h;
        core::Tick at;     // where QUANTIZE put it (never before the transport tick it was due at)
        uint8_t gi, ps;    // the Ground and step it falls in
    };
    static constexpr int kRoom = cap::kWorldChannels * cap::kHitsPerChannelPerStep;
    using Tap = void (*)(void* ctx, int s, const Placed& p, uint8_t side, uint32_t nowMs);   // (direct to the Sequencer: never on the step path)
    static constexpr int kShare = 32;          // the frames one share of ticks is for (the board's block); a longer block has as many more
    static constexpr int kShareTicks = 5;      // World ticks a share runs at most ...
    static constexpr int kSharePlacing = 2;    // ... and how many of them may place hits, which cost the most
    static constexpr int kCatchUp = 2;         // while a slot is more than a share behind, shares are so many times bigger
    void run(uint64_t end, int frames, bool stepped, bool running, Tap tap, void* ctx, uint32_t nowMs);

    // ---- TEMP's shadows (app/Temp.h). Each queued shadow hit names its slot and the shadow's parity (sideTag), so a new shadow never judges an
    // old one's hits.
    void landShadows(core::Tick t);   // a TEMP release lands on tick t: every running shadow hands back from there
    bool sidePlays(uint8_t side, core::Tick t) const {   // a tagged hit sounds from its side of the landing: the tweaked copy before it, the home copy from it
        const int g = side - 1;
        const core::Tick land = shadowLand_[g >> 2][(g >> 1) & 1];
        return (g & 1) ? t >= land : t < land;
    }

    // ---- the input bus (C2): lane li's hit, kept (while `running`) for the slots of the playing Ground that hear that lane until each took it.
    // `from`: the slot that proposed it, or kFromSteps; `side`: a shadowed slot's sideTag, else 0.
    void hear(bool running, int li, core::Tick t, int vel, int value, int rank, uint8_t from, uint8_t side);

   private:
    struct Run {
        worlds::Slot slot;
        core::Tick next = 0;          // the world tick it runs next (world time: the musical tick of what it proposes)
        core::Tick lead = 0;
        core::UnitId type = core::kNoUnit;  // the setup it was started from (an id this build lacks runs as an empty slot)
        uint8_t ground = 0;           // the Ground it was started from
        uint32_t seed = 0;            // ... and the seed (a reseed, a card's, restarts it on the bar line)
        core::Tick lastAt[cap::kWorldChannels] = {};   // where each channel's last hit was placed: a later one QUANTIZE pulls there merges away
        bool placed[cap::kWorldChannels] = {};
        uint32_t ticks = 0;
    };
    // Where a slot's next tick falls in samples, kept until the tick or the tick clock's anchors change (clockGen_), so a block with no tick
    // due costs a compare, not a trip through the tick clock.
    struct Due { core::Tick tick = ~0u; uint32_t gen = 0; uint64_t at = 0; };   // (at: the sample, floored: at < end the same for a whole end, with no double compare per block)
    // A hit a slot may hear: the followed lane's hits as it played them, kept until every slot that hears that lane took it.
    struct HeardHit {
        core::Tick t;
        uint8_t lane, vel, value, rank;
        uint8_t from;    // the world slot that proposed it, kFromSteps for a step
        uint8_t taken;   // a bit per slot that has heard it (or may never); a shadow's home copy of slot s is bit kWorldSlots + s
        uint8_t side;    // a shadowed slot's proposal: its sideTag (TEMP); 0 an ordinary hit
    };
    static constexpr int kHeard = 32;   // a ring: the heard lanes' hits, kept for the few steps a slot runs ahead. 24 waited at most in 2,376 runs, Tombola's with TEMP held (#2148); world_lanes plays that one
    // TEMP's shadow worlds: a slot whose knobs TEMP moved runs a home copy beside it, on the home knobs, until the landing hands the lanes back to it
    struct Shadow {
        bool on = false;
        bool landed = false;     // the release landed at shadowLand_: the copies run on until the tweaked one has proposed all before it
        uint8_t par = 0;         // which of the slot's two landing ticks this shadow's hits read
        uint8_t home[cap::kWorldKnobs + 1] = {};   // the home copy's knobs and MISCHIEF (TempLog::worldHome when it started)
    };
    static uint8_t sideTag(int s, int par, bool home) { return (uint8_t)(1 + s * 4 + par * 2 + (home ? 1 : 0)); }

    void startSlot(Run& r, int s, int gi, core::Tick at);
    void latch(Run& r, const uint8_t* knobs, uint8_t mischief);
    bool other(const Run& r, const WorldSetup& ws) const { return ws.type != r.type || ws.seed != r.seed; }   // the setup asks for another start
    void setLeads(int gi);
    void nextStep();
    // A transport tick is due once its step has been read (so the lane state it meets is that step's) and it falls before the end of the block.
    // (inline: every block asks it of each slot)
    bool due(core::Tick t, uint64_t end, Due& d) const {
        if (tp_.gstep < 0 || t / cap::kTicksPerStep > (uint32_t)tp_.gstep) return false;
        if (d.tick != t || d.gen != clockGen_) { const double at = ticks_.sampleOf(core::posOf(t)); d = Due{t, clockGen_, at > 0 ? (uint64_t)at : 0}; }
        return d.at < end;
    }
    void shadows(int s, bool running);   // slot s's shadow: started when TEMP moved its knobs, kept or handed back (before the slot runs)
    static core::Tick dueTick(const Run& r) { return r.next > r.lead ? r.next - r.lead : 0; }   // the transport tick its next tick is due at
    bool waits(const Run& r, int s, bool home) const;
    int pick(uint64_t end);
    bool tick(int s, bool home, Tap tap, void* ctx, uint32_t nowMs);   // home: the shadow's home copy of slot s, silent until the landing
    void placeOf(uint32_t gstep, int& gi, int& ps) const;
    int heardBy(int s, bool home, int li, core::Tick w, worlds::WorldHit* out, int cap);
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Project& pj_;
    Transport& tp_;
    const core::TickClock& ticks_;
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    Run slots_[cap::kWorldSlots];
    Due due_[cap::kWorldSlots];
    Run home_[cap::kWorldSlots];
    Due dueHome_[cap::kWorldSlots];
    Shadow shadow_[cap::kWorldSlots];
    core::Tick shadowLand_[cap::kWorldSlots][2] = {};   // per slot and parity: the landing tick (~0: not landed, the tweaked copy plays)
    HeardHit heard_[kHeard] = {};
    uint8_t heardAt_ = 0;
    uint32_t heardLate_ = 0;
    int settles_ = 1;
    uint32_t worldStep_ = 0;      // firstStep()
    uint32_t clockGen_ = 0;       // counts the tick clock's new anchors (PLAY, a tempo or swing edit, an outside clock's step)
    static_assert(cap::kWorldSlots * 2 <= 8, "HeardHit::taken holds the home copies' bits too");
};

}  // namespace app

#endif
