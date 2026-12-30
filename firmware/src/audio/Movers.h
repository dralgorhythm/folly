#ifndef __AUDIO_MOVERS_H
#define __AUDIO_MOVERS_H

// Each lane's four movers (app/Mover.h) turned into what they add to its targets, once a block: the knobs' own values
// stay.
// Waves swing both ways round the knob, PLUCK one way; a World both ways on PITCH and PAN, one way elsewhere; every
// other source one way. DEPTH's sign turns it round. A change of source, target, RATE, START or FOLLOW glides over
// kGlideSec. A lane's hit or its loudness counts at once and falls over RATE; it lifts the level, never drops it.
// A target the engine reads at the hit (no engines::kSmooth) takes its value then. An older note still sounding keeps
// its own on the engine's points and PITCH (note(), audio/NoteMove.h); the other targets follow the newest hit.
// Header-only, no allocation, no library call.
#include <math.h>
#include <stdint.h>

#include "app/ListenFrom.h"
#include "app/Mover.h"
#include "audio/MoverWave.h"
#include "audio/NoteMove.h"
#include "core/capacity/Movers.h"
#include "engines/Engine.h"

namespace audio {

struct MoverSum {
    float point[cap::kListenPoints];   // -1..1 (engines::ModIn::listen)
    float lane[app::kLaneTargets];   // PITCH in octaves (engines::ModIn::bend); the others -1..1 of the knob's way
    uint32_t touched;   // bits set in point[], then lane[]; the others are 0
    static_assert(cap::kListenPoints + app::kLaneTargets <= 32);
    uint32_t slots;   // a bit for each slot[] written (target - MTGT_SLOT); the others aren't. -1..1
    float slot[app::kSlotTargets];

    // What a sounding note may have of its own (MoverHost::note): a wave run from the note; a value taken; VEL or
    // VALUE, gliding
    enum class Own : uint8_t { No, Run, Held, Glide };
    struct Each {
        const app::Mover* mover;
        uint32_t seed;
        float gain, mine, follow;
        Own own;
        uint8_t target;
        bool vel, fresh;
    };
    Each each[cap::kMovers];
    float whole[NoteMove::kTargets];   // point[] and PITCH, unclamped
    float close;   // how far an older note goes towards its own this block; 1 but in a glide
    bool notes;
};

// 0..1. Every other sample is enough.
inline float loudnessOf(const float* l, const float* r, int n) {
    float at = 0.0f;
    for (int i = 0; i < n; i += 2) {
        const float a = fabsf(l[i]), b = fabsf(r[i]);   // NaN is never more
        if (a > at) at = a;
        if (b > at) at = b;
    }
    constexpr float kFull = 2.0f;   // the loudest lanes of the Starters peak at 2 to 3
    return at < kFull ? sqrtf(at * (1.0f / kFull)) : 1.0f;   // the root: a voice's quiet end counts too
}

class MoverHost {
   public:
    static constexpr float kGlideSec = 0.3f;
    // SMOOTH's step a block: readings move once a tick
    static constexpr float kFollow = 0.125f;

    struct Block {
        uint16_t world[cap::kWorldSlots][cap::kReadings];
        uint16_t zero[cap::kReadings];
        bool bar;
        core::Tick tick;   // the song's place; `part` of a tick after it
        float part;
        uint32_t sample;
        float invRate, seconds;   // seconds: the block's length
        float ticksPerSecond;
    };

    void reset() {
        for (Lane& L : lanes_) L = Lane();
        forget();
    }

    // Call for every struck lane, sounding here or not (a stem leaves lanes out), before the block's movers run;
    // heard() after them all.
    void struck(int lane, uint8_t vel) {
        if (lane >= 0 && lane < cap::kLanes && vel > struck_[lane]) struck_[lane] = vel;
    }
    void heard() {
        for (uint8_t& v : struck_) v = 0;
    }

    // How loud a lane sounded in the last block, 0..1. Kept until the next call.
    void loud(int lane, float v) { loud_[lane] = (uint16_t)(v * 65535.0f); }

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

