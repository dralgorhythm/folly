#ifndef __AUDIO_MOVERS_H
#define __AUDIO_MOVERS_H

// The movers played (W100): each lane's four (app/Mover.h) turned into what they add to its targets, once a block. The knobs' own values stay as
// they are; the lane adds these on top, last.
//
//   A wave swings both ways round the knob, PLUCK pushes one way. A World swings both ways on PITCH and PAN, which have a centre, and one way
//   elsewhere; ENERGY, the beat, VEL, VALUE, the wheel and touch push one way. DEPTH's sign turns it round. Two movers on one target add up.
//   A change of source, target, RATE, START or FOLLOW glides: the old value lets go over kGlideSec while the new one takes hold, so a click of
//   a knob is never a click in the sound. DEPTH follows the hand through a short one-pole.
//   A target the engine reads at the hit (engines::kSmooth missing) takes its value at the hit, whatever the source.
//
// EACH NOTE and ONCE run here from the lane's newest hit. Header-only, no allocation, no library call.
#include <stdint.h>

#include "app/ListenFrom.h"
#include "app/Mover.h"
#include "audio/MoverWave.h"
#include "core/capacity/Movers.h"
#include "engines/Engine.h"

namespace audio {

// What a lane's movers add up to in a block.
struct MoverSum {
    float point[cap::kListenPoints];   // the engine's points, -1..1 (engines::ModIn::listen)
    float lane[app::kLaneTargets];     // PITCH in octaves (engines::ModIn::bend); the others -1..1 of the knob's whole way
};

class MoverHost {
   public:
    static constexpr float kGlideSec = 0.3f;    // the design's, seen and heard alike
    static constexpr float kFollow = 0.125f;    // SMOOTH's one-pole step a block, as LISTEN's: readings move once a tick, a staircase without it

    // What a block can read, the same for every lane.
    struct Block {
        uint16_t world[cap::kWorldSlots][cap::kReadings];
        uint16_t zero[cap::kReadings];
        bool bar;                 // a bar line fell since the last block
        core::Tick tick;          // the song's place, and the part of a tick after it
        float part;
        uint32_t sample;          // the sample clock, for a RATE in Hz
        float invRate, seconds;   // 1 / the sample rate; the block's length
        float ticksPerSecond;
    };
    // What a mover shows (the MOD page): its output now, after DEPTH, and its wave's place in the cycle.
    struct View { float out; float phase; };

    void reset() { for (Lane& L : lanes_) L = Lane(); }

    void hit(int lane, uint8_t vel, uint8_t value) {
        if (lane < 0 || lane >= cap::kLanes) return;
        Lane& L = lanes_[lane];
        L.vel = vel;
        L.value = value;
        L.hit = true;
        ++L.hits;
    }
    void wheel(int lane, float v) { lanes_[lane].wheel = v; }
    void touch(int lane, float v) { lanes_[lane].touch = v; }

    // Nothing set and nothing still letting go: block() would only write zeros.
    bool quiet(int lane, const app::Mover* m) const {
        const Lane& L = lanes_[lane];
        for (int i = 0; i < cap::kMovers; ++i)
            if (live(m[i]) || L.run[i].on) return false;
        return true;
    }
    void skip(int lane) { lanes_[lane].hit = false; }   // a quiet lane's hit, used up without a block() call

    // `d`: the lane's engine (null: silent, or a sampler: no points of its own). `bends`: PITCH reaches it. `seed`: the song's dice.
    void block(int lane, const app::Mover* movers, const engines::EngineDesc* d, bool bends, const Block& b, uint32_t seed, MoverSum& out) {
        Lane& L = lanes_[lane];
        out = MoverSum{};
        for (int i = 0; i < cap::kMovers; ++i) {
            Run& R = L.run[i];
            const app::Mover& m = movers[i];
            const bool on = live(m) && allowed(m.target, d, bends);
            if (!on && !R.on) continue;
            one(L, R, m, on, d, b, seed ^ (uint32_t)(lane * cap::kMovers + i + 1) * 0x85EBCA6Bu, out);
        }
        L.hit = false;
        for (float& v : out.point) v = lean::fclamp(v, -1.0f, 1.0f);
        for (float& v : out.lane) v = lean::fclamp(v, -1.0f, 1.0f);
    }

