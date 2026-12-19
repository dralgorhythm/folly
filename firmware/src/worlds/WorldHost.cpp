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

int tick(Slot& s, Tick t, TimedHit* out, int cap) {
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
    const WorldIn in{t, s.knobs, s.mischief, s.seed, nullptr, 0};
    s.desc->tick(s.state, in, o);
    memcpy(s.readings, o.readings, sizeof(s.readings));
    s.mischiefFired = o.mischiefFired;
    int added = 0;
    for (int i = 0; i < o.n && added < cap; ++i)
        out[added++] = TimedHit{t - t % cap::kTicksPerStep + hits[i].sub % cap::kTicksPerStep, hits[i].channel, hits[i].vel, hits[i].value, hits[i].rank};
    return added;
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
