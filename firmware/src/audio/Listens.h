#ifndef __AUDIO_LISTENS_H
#define __AUDIO_LISTENS_H

// LISTEN, the host's half (design §4 and L8; contract C3 rule 4; U05 #160): each lane's four columns (app::Listen in the sound) turned into the
// engine's ModIn::listen[] once a block. A column is DEPTH x its source, read as 0..1 (unipolar; DEPTH is bipolar, so a negative DEPTH turns the
// point down as the source rises): listen[i] = depth / 1000 * source, in -1..1. The engine says what -1..1 means at its point (Drum PITCH: +-1
// octave) and which sample modes the point allows (a modal body's structure is too dear to move smoothly, so it leaves Smooth out).
//
// Sources (app::ListenSource): one of the two world slots' three readings, world zero's three (bar position, beat pulse, Energy), the lane's latest
// hit velocity or hit value. Readings are 0..65535 (L6), velocity and value 1..127 / 0..127.
// Modes, per column (app::ListenModeIx), as the host holds the value between reads (so the engine's code is the same for all three):
//   SMOOTH   follows the source every block, through a short one-pole glide (readings move once a world tick, so the raw value is a staircase)
//   PER HIT  takes the source when the lane is hit and holds it; DEPTH still moves at once (DEPTH is the played knob)
//   PER BAR  takes the source on each bar line and holds it
// A mode the engine's point does not allow plays as PER HIT if allowed, else the point's first allowed mode. A point the engine does not have
// (name nullptr), a column set to OFF and DEPTH 0 all give 0. A column takes its first value the first block it is live, so turning one on does
// not wait a bar.
//
// Header-only: it inlines into the Instrument's interrupt code (ITCM) and needs no build-list change on any target. No state outside the
// object, no allocation, no floats in the readings path until the last multiply.
#include <stdint.h>

#include "app/Model.h"
#include "core/Capacity.h"
#include "engines/Engine.h"

namespace audio {

// The mode a column plays with on a point that allows `allowed` (engines::ListenMode bits). 0 allowed bits: the column is off (-1).
inline int listenMode(int chosen, uint8_t allowed) {
    if (!allowed) return -1;
    if (chosen >= 0 && chosen < app::kListenModes && (allowed & (1u << chosen))) return chosen;
    if (allowed & engines::kPerHit) return app::LM_PER_HIT;
    for (int m = 0; m < app::kListenModes; ++m)
        if (allowed & (1u << m)) return m;
    return -1;
}

// A column is live when it has a source, a DEPTH and a point to drive.
inline bool listenLive(const app::Listen& c, const engines::ListenPoint& p) { return c.source != app::LSRC_OFF && c.depth != 0 && p.name && p.modes; }

class ListenHost {
   public:
    static constexpr int kLanes = cap::kLanes;
    static constexpr int kPoints = cap::kListenPoints;
    static constexpr float kGlide = 0.125f;   // SMOOTH's one-pole step per block: about 8 blocks (5 ms at 32 samples, 48 kHz) to 63%

    // What a block can read. The instrument fills it lazily (only when a lane has a live column): world slot readings as latched at the last
    // world tick, world zero's at the block's start, and whether a bar line fell since the last block.
    struct Reads {
        uint16_t world[cap::kWorldSlots][cap::kReadings];
        uint16_t zero[cap::kReadings];
        bool bar;
    };

    void reset() { *this = ListenHost(); }
    // The lane was hit in this block (a step, a world, a key): what PER HIT columns take, and what VEL and VALUE read from now on.
    void hit(int lane, uint8_t vel, uint8_t value) {
        if (lane < 0 || lane >= kLanes) return;
        Lane& L = lanes_[lane];
        L.vel = vel;
        L.value = value;
        L.hit = true;
    }
    // True when any column of `cols` is live on `d` (the instrument reads the sources only then).
    static bool anyLive(const app::Listen* cols, const engines::EngineDesc* d) {
        if (!d) return false;
        for (int i = 0; i < kPoints; ++i)
            if (listenLive(cols[i], d->listen[i])) return true;
        return false;
    }

    // The lane's ModIn::listen[] for this block, written to `out`. Returns true when any of the four moved since the last call (the caller hands
    // the ModIn to the lane only then). `d`: the lane's engine row (nullptr: silent, every point 0). `r`: may be nullptr when no column is live.
    bool block(int lane, const app::Listen* cols, const engines::EngineDesc* d, const Reads* r, float* out) {
        Lane& L = lanes_[lane];
        bool moved = false;
        for (int i = 0; i < kPoints; ++i) {
            Col& C = L.col[i];
            float v = 0.0f;
            const app::Listen& c = cols[i];
            if (d && r && listenLive(c, d->listen[i])) {
                const int mode = listenMode(c.mode, d->listen[i].modes);
                const uint32_t key = (uint32_t)c.source | (uint32_t)c.slot << 8 | (uint32_t)c.index << 16 | (uint32_t)mode << 24;
                const bool fresh = !C.live || C.key != key;   // just turned on, or a new source or mode: take a value now
                const float src = read(c, L, *r);
                if (mode == app::LM_SMOOTH) C.held = fresh ? src : C.held + (src - C.held) * kGlide;
                else if (fresh || (mode == app::LM_PER_HIT && L.hit) || (mode == app::LM_PER_BAR && r->bar)) C.held = src;
                C.live = true;
                C.key = key;
                v = (float)c.depth * (1.0f / 1000.0f) * C.held;
                v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
            } else {
                C.live = false;
            }
            if (v != L.out[i]) { L.out[i] = v; moved = true; }
            out[i] = v;
        }
        L.hit = false;
        return moved;
    }
    // A lane with no live column and nothing left to zero: block() would only write zeros (the instrument skips it).
    bool quiet(int lane) const {
        const Lane& L = lanes_[lane];
        for (int i = 0; i < kPoints; ++i)
            if (L.out[i] != 0.0f || L.col[i].live) return false;
        return true;
    }
    void clearHit(int lane) { lanes_[lane].hit = false; }   // a quiet lane's hit, consumed without a block() call
    float out(int lane, int i) const { return lanes_[lane].out[i]; }

   private:
    struct Col { float held = 0.0f; uint32_t key = 0; bool live = false; };
    struct Lane {
        Col col[kPoints];
        float out[kPoints] = {};
        uint8_t vel = 0, value = 0;
        bool hit = false;
    };
    static float read(const app::Listen& c, const Lane& L, const Reads& r) {
        constexpr float k16 = 1.0f / 65535.0f, k7 = 1.0f / 127.0f;
        switch (c.source) {
            case app::LSRC_WORLD: return (float)r.world[c.slot < cap::kWorldSlots ? c.slot : 0][c.index < cap::kReadings ? c.index : 0] * k16;
            case app::LSRC_ZERO: return (float)r.zero[c.index < cap::kReadings ? c.index : 0] * k16;
            case app::LSRC_VEL: return (float)L.vel * k7;
            case app::LSRC_VALUE: return (float)L.value * k7;
            default: return 0.0f;
        }
    }
    Lane lanes_[kLanes];
};

}  // namespace audio

#endif
