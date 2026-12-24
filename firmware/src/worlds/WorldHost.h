// The host side of one world slot: what no world repeats (C2). CYCLE snapshot and restore by memcpy,
// the Energy threshold on rank, QUANTIZE toward a grid, and merging two hits of a channel on one tick.
// Pure and integer; the sequencer owns the slots and taps channels into lanes.
//
// The interrupt's budget rule (W00, architecture ruling 2026-12-20): at most one of {a step's notes, slot A's tick, slot B's tick} runs in an
// audio block. A slot's tick that falls due in a block already spent waits (a block, two when both slots wait on one step); its hits keep
// their ticks. So the worst block is the dearest single one of the three, never their sum (app/Sequencer.cpp runWorlds).
#pragma once
#include <string.h>

#include "worlds/World.h"

namespace worlds {

// A hit placed in transport time: the world's hit, stamped with the tick it was proposed on.
struct TimedHit { Tick tick; uint8_t channel, vel, value, rank; };

#if DBOY_RIDE
constexpr int kLateKey = cap::kTicksPerStep * 9 / 20;   // HANDS: ticks after a step line that a key, down or up, still counts for it (count-ok: 45 hundredths of a step)
#endif

struct Slot {
    const WorldDesc* desc = nullptr;
    alignas(8) uint8_t state[cap::kWorldBytes] = {};
    alignas(8) uint8_t snapshot[cap::kWorldBytes] = {};
    uint8_t  knobs[kKnobs] = {};
    uint32_t seed = 0;
    uint8_t  mischief = 0;
    bool     shyMischief = false;   // WorldIn::shyMischief
    uint8_t  cycleBars = 0;       // 0 = off; else the loop length in bars
    bool     armed = false;       // a snapshot is held
    Tick     cycleStart = 0;
    uint16_t readings[cap::kReadings] = {};
    uint8_t  mischiefFired = 0;   // the last tick's
    uint8_t  stepHits[cap::kWorldChannels] = {};   // hits per channel in the current step
    uint8_t  rank[cap::kWorldChannels] = {};       // each channel's last hit's, for the page: is it one Energy holds back?
#if DBOY_RIDE
    Hand     hand;                // the lane keys held on its page (World.h HANDS); no keys: none
    uint8_t  pressed = 0;         // WorldIn::pressed, for the next tick
    const Hand* held() const { return hand.keys ? &hand : nullptr; }
#endif
    uint32_t dropped = 0;         // hits over cap::kHitsPerChannelPerStep (or on a channel the world lacks), for the diagnostics
};

// Start a world on a bar line. Knobs are copied; a null desc empties the slot.
void start(Slot& s, const WorldDesc* d, uint32_t seed, const uint8_t* knobs);

// What the WORLD page draws from (U04): one slot's state and the rest of a FaceIn, copied whole. The main loop takes it under an AudioHold.
struct SlotView {
    const WorldDesc* desc = nullptr;                // null: an empty slot
    alignas(8) uint8_t state[cap::kWorldBytes] = {};
    uint8_t  knobs[kKnobs] = {};
    uint16_t readings[cap::kReadings] = {};
    uint16_t cycle = 0;                             // FaceIn::cycle: set by settle(), after the hold
    uint8_t  mischiefFired = 0;
    // the raw clock the cycle is worked out from, copied as is (no 64-bit division while the audio is held off)
    Tick     now = 0, cycleStart = 0;
    uint8_t  cycleBars = 0;
    bool     armed = false;
    uint8_t  rank[cap::kWorldChannels] = {};        // Slot::rank
#if DBOY_RIDE
    Hand     hand;                                  // Slot::hand
    Tick ran() const { return now ? now - 1 : 0; }   // the last tick it ran (`now` is the one it runs next)
#endif
};
// Copy only: called under the AudioHold. `now` is the world tick the slot runs next (its own time).
void view(const Slot& s, Tick now, SlotView& out);
// Work out `cycle` from the copied clock: called after the hold is released.
void settle(SlotView& v);

// Change the loop. Takes effect on the next bar line: the snapshot is the state at that bar.
inline void setCycle(Slot& s, uint8_t bars) { s.cycleBars = bars; s.armed = false; }

// Run tick t (call once per tick, in order). Appends this tick's hits to out (up to cap) and
// returns how many it added. On a cycle boundary the state is restored before the world runs.
// At most cap::kHitsPerChannelPerStep hits per channel per step pass (that bound sizes the event
// queue); when a tick's hits overflow it, the highest rank numbers are dropped first.
// `heard` is the input bus for this tick (see World.h): the followed lane's hits, never this slot's own.
#if DBOY_RIDE
uint16_t ride(const Slot& s, Tick t);     // what the slot's world answers for the step starting on t (WorldDesc::ride), 0: as written, or it gives no order
uint16_t lights(const SlotView& v);       // the lights in the lane keys (WorldDesc::lights), 0: they are not its own
#endif
int tick(Slot& s, Tick t, TimedHit* out, int cap);
int tick(Slot& s, Tick t, TimedHit* out, int cap, const WorldHit* heard, uint8_t nHeard);

// How far ahead of the transport the host runs a slot so QUANTIZE q toward `grid` never needs a past tick.
inline Tick lead(uint8_t q, Tick grid) { return q && grid >= 2 ? grid / 2 : 0; }

// Energy: a hit sounds when its rank is at most the level (0..3). Monotone in the level by construction.
inline bool sounds(uint8_t rank, uint8_t energyLevel) { return rank <= energyLevel; }

// QUANTIZE 0..100 toward the nearest line of a grid of `grid` ticks: t' = t - (t - nearest) * q / 100.
Tick quantize(Tick t, uint8_t q, Tick grid);

// Two hits of one channel on one tick merge and keep the louder. Sorts by (tick, channel); returns the new count.
int merge(TimedHit* h, int n);

}   // namespace worlds
