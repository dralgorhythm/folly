// Groove proxies: what a world's hit list must look like before a golden may pin it (audit-plan §2,
// sequencing-plan §8). Pure functions over a hit list in ticks; no world code here, so the bounds
// below were committed before any kernel existed and cannot have been fitted to one.
#pragma once
#include <stdint.h>
#include <vector>

namespace groove {

constexpr int kTicksPerStep = 24, kStepsPerBar = 16;
constexpr int kTicksPerBeat = kTicksPerStep * 4, kTicksPerBar = kTicksPerStep * kStepsPerBar;

struct Hit { uint32_t tick; uint8_t channel, vel, value, rank; };
using Hits = std::vector<Hit>;

inline int distToBeat(uint32_t t) { const int m = (int)(t % kTicksPerBeat); return m < kTicksPerBeat - m ? m : kTicksPerBeat - m; }

// Share (0..100) of hits in bars [b0, b1) that sit within ±tol ticks of a beat. -1 if there are none.
inline int alignedPct(const Hits& h, int b0, int b1, int tol = 8) {
    int n = 0, a = 0;
    for (const Hit& x : h) {
        const int bar = (int)(x.tick / kTicksPerBar);
        if (bar < b0 || bar >= b1) continue;
        ++n;
        a += distToBeat(x.tick) <= tol;
    }
    return n ? a * 100 / n : -1;
}

inline int hitsIn(const Hits& h, int bar, int channel) {
    int n = 0;
    for (const Hit& x : h) n += (int)(x.tick / kTicksPerBar) == bar && (channel < 0 || x.channel == channel);
    return n;
}

// Closest two hits of one channel, in ticks (a large number if fewer than two).
inline int minSameChannelGap(const Hits& h, int channel) {
    int best = 1 << 30, last = -1;
    for (const Hit& x : h) {
        if (x.channel != channel) continue;
        if (last >= 0 && (int)x.tick - last < best) best = (int)x.tick - last;
        last = (int)x.tick;
    }
    return best;
}

// Longest gap between consecutive hits of the whole world in [t0, t1), in ticks.
inline int longestSilence(const Hits& h, uint32_t t0, uint32_t t1) {
    int best = 0;
    uint32_t last = t0;
    for (const Hit& x : h) {
        if (x.tick < t0 || x.tick >= t1) continue;
        if ((int)(x.tick - last) > best) best = (int)(x.tick - last);
        last = x.tick;
    }
    return (int)(t1 - last) > best ? (int)(t1 - last) : best;
}

// Share (0..100) of beats in bars [b0, b1) that carry hits on 2+ channels within `win` ticks of each other (a flam).
inline int flamBeatPct(const Hits& h, int b0, int b1, int win = 24) {
    int beats = 0, flams = 0;
    for (int beat = b0 * 4; beat < b1 * 4; ++beat) {
        const int c = beat * kTicksPerBeat;
        uint32_t chans = 0;
        int lo = 1 << 30, hi = -1;
        for (const Hit& x : h) {
            const int d = (int)x.tick - c;
            if (d < -kTicksPerBeat / 2 || d >= kTicksPerBeat / 2) continue;
            chans |= 1u << x.channel;
            if (d < lo) lo = d;
            if (d > hi) hi = d;
        }
        ++beats;
        flams += __builtin_popcount(chans) >= 2 && hi - lo <= win;
    }
    return beats ? flams * 100 / beats : 0;
}

// Hits of bar `bar`, as (tick in bar, channel) pairs, for "consecutive bars identical".
inline bool barsEqual(const Hits& h, int a, int b) {
    std::vector<uint32_t> x, y;
    for (const Hit& k : h) {
        const int bar = (int)(k.tick / kTicksPerBar);
        const uint32_t key = (k.tick % kTicksPerBar) << 8 | k.channel;
        if (bar == a) x.push_back(key);
        if (bar == b) y.push_back(key);
    }
    return x == y;
}

}   // namespace groove