    static bool anyLive(const app::Mover* m) {
        for (int i = 0; i < cap::kMovers; ++i)
            if (live(m[i])) return true;
        return false;
    }
    bool quiet(int lane, const app::Mover* m) const {
        const Lane& L = lanes_[lane];
        for (int i = 0; i < cap::kMovers; ++i)
            if (live(m[i]) || L.run[i].on) return false;
        return true;
    }
    void skip(int lane) { lanes_[lane].hit = false; }   // uses up a quiet lane's hit without block()

    // `points`: engines/Points.h (null: none). `bends`: PITCH reaches it. `seed`: the song's dice.
    void block(int lane, const app::Mover* movers, const engines::ListenPoint* points, bool bends, const Block& b,
               uint32_t seed, MoverSum& out) {
        Lane& L = lanes_[lane];
        // each[]'s other fields stay uncleared (200 bytes a lane): written where used
        for (float& v : out.point) v = 0.0f;
        for (float& v : out.lane) v = 0.0f;
        for (MoverSum::Each& e : out.each) e.own = MoverSum::Own::No;
        out.close = 1.0f;
        out.notes = false;
        out.touched = out.slots = 0;
        for (int i = 0; i < cap::kMovers; ++i) {
            Run& R = L.run[i];
            const app::Mover& m = movers[i];
            const bool on = live(m) && allowed(m.target, points, bends);
            if (!on && !R.on) continue;
            one(L, R, m, on, points, b, seed ^ (uint32_t)(lane * cap::kMovers + i + 1) * 0x85EBCA6Bu, out, out.each[i]);
        }
        L.hit = false;
        for (int t = 0; t < cap::kListenPoints; ++t) out.whole[t] = out.point[t];
        out.whole[NoteMove::kBend] = out.lane[0];
        for (uint32_t m = out.touched; m; m &= m - 1) {
            const int t = __builtin_ctz(m);
            float& v = t < cap::kListenPoints ? out.point[t] : out.lane[t - cap::kListenPoints];
            v = lean::fclamp(v, -1.0f, 1.0f);
        }
        for (uint32_t m = out.slots; m; m &= m - 1) {
            float& v = out.slot[__builtin_ctz(m)];
            v = lean::fclamp(v, -1.0f, 1.0f);
        }
    }

    // The mix's four, added up for each MixTarget, -1..1. `reach`: a bit for each target there is something to move of
    void mix(const app::Mover* movers, uint32_t reach, Block& b, uint32_t seed, float out[app::kMixTargets]) {
        static_assert(app::kMixTargets <= app::kLaneTargets, "they add up where a lane's do");
        if (waits_) {
            b.seconds += waited_;
            b.bar |= waitedBar_;
            for (int l = 0; l < cap::kLanes; ++l) struck(l, waitedHits_[l]);
            forget();
        }
        MoverSum sum;
        for (float& v : sum.lane) v = 0.0f;
        sum.close = 1.0f;
        sum.touched = 0;
        sum.slots = 0;
        Lane& L = lanes_[app::kMixLane];
        for (int i = 0; i < cap::kMovers; ++i) {
            const app::Mover& m = movers[i];
            const bool on = live(m) && app::isMixTarget(m.target) && (reach >> (m.target - app::MIX_FILTER) & 1) &&
                app::ofMix(m.source);
            if (on || L.run[i].on)
                one(L, L.run[i], m, on, nullptr, b,
                    seed ^ (uint32_t)(app::kMixLane * cap::kMovers + i + 1) * 0x85EBCA6Bu, sum, sum.each[i]);
        }
        for (int t = 0; t < app::kMixTargets; ++t) out[t] = lean::fclamp(sum.lane[t], -1.0f, 1.0f);
    }

    bool waits() const { return waits_ > 0; }
    // The mix's movers skip this block; mix() makes it up. False after kMostWaits in a row: call mix().
    bool wait(const Block& b) {
        if (waits_ == kMostWaits) return false;
        ++waits_;
        waited_ += b.seconds;
        waitedBar_ |= b.bar;
        for (int l = 0; l < cap::kLanes; ++l)
            if (struck_[l] > waitedHits_[l]) waitedHits_[l] = struck_[l];
        return true;
    }

    app::MoverNow view(int lane, int i) const {
        const Run& R = lanes_[lane].run[i];
        return {R.out, R.phase};
    }

    void begin(int lane, NoteMove& n) const {
        const Lane& L = lanes_[lane];
        for (int i = 0; i < cap::kMovers; ++i) take(n, i, L.run[i]);
        n.age = 0.0f;
        n.vel = L.vel;
        n.value = L.value;
        for (int16_t& a : n.apart) a = 0;
    }

