#include "worlds/WorldHost.h"

namespace worlds {

void start(Slot& s, const WorldDesc* d, uint32_t seed, const uint8_t* knobs) {
    s.desc = d;
    s.seed = seed;
    memcpy(s.knobs, knobs, sizeof(s.knobs));
    memset(s.state, 0, sizeof(s.state));
    s.armed = false;
    if (d) d->reset(s.state, seed, s.knobs);
}

namespace {
// One body for both entry points. A world that hears nothing (most slots, most ticks) takes the four-argument
// call: on the M7 a fifth and sixth argument go on the stack, which cost the host ~6 instructions a tick.
__attribute__((always_inline)) inline int run(Slot& s, Tick t, TimedHit* out, int cap, const WorldHit* heard, uint8_t nHeard) {
    if (!s.desc) return 0;
    const uint32_t bytes = s.desc->stateBytes;
    if (s.cycleBars && t % kTicksPerBar == 0) {
        if (!s.armed) {
            memcpy(s.snapshot, s.state, bytes);
            s.armed = true;
            s.cycleStart = t;
        } else if ((t - s.cycleStart) % ((Tick)s.cycleBars * kTicksPerBar) == 0) {
            memcpy(s.state, s.snapshot, bytes);
        }
    }
    WorldHit hits[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    WorldOut o{hits, (uint8_t)(cap::kWorldChannels * cap::kHitsPerChannelPerStep), 0, 0, {}};
#if DBOY_RIDE
    const WorldIn in{t, s.knobs, s.mischief, s.seed, heard, nHeard, s.shyMischief, s.held(), s.pressed};
    if (s.pressed) { s.pressed = 0; s.armed = false; }
#else
    const WorldIn in{t, s.knobs, s.mischief, s.seed, heard, nHeard, s.shyMischief};
#endif
    s.desc->tick(s.state, in, o);
    memcpy(s.readings, o.readings, sizeof(s.readings));
    s.mischiefFired = o.mischiefFired;
    if (t % cap::kTicksPerStep == 0) memset(s.stepHits, 0, sizeof(s.stepHits));
    const int n = o.n < o.cap ? o.n : o.cap;
    for (int i = 1; i < n; ++i) {   // stable by rank, so an overflow drops the highest rank numbers first
        const WorldHit v = hits[i];
        int j = i;
        for (; j > 0 && hits[j - 1].rank > v.rank; --j) hits[j] = hits[j - 1];
        hits[j] = v;
    }
    int added = 0;
    for (int i = 0; i < n; ++i) {
        const WorldHit& h = hits[i];
        if (h.channel >= s.desc->channels || s.stepHits[h.channel] >= cap::kHitsPerChannelPerStep || added >= cap) {
            ++s.dropped;
            continue;
        }
        ++s.stepHits[h.channel];
        s.rank[h.channel] = h.rank;
        out[added++] = TimedHit{t, h.channel, h.vel, h.value, h.rank};
    }
    return added;
}

}   // namespace

#if DBOY_RIDE
uint16_t ride(const Slot& s, Tick t) {
    if (!s.desc || !s.desc->ride) return 0;
    const WorldIn in{t, s.knobs, s.mischief, s.seed, nullptr, 0, s.shyMischief, s.held()};
    return s.desc->ride(s.state, in);
}
uint16_t lights(const SlotView& v) {
    if (!v.desc || !v.desc->lights) return 0;
    const WorldIn in{v.now - 1, v.knobs, 0, 0, nullptr, 0, false, &v.hand};   // (the last tick it ran)
    return v.desc->lights(v.state, in);
}
#endif
int tick(Slot& s, Tick t, TimedHit* out, int cap) { return run(s, t, out, cap, nullptr, 0); }
int tick(Slot& s, Tick t, TimedHit* out, int cap, const WorldHit* heard, uint8_t nHeard) { return run(s, t, out, cap, heard, heard ? nHeard : (uint8_t)0); }

void view(const Slot& s, Tick now, SlotView& out) {
    out.desc = s.desc;
    memcpy(out.state, s.state, sizeof(out.state));
    memcpy(out.knobs, s.knobs, sizeof(out.knobs));
    memcpy(out.readings, s.readings, sizeof(out.readings));
    out.mischiefFired = s.mischiefFired;
    out.now = now;
    out.cycleStart = s.cycleStart;
    out.cycleBars = s.cycleBars;
    out.armed = s.armed;
    memcpy(out.rank, s.rank, sizeof(out.rank));
#if DBOY_RIDE
    out.hand = s.hand;
#endif
}

void settle(SlotView& v) {
    const Tick len = (Tick)(v.cycleBars ? v.cycleBars : 4) * kTicksPerBar;
    const Tick from = v.cycleBars && v.armed && v.now >= v.cycleStart ? v.now - v.cycleStart : v.now;
    v.cycle = (uint16_t)((uint64_t)(from % len) * 65536u / len);
}

Tick quantize(Tick t, uint8_t q, Tick grid) {
    if (!q || grid < 2) return t;
    const Tick below = t / grid * grid, above = below + grid;
    const Tick nearest = t - below <= above - t ? below : above;
    if (nearest >= t) return t + (nearest - t) * q / 100;
    return t - (t - nearest) * q / 100;
}

int merge(TimedHit* h, int n) {
    for (int i = 1; i < n; ++i) {   // insertion sort: n is a step's worth
        const TimedHit v = h[i];
        int j = i;
        for (; j > 0 && (h[j - 1].tick > v.tick || (h[j - 1].tick == v.tick && h[j - 1].channel > v.channel)); --j) h[j] = h[j - 1];
        h[j] = v;
    }
    int m = 0;
    for (int i = 0; i < n; ++i) {
        if (m && h[m - 1].tick == h[i].tick && h[m - 1].channel == h[i].channel) {
            if (h[i].vel > h[m - 1].vel) h[m - 1] = h[i];
        } else {
            h[m++] = h[i];
        }
    }
    return m;
}

}   // namespace worlds
