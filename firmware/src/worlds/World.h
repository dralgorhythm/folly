// C2: the world contract (research/architecture-contracts.md §2, drafted by S08 Fireflies, frozen by S09).
//
// A world is a small integer simulation that proposes hits on up to cap::kWorldChannels channels and
// publishes cap::kReadings readings. It is a descriptor row plus one .cpp (the kernel, float-poisoned)
// and one <World>Face.cpp (its drawing). Everything a world must NOT do lives in the host
// (worlds/WorldHost.h): CYCLE snapshots, the Energy threshold on rank, QUANTIZE, merging two hits of
// one channel on one tick, channel-to-lane taps, TEMP shadows and coupling order.
//
// Rules a world keeps (each one is a parity trap between ARM and WASM):
//  1. Integer only. The kernel file ends its includes with `#pragma GCC poison float double`.
//     Phases are unsigned and wrap by definition; no signed overflow; curves come from committed
//     tables (worlds/Q15Sine.h), never from libm.
//  2. One tick() per tick as it falls due, never a step's worth at once. Its test records the
//     host time per tick.
//  3. State is plain data, <= cap::kWorldBytes, trivially copyable, no pointers: CYCLE and TEMP
//     copy it with memcpy. Everything that decides the future is in it.
//  4. Mischief is the world's only noise term. With mischief 0 the output is a function of
//     (state, knobs, tick), so CYCLE loops exactly. Noise is drawn from rnd(seed, ...) by tick
//     (core/Random.h), never from a stream.
//  5. A world never sees samples, seconds, BPM, Project, Energy or another world's state.
//  6. draw() reads a copy the host published, never live state, and clamps every index it derives.
#pragma once
#include <stdint.h>

#include "core/Capacity.h"
#include "core/Id.h"
#include "core/Tick.h"

namespace gfx { class Canvas; }

namespace worlds {

using core::Tick;
using core::UnitId;

// Proposed for core (Tick.h / Capacity.h) at the C2 freeze; here until then.
constexpr int  kKnobs        = 4;                        // a world's own knobs (L5); CYCLE, MISCHIEF, QUANTIZE are the host's
constexpr Tick kTicksPerBeat = 4 * cap::kTicksPerStep;   // 4/4, 16 steps a bar
constexpr Tick kTicksPerBar  = 16 * cap::kTicksPerStep;

// One proposed hit (design L4). Ranks: 0 is the most essential; Energy and DENSITY cut on it.
struct WorldHit {
    uint8_t sub;       // tick inside the step, 0 .. cap::kTicksPerStep-1
    uint8_t channel;   // 0 .. channels-1
    uint8_t vel;       // 1..127
    uint8_t value;     // 0..127, the one per-hit value a LISTEN can route
    uint8_t rank;      // 0..3
};

struct WorldIn {
    Tick            tick;       // transport tick (bar-aligned: tick % (16 * kTicksPerStep) == 0 on a bar line)
    const uint8_t*  knobs;      // kKnobs values 0..127, latched at the step boundary
    uint8_t         mischief;   // 0..127, the world's ONLY noise term
    uint32_t        seed;
    const WorldHit* heard;      // the input bus: this tick's hits of one chosen lane (null if none)
    uint8_t         nHeard;
};

struct WorldOut {
    WorldHit* hits;
    uint8_t   cap, n;                       // the world appends while n < cap
    uint8_t   mischiefFired;                // set on a tick where the noise term changed the outcome
    uint16_t  readings[cap::kReadings];     // 0..65535 read as 0..1 (L6); written every tick
};

struct WorldKnob { const char* name; uint8_t def; };   // becomes ParamDef once the param registry (S04) lands
struct WorldRect { int16_t x, y, w, h; };

struct WorldDesc {
    UnitId      id;                                     // append-only, never reused
    const char* name;
    WorldKnob   knob[kKnobs];
    uint8_t     channels;                               // <= cap::kWorldChannels; 0 = readings only
    const char* channelName[cap::kWorldChannels];
    const char* readingName[cap::kReadings];            // null = flat
    uint16_t    stateBytes;                             // <= cap::kWorldBytes
    // Called by the host on a bar line (PLAY, a type change, a Ground landing). Knobs as tick() gets them.
    void (*reset)(void* st, uint32_t seed, const uint8_t* knobs);
    void (*tick )(void* st, const WorldIn&, WorldOut&);                            // audio interrupt
    void (*draw )(const void* st, gfx::Canvas&, WorldRect area, uint32_t accent);   // main loop, on a copy; may be null
};

// A preset is a name and the four knob values; the host owns CYCLE/MISCHIEF/QUANTIZE.
struct WorldPreset { const char* name; uint8_t knobs[kKnobs]; };

}   // namespace worlds