    // Call after block(). False when the note adds nothing to the lane's.
    bool note(int lane, NoteMove& n, const MoverSum& sum, const Block& b) const {
        const Lane& L = lanes_[lane];
        float own[NoteMove::kTargets];
        for (int t = 0; t < NoteMove::kTargets; ++t) own[t] = sum.whole[t];
        n.age += b.seconds;
        for (int i = 0; i < cap::kMovers; ++i) {
            const MoverSum::Each& e = sum.each[i];
            if (e.own == MoverSum::Own::No) continue;
            const bool run = e.own == MoverSum::Own::Run;
            const WaveSet s = run ? waveOf(*e.mover) : WaveSet();
            if (e.fresh) take(n, i, L.run[i]);
            else if (run) {
                WaveRun w;
                w.at = n.at[i];
                w.cycle = n.cycle[i];
                w.up = 1.0f;
                w.done = s.start == WaveStart::Once && w.at >= WaveRun::lastPlace();
                w.advance(s, b.seconds, b.ticksPerSecond);
                n.at[i] = w.at;
                n.cycle[i] = (uint16_t)w.cycle;
            } else if (e.own == MoverSum::Own::Glide) {
                n.at[i] += ((float)(e.vel ? n.vel : n.value) * (1.0f / 127.0f) - n.at[i]) * e.follow;
            }
            float v = n.at[i];
            if (run) {
                v = waveAt(s, {n.at[i], n.cycle[i]}, e.seed);
                if (n.age < s.fadeSec) v *= n.age / s.fadeSec;
            }
            own[e.target < cap::kListenPoints ? (int)e.target : NoteMove::kBend] += v * e.gain - e.mine;
        }
        bool apart = false;
        for (int t = 0; t < NoteMove::kTargets; ++t) {
            const float want =
                (lean::fclamp(own[t], -1.0f, 1.0f) - lean::fclamp(sum.whole[t], -1.0f, 1.0f)) * NoteMove::kOne;
            const float was = (float)n.apart[t], to = was + (want - was) * sum.close;
            n.apart[t] = (int16_t)(to + (to < 0.0f ? -0.5f : 0.5f));
            apart |= n.apart[t] != 0;
        }
        return apart;
    }

    // PITCH's DEPTH is squared, an octave at its end: room for a vibrato's few cents.
    static float reach(uint8_t target, float depth) { return target == app::MTGT_PITCH ? depth * fabsf(depth) : depth; }

   private:
    struct Run {
        WaveRun wave;
        float depth = 0.0f;
        float held = 0.0f;   // a reading's glide, or what a hit or a bar line took
        float out = 0.0f, phase = 0.0f;
        float was = 0.0f, go = 0.0f;   // the outgoing value, and what is left of it, 1..0
        float in = 1.0f;   // how far the incoming one has taken hold
        uint32_t key = 0;   // what it plays: a change starts a glide
        int16_t rate = 0;
        uint8_t to = 0, wasTo = 0;
        bool on = false, fresh = true;
        bool runs = false;   // a wave from the note: a note copies its place, else `held`
    };
    struct Lane {
        Run run[cap::kMovers];
        float wheel = 0.0f, touch = 0.0f;
        uint16_t hits = 0;
        uint8_t vel = 0, value = 0;
        bool hit = false;
    };

