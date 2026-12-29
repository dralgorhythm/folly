// The host side of one world slot: CYCLE, the Energy threshold on rank, QUANTIZE, and merging hits. Pure and integer;
// the sequencer owns the slots and taps channels into lanes.
// The interrupt's budget rule (app/WorldSlots.h): a step's block runs no World, any other a few World ticks at most. A
// tick that finds no room waits a block, and its hits keep their ticks.
#pragma once
#include <string.h>

#include "worlds/World.h"

namespace worlds {

// stamped with the tick it was proposed on
struct TimedHit {
    Tick tick;
    uint8_t channel, vel, value, rank;
};

// HANDS: ticks after a step line that a key, down or up, still counts for it
constexpr int kLateKey = cap::kTicksPerStep * 9 / 20;

struct Slot {
    const WorldDesc* desc = nullptr;
    alignas(8) uint8_t state[cap::kWorldBytes] = {};
    alignas(8) uint8_t snapshot[cap::kWorldBytes] = {};
    uint8_t knobs[kKnobs] = {};
    uint32_t seed = 0;
    uint8_t mischief = 0;
    uint8_t cycleBars = 0;   // 0 = off
    bool armed = false;   // a snapshot is held
    Tick cycleStart = 0;
    uint16_t readings[cap::kReadings] = {};
    uint8_t mischiefFired = 0;   // by the last tick
    uint8_t stepHits[cap::kWorldChannels] = {};   // in the current step
    // each channel's last, so the page can show what Energy holds back
    uint8_t rank[cap::kWorldChannels] = {};
    Hand hand;   // the lane keys held on its page (World.h HANDS)
    uint8_t pressed = 0;   // WorldIn::pressed, for the next tick
    uint8_t oldest = 0;   // WorldIn::oldest, kept true by whoever owns the slot
    const Hand* held() const { return hand.keys ? &hand : nullptr; }
    // hits over cap::kHitsPerChannelPerStep (or on a channel the world lacks), for the diagnostics
    uint32_t dropped = 0;
};

// Start a world on a bar line. A null desc empties the slot.
void start(Slot& s, const WorldDesc* d, uint32_t seed, const uint8_t* knobs);

// What the WORLD page draws from: a copy of the slot, taken by the main loop under an AudioHold
struct SlotView {
    const WorldDesc* desc = nullptr;   // null: an empty slot
    alignas(8) uint8_t state[cap::kWorldBytes] = {};
    uint8_t knobs[kKnobs] = {};
    uint16_t readings[cap::kReadings] = {};
    uint16_t cycle = 0;   // set by settle(), after the hold
    uint8_t mischiefFired = 0;
    // The raw clock `cycle` is worked out from: no 64-bit division while the audio is held off
    Tick now = 0, cycleStart = 0;
    uint8_t cycleBars = 0;
    bool armed = false;
    uint8_t rank[cap::kWorldChannels] = {};
    Hand hand;
    Tick ran() const { return now ? now - 1 : 0; }   // `now` is the one it runs next
};
// Copy only: called under the AudioHold. `now` is the world tick the slot runs next.
void view(const Slot& s, Tick now, SlotView& out);
// Works out `cycle` from the copied clock: call it after the hold is released.
void settle(SlotView& v);

// Takes effect on the next bar line: the snapshot is the state at that bar.
inline void setCycle(Slot& s, uint8_t bars) {
    s.cycleBars = bars;
    s.armed = false;
}

// Runs tick t: call once per tick, in order. Appends this tick's hits to out (up to cap) and returns how many. At most
// cap::kHitsPerChannelPerStep hits per channel per step pass (that bound sizes the event queue); the highest rank
// numbers are dropped first. `heard`: the followed lane's hits this tick, never this slot's own; `ago`: WorldIn's.
uint16_t ride(const Slot& s, Tick t);   // for the step starting on t; 0: as written
int tick(Slot& s, Tick t, TimedHit* out, int cap);
int tick(Slot& s, Tick t, TimedHit* out, int cap, const WorldHit* heard, uint8_t nHeard, const uint8_t* ago = nullptr);

// How far ahead of the transport a slot runs so QUANTIZE never needs a past tick
inline Tick lead(uint8_t q, Tick grid) { return q && grid >= 2 ? grid / 2 : 0; }

// a hit sounds when its rank is at most the level (0..3)
inline bool sounds(uint8_t rank, uint8_t energyLevel) { return rank <= energyLevel; }

// q 0..100 toward the nearest line of a grid of `grid` ticks: t' = t - (t - nearest) * q / 100
Tick quantize(Tick t, uint8_t q, Tick grid);

// Two hits of one channel on one tick merge into the louder. Sorts by (tick, channel); returns the new count.
int merge(TimedHit* h, int n);

}   // namespace worlds
