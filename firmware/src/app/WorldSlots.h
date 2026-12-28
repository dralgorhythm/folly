#ifndef __APP_WORLDSLOTS_H
#define __APP_WORLDSLOTS_H

#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "core/Probe.h"
#include "core/Tick.h"
#include "core/TickClock.h"
#include "worlds/WorldHost.h"

// The host side of C2 that the sequencer owns. Each slot starts from the playing Ground's setup on a bar line, runs
// `lead` ticks ahead of the transport so QUANTIZE never needs a past tick, and is ticked once per tick as it falls due,
// never a step's worth at once. run() hands the Sequencer each placed hit, in coupling order.
namespace app {

class WorldSlots {
   public:
    static constexpr uint8_t kFromSteps = 0xff;   // HeardHit::from: a step lane's hit
    static constexpr int kCopies = 2;   // a world slot, and its TEMP shadow's home copy

    WorldSlots(Project& pj, Transport& tp, const core::TickClock& ticks) : pj_(pj), tp_(tp), ticks_(ticks) {}
    void setProbe(core::ProbeSink sink, void* ctx) {
        probe_ = sink;
        probeCtx_ = ctx;
    }

    // C2 `ride`; 0 unless the slot runs the playing Ground's world: on a new Ground's first line it still holds the
    // last one's. The copy TEMP tweaks answers.
    uint16_t ride(int slot, core::Tick t) const {
        const Run& r = slots_[slot];
        if (!r.slot.desc || !r.slot.desc->ride) return 0;   // asked of every slot on every line
        return r.ground == tp_.pat && r.type == pj_.grounds[r.ground].worlds[slot].type ? worlds::ride(r.slot, t)
                                                                                        : (uint16_t)0;
    }
    // HANDS on slot `s`, for its home copy too.
    const worlds::Hand& hand(int s) const { return slots_[s].slot.hand; }
    void hold(int s, const worlds::Hand& h);   // in app/SequencerRide.cpp
    void press(int s, uint8_t keys) {
        slots_[s].slot.pressed |= keys;
        if (shadow_[s].on) home_[s].slot.pressed |= keys;
    }
    uint16_t reading(int slot, int i) const { return slots_[slot].slot.readings[i]; }
    // under an AudioHold
    void view(int slot, worlds::SlotView& out) const { worlds::view(slots_[slot].slot, slots_[slot].next, out); }
    uint32_t ticks(int slot) const { return slots_[slot].ticks; }
    uint32_t heardLate() const { return heardLate_; }
    int heardWaiting() const;   // hits a World has still to hear
    // Before the first step a tick can fall due in, a block skips the world section.
    uint32_t firstStep() const { return worldStep_; }
    int settles() const { return settles_; }   // steps before a bar line its first hit may be placed, one at least
    void newAnchor() { ++clockGen_; }   // the tick clock took a new anchor: every cached due time is stale

    void start(core::Tick at);   // PLAY: every slot from the playing Ground's setup

    // Runs the ticks that fall due in the block of `frames` before `end`, handing each placed hit to `tap` before the
    // next tick. The earliest World tick goes first (the lower slot on a tie), a slot after what is due of the World it
    // hears, TEMP's home copies last: so the notes are the same at any tempo and block size. A step's block (`stepped`)
    // runs none, any other a bounded number; the rest waits, and lands late only when the lead is too small. Worst:
    // PLAY or a new Ground with QUANTIZE at 1/4, 49 ticks a slot.
    struct Placed {
        worlds::TimedHit h;
        core::Tick at;   // never before the transport tick it was due at
        uint8_t gi, ps;
    };
    static constexpr int kRoom = cap::kWorldChannels * cap::kHitsPerChannelPerStep;
    using Tap = void (*)(void* ctx, int s, const Placed& p, uint8_t side, uint32_t nowMs);
    static constexpr int kShare = 32;   // frames a share of ticks is for (the board's block)
    static constexpr int kShareTicks = 5;   // World ticks a share runs at most
    static constexpr int kSharePlacing = 2;   // of them, those that may place hits, which cost the most
    static constexpr int kCatchUp = 2;   // more than a share behind, shares are so many times bigger
    void run(uint64_t end, int frames, bool stepped, bool running, Tap tap, void* ctx, uint32_t nowMs);