    static void take(NoteMove& n, int i, const Run& R) {
        n.at[i] = R.runs ? R.wave.at : R.held;
        n.cycle[i] = (uint16_t)R.wave.cycle;
    }
    // GLIDE: ms until nearly there
    static float followOf(const app::Mover& m, float seconds) {
        if (!m.fade) return kFollow;
        const float k = seconds * 3000.0f / (float)m.fade;   // three time constants
        return k < kFollow ? k : kFollow;
    }
    static float close(float so, float step, float left) { return left > step && step < so * left ? step / left : so; }
    static float ease(float x) { return x * x * (3.0f - 2.0f * x); }
    static bool live(const app::Mover& m) { return m.source != app::MSRC_OFF && m.depth != 0; }
    static bool allowed(uint8_t target, const engines::ListenPoint* points, bool bends) {
        if (target < cap::kListenPoints) return points && points[target].name && points[target].modes;
        if (target == app::MTGT_PITCH) return bends;
        return (target > app::MTGT_PITCH && target < app::kMoverTargetsEnd) || app::isSlotTarget(target);
    }
    static void add(MoverSum& out, uint8_t target, float v) {
        if (target < cap::kListenPoints) {
            out.point[target] += v;
            out.touched |= 1u << target;
        } else if (target < app::MTGT_SLOT) {
            out.lane[target - app::MTGT_PITCH] += v;
            out.touched |= 1u << (cap::kListenPoints + target - app::MTGT_PITCH);
        } else if (target >= app::MIX_FILTER) out.lane[target - app::MIX_FILTER] += v;   // mix() clamps its own
        else {
            const int i = target - app::MTGT_SLOT;
            out.slot[i] = (out.slots >> i) & 1 ? out.slot[i] + v : v;
            out.slots |= 1u << i;
        }
    }

    static float reading(const Lane& L, const Block& b, uint8_t source) {
        constexpr float k16 = 1.0f / 65535.0f, k7 = 1.0f / 127.0f;
        if (source >= app::MSRC_WORLD && source < app::MSRC_ZERO) {
            const int at = source - app::MSRC_WORLD, slot = at / app::kReadingsRoom, index = at % app::kReadingsRoom;
            return slot < cap::kWorldSlots && index < cap::kReadings ? (float)b.world[slot][index] * k16 : 0.0f;
        }
        if (source >= app::MSRC_ZERO && source < app::MSRC_ZERO + cap::kReadings)
            return (float)b.zero[source - app::MSRC_ZERO] * k16;
        switch (source) {
            case app::MSRC_VEL: return (float)L.vel * k7;
            case app::MSRC_VALUE: return (float)L.value * k7;
            case app::MSRC_WHEEL: return L.wheel;
            case app::MSRC_TOUCH: return L.touch;
            default: return 0.0f;   // an id from a newer build: does nothing, kept in the file
        }
    }

    static void letGo(Run& R, const app::Mover& m) {
        // If an older value is still letting go, the larger of the two keeps the glide
        if (R.go <= 0.0f || R.wasTo == R.to || fabsf(R.out) >= fabsf(R.was) * ease(R.go)) {
            R.was = R.out;
            R.wasTo = R.to;
            R.go = R.out != 0.0f ? 1.0f : 0.0f;
        }
        R.in = R.on ? 0.0f : 1.0f;
        if (!R.on) R.depth = (float)m.depth * 0.001f;
        R.fresh = true;
        R.to = m.target;
    }

    [[gnu::noinline]] static void fallen(const Lane& L, Run& R, const app::Mover& m, const Block& b, bool smooth,
                                         float now, float most) {
        float& level = R.wave.at;   // no wave runs here, so its place holds the level
        constexpr float kGone = 1e-4f, kRise = 0.5f;   // a hit smoothed over a few blocks
        const float falls = app::kFallOct * b.ticksPerSecond / (float)(m.rate > 0 ? m.rate : core::kTicksPerBar);
        level = R.fresh ? 0.0f : level * lean::fastExp2(-b.seconds * (falls < most ? falls : most));
        if (level < kGone) level = 0.0f;
        if (now > level) level = now;
        if (!smooth) {
            if (L.hit || R.fresh) R.held = level;
        } else R.held = R.fresh ? level : R.held + (level - R.held) * (m.fade ? followOf(m, b.seconds) : kRise);
        if (level == 0.0f && R.held < kGone) R.held = 0.0f;
        R.phase = 0.0f;
    }