    View view(int lane, int i) const { const Run& R = lanes_[lane].run[i]; return {R.out, R.phase}; }

    // DEPTH on PITCH: the square of the knob, an octave at its end, so a vibrato's few cents have room on the knob.
    static float reach(uint8_t target, float depth) { return target == app::MTGT_PITCH ? depth * fabsf(depth) : depth; }

    static WaveSet waveOf(const app::Mover& m) {
        WaveSet s;
        s.wave = (Wave)(m.source - app::MSRC_WAVE);
        s.start = m.start < kWaveStarts ? (WaveStart)m.start : WaveStart::WithSong;
        s.oneWay = s.wave == Wave::Pluck;
        s.cycleTicks = m.rate > 0 ? (uint32_t)m.rate : 0u;
        s.hz = m.rate < 0 ? (float)-m.rate * 0.01f : 1.0f;
        const float k = lean::fclamp((float)m.skew * 0.001f, -1.0f, 1.0f);
        s.skew = s.wave == Wave::Random ? (k > 0.0f ? k : 0.0f) : 0.5f + 0.5f * k;
        s.phase = m.phase < 1000 ? (float)m.phase * 0.001f : 0.0f;   // count-ok: thousandths
        s.fadeSec = (float)m.fade * 0.001f;
        return s;
    }

   private:
    struct Run {
        WaveRun wave;
        float depth = 0.0f;               // as the ear has it, following the knob
        float held = 0.0f;                // a reading's glide, or what a hit or a bar line took
        float out = 0.0f, phase = 0.0f;
        float was = 0.0f, go = 0.0f;      // the glide: the value that lets go, and how much of it is left, 1..0
        float in = 1.0f;                  // and how far what came has taken hold
        uint32_t key = 0;                 // what it plays: a change is a click, and glides
        int16_t rate = 0;
        uint8_t to = 0, wasTo = 0;
        bool on = false, fresh = true;
    };
    struct Lane {
        Run run[cap::kMovers];
        float wheel = 0.0f, touch = 0.0f;
        uint32_t hits = 0;
        uint8_t vel = 0, value = 0;
        bool hit = false;
    };

    static float ease(float x) { return x * x * (3.0f - 2.0f * x); }
    static bool live(const app::Mover& m) { return m.source != app::MSRC_OFF && m.depth != 0; }
    static bool allowed(uint8_t target, const engines::EngineDesc* d, bool bends) {
        if (target < cap::kListenPoints) return d && d->listen[target].name && d->listen[target].modes;
        if (target == app::MTGT_PITCH) return bends;
        return target > app::MTGT_PITCH && target < app::kMoverTargetsEnd;
    }
    static void add(MoverSum& out, uint8_t target, float v) {
        if (target < cap::kListenPoints) out.point[target] += v;
        else out.lane[target - app::MTGT_PITCH] += v;
    }

    static float reading(const Lane& L, const Block& b, uint8_t source) {
        constexpr float k16 = 1.0f / 65535.0f, k7 = 1.0f / 127.0f;
        if (source >= app::MSRC_WORLD && source < app::MSRC_ZERO) {
            const int at = source - app::MSRC_WORLD, slot = at / app::kReadingsRoom, index = at % app::kReadingsRoom;
            return slot < cap::kWorldSlots && index < cap::kReadings ? (float)b.world[slot][index] * k16 : 0.0f;
        }
        if (source >= app::MSRC_ZERO && source < app::MSRC_ZERO + cap::kReadings) return (float)b.zero[source - app::MSRC_ZERO] * k16;
        switch (source) {
            case app::MSRC_VEL: return (float)L.vel * k7;
            case app::MSRC_VALUE: return (float)L.value * k7;
            case app::MSRC_WHEEL: return L.wheel;
            case app::MSRC_TOUCH: return L.touch;
            default: return 0.0f;   // an id a newer build wrote: still, and kept in the file
        }
    }