    // TEMP's shadows (app/Temp.h). A queued hit carries its shadow's parity (sideTag), so a new shadow never judges an
    // old one's hits.
    void landShadows(core::Tick t);   // shadows hand back from there
    // the tweaked copy's hits before the landing, the home copy's from it
    bool sidePlays(uint8_t side, core::Tick t) const {
        const int g = side - 1;
        const core::Tick land = shadowLand_[g >> 2][(g >> 1) & 1];
        return (g & 1) ? t >= land : t < land;
    }

    // Lane li's hit, kept (while `running`) until each slot that hears that lane took it. `from`: the slot that
    // proposed it, or kFromSteps; `side`: a shadowed slot's sideTag, else 0.
    void hear(bool running, int li, core::Tick t, int vel, int value, int rank, uint8_t from, uint8_t side);

   private:
    struct Run {
        worlds::Slot slot;
        core::Tick next = 0;   // the world tick it runs next: the musical tick of what it proposes
        core::Tick lead = 0;
        core::UnitId type = core::kNoUnit;   // the setup it was started from; an unknown id runs as an empty slot
        uint8_t ground = 0;
        uint32_t seed = 0;   // a new seed restarts it on the bar line
        // each channel's last placed hit: a later one QUANTIZE pulls there merges away
        core::Tick lastAt[cap::kWorldChannels] = {};
        bool placed[cap::kWorldChannels] = {};
        uint32_t ticks = 0;
    };
    // A slot's next due time, kept until the tick or the clock's anchors change (clockGen_): a block with no tick due
    // costs a compare. the sample, floored: no double in the compare
    struct Due {
        core::Tick tick = ~0u;
        uint32_t gen = 0;
        uint64_t at = 0;
    };
    struct HeardHit {
        core::Tick t;
        uint8_t lane, vel, value, rank;
        uint8_t from;   // the proposing slot, or kFromSteps
        uint8_t taken;   // a bit per slot that has heard it (or may never); slot s's home copy is bit kWorldSlots + s
        uint8_t side;   // a shadowed slot's sideTag, else 0
    };
    static constexpr int kHeard = 32;   // a ring; at most 24 waited in 2,376 runs
    // A slot whose knobs TEMP moved runs a home copy beside it until the landing.
    struct Shadow {
        bool on = false;
        // the release landed at shadowLand_: both run on until the tweaked one has proposed all before it
        bool landed = false;
        uint8_t par = 0;   // which of the slot's two landing ticks its hits read
        uint8_t home[cap::kWorldKnobs + 1] = {};   // the home copy's knobs and MISCHIEF (TempLog::worldHome)
    };
    static uint8_t sideTag(int s, int par, bool home) { return (uint8_t)(1 + s * 4 + par * 2 + (home ? 1 : 0)); }

    void startSlot(Run& r, int s, int gi, core::Tick at);
    void latch(Run& r, const uint8_t* knobs, uint8_t mischief);
    // the setup asks for another start
    bool other(const Run& r, const WorldSetup& ws) const { return ws.type != r.type || ws.seed != r.seed; }
    void setLeads(int gi);
    void nextStep();
    // Due once its step has been read (so it meets that step's lane state) and before the block's end. Inline: every
    // block asks it of each slot.
    bool due(core::Tick t, uint64_t end, Due& d) const {
        if (tp_.gstep < 0 || t / cap::kTicksPerStep > (uint32_t)tp_.gstep) return false;
        if (d.tick != t || d.gen != clockGen_) {
            const double at = ticks_.sampleOf(core::posOf(t));
            d = Due{t, clockGen_, at > 0 ? (uint64_t)at : 0};
        }
        return d.at < end;
    }
    void shadows(int s, bool running);   // starts, keeps or hands back slot s's shadow; call before the slot runs
    static core::Tick dueTick(const Run& r) { return r.next > r.lead ? r.next - r.lead : 0; }
    bool waits(const Run& r, int s, bool home) const;
    int pick(uint64_t end);
    // `home`: slot s's home copy, silent until the landing
    bool tick(int s, bool home, Tap tap, void* ctx, uint32_t nowMs);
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
    core::Tick shadowLand_[cap::kWorldSlots][2] = {};   // per slot and parity (~0: not landed, the tweaked copy plays)
    HeardHit heard_[kHeard] = {};
    uint8_t heardAt_ = 0;
    uint32_t heardLate_ = 0;
    int settles_ = 1;
    uint32_t worldStep_ = 0;
    uint32_t clockGen_ = 0;
    static_assert(cap::kWorldSlots * 2 <= 8, "HeardHit::taken holds the home copies' bits too");
};

}   // namespace app

#endif