    void one(Lane& L, Run& R, const app::Mover& m, bool on, const engines::ListenPoint* points, const Block& b,
             uint32_t seed, MoverSum& out, MoverSum::Each& each) {
        const uint32_t key =
            on ? (uint32_t)m.source | (uint32_t)m.target << 8 | (uint32_t)m.start << 16 | (uint32_t)m.follow << 24 : 0u;
        if (key != R.key || (on && m.rate != R.rate)) {
            letGo(R, m);
            R.key = key;
            R.rate = m.rate;
        }
        float mine = 0.0f;
        if (on) {
            const uint8_t modes = m.target < cap::kListenPoints
                ? points[m.target].modes
                : (uint8_t)(engines::kSmooth | engines::kPerHit | engines::kPerBar);
            const bool smooth = (modes & engines::kSmooth) != 0;
            const bool fresh = R.fresh;
            MoverSum::Own own = MoverSum::Own::No;
            R.runs = false;
            float v;
            if (app::isWave(m.source)) {
                const WaveSet s = waveOf(m);
                WavePlace at;
                if (s.start == WaveStart::EachNote || s.start == WaveStart::Once) {
                    own = MoverSum::Own::Run;
                    R.runs = true;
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
                    own = MoverSum::Own::Held;
                    if (L.hit || R.fresh) R.held = v;
                    v = R.held;
                }
            } else if (const int from = app::fromLane(m.source); from >= 0) {
                // halvings a second, at most: a bass note's own wave must not show in its loudness
                constexpr float kLoudFalls = 25.0f, kHitFalls = 1e6f;
                const bool hits = m.source < app::MSRC_LOUD;
                fallen(L, R, m, b, smooth,
                       hits ? (float)struck_[from] * (1.0f / 127.0f) : (float)loud_[from] * (1.0f / 65535.0f),
                       hits ? kHitFalls : kLoudFalls);
                v = R.held;
            } else {
                float to = reading(L, b, m.source);
                if (m.source >= app::MSRC_WORLD && m.source < app::MSRC_ZERO && app::hasCentre(m.target))
                    to = 2.0f * to - 1.0f;
                const int follow = app::moverFollow(m.follow, modes);
                if (R.fresh) R.held = to;
                else if (follow == app::MFOL_PER_HIT ? L.hit : follow == app::MFOL_PER_BAR ? b.bar : false) R.held = to;
                else if (follow == app::MFOL_SMOOTH) R.held += (to - R.held) * followOf(m, b.seconds);
                R.phase = 0.0f;
                v = R.held;
                each.vel = m.source == app::MSRC_VEL;
                if (follow == app::MFOL_PER_HIT) own = MoverSum::Own::Held;
                else if (follow == app::MFOL_SMOOTH && (each.vel || m.source == app::MSRC_VALUE)) {
                    own = MoverSum::Own::Glide;
                    each.follow = followOf(m, b.seconds);
                }
            }
            const float goal = (float)m.depth * 0.001f;
            R.depth += (goal - R.depth) * kFollow;
            if (fabsf(goal - R.depth) < 1e-4f) R.depth = goal;
            const float gain = reach(m.target, R.depth) * (R.in < 1.0f ? ease(R.in) : 1.0f);
            mine = v * gain;
            R.fresh = false;
            // a target read only at the hit is kept by the engine's own voices
            if (own != MoverSum::Own::No && smooth && m.target <= app::MTGT_PITCH) {
                each.own = own;
                each.mover = &m;
                each.seed = seed;
                each.target = m.target;
                each.gain = gain;
                each.mine = mine;
                each.fresh = fresh;
                out.notes = true;
            }
        }
        const float step = b.seconds * (1.0f / kGlideSec);
        if (R.in < 1.0f) {
            out.close = close(out.close, step, 1.0f - R.in);
            R.in = R.in + step < 1.0f ? R.in + step : 1.0f;
        }
        R.out = mine;
        if (mine != 0.0f) add(out, m.target, mine);
        if (R.go > 0.0f) {
            const float left = R.was * ease(R.go);
            add(out, R.wasTo, left);
            if (R.wasTo == R.to) R.out += left;
            out.close = close(out.close, step, R.go);
            R.go = R.go > step ? R.go - step : 0.0f;
        }
        R.on = on || R.go > 0.0f;
    }

    Lane lanes_[cap::kLanes + 1];   // the last is the mix's
    void forget() {
        waits_ = 0;
        waited_ = 0.0f;
        waitedBar_ = false;
        for (uint8_t& v : waitedHits_) v = 0;
    }
    static constexpr int kMostWaits = 3;   // 2 ms, under glides of 20
    uint8_t waits_ = 0, waitedHits_[cap::kLanes] = {};   // what mix() must make up: blocks, and the hits in them
    bool waitedBar_ = false;
    float waited_ = 0.0f;
    uint8_t struck_[cap::kLanes] = {};   // 0: not struck
    uint16_t loud_[cap::kLanes] = {};
};

}   // namespace audio

#endif