    // A click of a knob: the glide begins.
    static void letGo(Run& R, const app::Mover& m) {
        // the value under way lets go from where it is, and what comes takes hold from nothing. While an older target still lets go (TO turned
        // past several), the larger of the two keeps the glide
        if (R.go <= 0.0f || R.wasTo == R.to || fabsf(R.out) >= fabsf(R.was) * ease(R.go)) {
            R.was = R.out;
            R.wasTo = R.to;
            R.go = R.out != 0.0f ? 1.0f : 0.0f;
        }
        R.in = R.on ? 0.0f : 1.0f;   // a mover that was at rest has only its DEPTH to climb
        if (!R.on) R.depth = (float)m.depth * 0.001f;
        R.fresh = true;
        R.to = m.target;
    }

    void one(Lane& L, Run& R, const app::Mover& m, bool on, const engines::EngineDesc* d, const Block& b, uint32_t seed, MoverSum& out) {
        const uint32_t key = on ? (uint32_t)m.source | (uint32_t)m.target << 8 | (uint32_t)m.start << 16 | (uint32_t)m.follow << 24 : 0u;
        if (key != R.key || (on && m.rate != R.rate)) {
            letGo(R, m);
            R.key = key;
            R.rate = m.rate;
        }
        float mine = 0.0f;
        if (on) {
            const uint8_t modes = m.target < cap::kListenPoints ? d->listen[m.target].modes : (uint8_t)(engines::kSmooth | engines::kPerHit | engines::kPerBar);
            const bool smooth = (modes & engines::kSmooth) != 0;
            float v;
            if (app::isWave(m.source)) {
                const WaveSet s = waveOf(m);
                WavePlace at;
                if (s.start == WaveStart::EachNote || s.start == WaveStart::Once) {
                    if (L.hit || R.fresh) R.wave.begin(s, L.hits);
                    else R.wave.advance(s, b.seconds, b.ticksPerSecond);
                    at = R.wave.place();
                    v = waveAt(s, at, seed) * R.wave.up;
                } else {
                    at = songPlace(s, b.tick, b.part, b.sample, b.invRate);
                    v = waveAt(s, at, seed);
                }
                R.phase = at.p;
                if (s.start == WaveStart::Hold || !smooth) {
                    if (L.hit || R.fresh) R.held = v;
                    v = R.held;
                }
            } else {
                float to = reading(L, b, m.source);
                if (m.source >= app::MSRC_WORLD && m.source < app::MSRC_ZERO && app::hasCentre(m.target)) to = 2.0f * to - 1.0f;
                const int follow = app::moverFollow(m.follow, modes);
                if (R.fresh) R.held = to;
                else if (follow == app::MFOL_PER_HIT ? L.hit : follow == app::MFOL_PER_BAR ? b.bar : false) R.held = to;
                else if (follow == app::MFOL_SMOOTH) R.held += (to - R.held) * kFollow;
                R.phase = 0.0f;
                v = R.held;
            }
            const float goal = (float)m.depth * 0.001f;
            R.depth += (goal - R.depth) * kFollow;
            if (fabsf(goal - R.depth) < 1e-4f) R.depth = goal;
            mine = v * reach(m.target, R.depth);
            R.fresh = false;
        }
        const float step = b.seconds * (1.0f / kGlideSec);
        if (R.in < 1.0f) { mine *= ease(R.in); R.in = R.in + step < 1.0f ? R.in + step : 1.0f; }
        R.out = mine;
        if (mine != 0.0f) add(out, m.target, mine);
        if (R.go > 0.0f) {
            const float left = R.was * ease(R.go);
            add(out, R.wasTo, left);
            if (R.wasTo == R.to) R.out += left;
            R.go = R.go > step ? R.go - step : 0.0f;
        }
        R.on = on || R.go > 0.0f;
    }

    Lane lanes_[cap::kLanes];
};

}  // namespace audio

#endif
