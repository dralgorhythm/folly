#pragma once
// One source moving one target of its lane by a DEPTH. audio/Movers.h plays them on top of the knobs, never written
// into them. Stored in songs, kits and presets: every number here is append-only.
#include <stdint.h>

#include "audio/Waves.h"
#include "core/Capacity.h"
#include "core/Tick.h"
#include "core/capacity/LaneFx.h"
#include "core/capacity/Movers.h"

namespace app {

enum MoverSource : uint8_t {
    MSRC_OFF = 0,
    MSRC_WAVE = 1,   // + audio::Wave: 1 SINE .. 7 WANDER; room up to 31
    MSRC_WORLD = 32,   // + slot * 8 + reading
    MSRC_ZERO = 96,   // + reading: the bar, the beat, ENERGY
    MSRC_VEL = 104,   // the lane's last hit
    MSRC_VALUE = 105,
    MSRC_WHEEL = 106,
    MSRC_TOUCH = 107,   // MIDI's pressure
    MSRC_LANE = 108,   // + a lane: its hits, falling away over RATE
    MSRC_LOUD = 128,   // + a lane: how loud it sounds, before its fader and PUMP; falls over RATE too
};
constexpr int kReadingsRoom = 8;   // ids kept for one slot's readings
static_assert(audio::kWaves <= MSRC_WORLD - MSRC_WAVE, "the waves have run into the Worlds' ids");
static_assert(cap::kReadings <= kReadingsRoom && cap::kWorldSlots * kReadingsRoom <= MSRC_ZERO - MSRC_WORLD,
              "a slot's readings have run into the next ids");
static_assert(MSRC_LANE + cap::kLanes <= MSRC_LOUD && MSRC_LOUD + cap::kLanes <= 160, "ids from 160 up are free");
// or -1
constexpr int hitLane(uint8_t source) {
    return source >= MSRC_LANE && source < MSRC_LANE + cap::kLanes ? source - MSRC_LANE : -1;
}
constexpr int loudLane(uint8_t source) {
    return source >= MSRC_LOUD && source < MSRC_LOUD + cap::kLanes ? source - MSRC_LOUD : -1;
}
constexpr int fromLane(uint8_t source) { return source >= MSRC_LOUD ? loudLane(source) : hitLane(source); }
constexpr float kFallOct = 4.0f;   // halvings over RATE: FILTER and PITCH hear the share left, not dB
constexpr uint8_t moverWave(audio::Wave w) { return (uint8_t)(MSRC_WAVE + (int)w); }
constexpr bool isWave(uint8_t source) { return source >= MSRC_WAVE && source < MSRC_WAVE + audio::kWaves; }

enum MoverTarget : uint8_t {
    MTGT_POINT = 0,   // to cap::kListenPoints - 1: the engine's own points
    MTGT_PITCH = 64,
    MTGT_FILTER = 65,
    MTGT_LEVEL = 66,
    MTGT_PAN = 67,
    MTGT_SEND_A = 68,
    MTGT_SEND_B = 69,
    MTGT_LOW = 70,
    MTGT_MID = 71,
    MTGT_HIGH = 72,
    MTGT_COMP = 73,
    MTGT_PUMP = 74,
    MTGT_LOW_CUT = 75,
    MTGT_TILT = 76,
    MTGT_WIDTH = 77,
    MTGT_RESO = 78,
    kMoverTargetsEnd
};
constexpr int kLaneTargets = kMoverTargetsEnd - MTGT_PITCH;
// From 96 the lane's own effects by record, so a mover follows its effect: its WET, then its points
// (fx::lane::EffectDesc::points).
constexpr uint8_t MTGT_SLOT = 96;
constexpr int kSlotRoom = 8, kSlotReach = 1 + cap::kFxPoints, kSlotTargets = cap::kLaneFx * kSlotRoom;
static_assert(kMoverTargetsEnd <= MTGT_SLOT && kSlotReach <= kSlotRoom && kSlotTargets <= 32,
              "MoverSum::slots has a bit for each");
constexpr uint8_t slotTarget(int record, int k) { return (uint8_t)(MTGT_SLOT + record * kSlotRoom + k); }
constexpr bool isSlotTarget(uint8_t t) {
    return t >= MTGT_SLOT && t < MTGT_SLOT + kSlotTargets && (t - MTGT_SLOT) % kSlotRoom < kSlotReach;
}
constexpr int slotRecord(uint8_t t) { return (t - MTGT_SLOT) / kSlotRoom; }
constexpr int slotPoint(uint8_t t) { return (t - MTGT_SLOT) % kSlotRoom; }   // 0: its WET
// From 160 the whole mix's: only Project::mixMovers reach these.
enum MixTarget : uint8_t {
    MIX_FILTER = 160,
    MIX_RESO,
    MIX_WIDTH,
    MIX_LOW,
    MIX_MID,
    MIX_HIGH,
    MIX_INTO,
    MIX_PUMP,
    kMixTargetsEnd
};
static_assert(MTGT_SLOT + kSlotTargets <= MIX_FILTER, "a lane's targets end before the mix's begin");
constexpr int kMixTargets = kMixTargetsEnd - MIX_FILTER, kMixLane = cap::kLanes;
constexpr bool isMixTarget(uint8_t t) { return t >= MIX_FILTER && t < kMixTargetsEnd; }
// a World swings both ways round it
constexpr bool hasCentre(uint8_t target) {
    return target == MTGT_PITCH || target == MTGT_PAN || (target >= MTGT_LOW && target <= MTGT_HIGH) ||
        target == MTGT_TILT || target == MTGT_WIDTH || target == MIX_FILTER ||
        (target >= MIX_WIDTH && target <= MIX_HIGH);
}

// engines::ListenMode is 1 << this
enum MoverFollow : uint8_t { MFOL_SMOOTH = 0, MFOL_PER_HIT = 1, MFOL_PER_BAR = 2, kMoverFollows };

struct Mover {
    uint8_t source;
    uint8_t target;   // or a MixTarget
    uint8_t start;
    uint8_t follow;
    int16_t depth;   // -1000..1000; 0 is off
    // > 0: a cycle in ticks; < 0: hundredths of a Hz; from a lane: ticks to fall away
    int16_t rate;
    int16_t skew;   // -1000..1000, 0 plain
    uint16_t phase;   // thousandths of a cycle
    uint16_t fade;   // ms: a wave's rise at a note, or a reading's GLIDE
};
struct MoverNow {
    float out = 0.0f, phase = 0.0f;
};   // out: after its DEPTH; phase: its place in the cycle
static_assert(sizeof(Mover) == 14, "a mover's size is in every song: say so in docs/LEDGER.md");
// 8 bars, a 32nd, 40 Hz
constexpr int kMoverDepth = 1000, kSlowestTicks = 8 * core::kTicksPerBar, kFastestTicks = cap::kTicksPerStep / 2,
              kMostCentiHz = 4000;
static_assert(kSlowestTicks <= INT16_MAX && kMostCentiHz <= INT16_MAX, "Mover::rate holds both");
constexpr uint16_t kMoverPhase = 1000, kMoverFade = 10000;   // thousandths of a cycle; ms

constexpr uint8_t moverWorld(int slot, int reading) { return (uint8_t)(MSRC_WORLD + slot * kReadingsRoom + reading); }
constexpr int moverSlot(uint8_t source) {
    return source >= MSRC_WORLD && source < MSRC_ZERO ? (source - MSRC_WORLD) / kReadingsRoom : -1;
}
inline bool moved(const Mover* m, int n, uint8_t target) {
    for (int i = 0; i < n; ++i)
        if (m[i].source != MSRC_OFF && m[i].depth && m[i].target == target) return true;
    return false;
}
// Lanes whose loudness they follow, a bit each.
inline uint32_t loudLanes(const Mover m[cap::kMovers]) {
    uint32_t bits = 0;
    for (int i = 0; i < cap::kMovers; ++i)
        if (m[i].source >= MSRC_LOUD && m[i].depth && loudLane(m[i].source) >= 0) bits |= 1u << loudLane(m[i].source);
    return bits;
}
// Records whose WET a lane's movers can open, a bit each: they may run though the knob is at 0.
inline uint8_t opensSlots(const Mover* m) {
    uint8_t bits = 0;
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (moved(m, cap::kMovers, slotTarget(k, 0))) bits |= (uint8_t)(1u << k);
    return bits;
}
// Another effect in a record: movers on the old one's values go.
inline void clearSlotMovers(Mover* m, int record) {
    for (int i = 0; i < cap::kMovers; ++i)
        if (isSlotTarget(m[i].target) && slotRecord(m[i].target) == record) m[i] = Mover{};
}
// A wave, or what a hand does, is part of the sound itself. Readings and other lanes are the song's, effects the
// lane's: a preset has no mover on either.
constexpr bool ofSound(const Mover& m) {
    return m.source != MSRC_OFF && !isSlotTarget(m.target) &&
        (m.source < MSRC_WORLD || (m.source >= MSRC_VEL && m.source < MSRC_LANE));
}
// Another sound comes to a lane: `own` replace the old sound's movers. The song's stay; with no slot left the last of
// `own` are dropped.
inline void bringMovers(Mover lane[cap::kMovers], const Mover own[cap::kMovers]) {
    for (int i = 0; i < cap::kMovers; ++i)
        if (ofSound(lane[i])) lane[i] = Mover{};
    for (int i = 0, k = 0; i < cap::kMovers; ++i) {
        if (!ofSound(own[i])) continue;
        while (k < cap::kMovers && lane[k].source != MSRC_OFF) ++k;
        if (k < cap::kMovers) lane[k] = own[i];
    }
}
// The mix has no hit and no keyboard of its own.
constexpr bool ofMix(uint8_t source) { return source < MSRC_VEL || source >= MSRC_LANE; }
// From a file. What this build lacks stays as it is: it moves nothing.
inline void sanitize(Mover& m) {
    const auto to = [](int16_t& v, int lo, int hi) { v = (int16_t)(v < lo ? lo : v > hi ? hi : v); };
    to(m.depth, -kMoverDepth, kMoverDepth);
    to(m.rate, -kMostCentiHz, kSlowestTicks);
    to(m.skew, -1000, 1000);
    if (m.phase >= kMoverPhase) m.phase = 0;
    if (m.fade > kMoverFade) m.fade = kMoverFade;
}
constexpr Mover moverOn(uint8_t source, uint8_t target, int depth, MoverFollow follow = MFOL_SMOOTH) {
    return {source, target, 0, follow, (int16_t)depth, 0, 0, 0, 0};
}

}   // namespace app
