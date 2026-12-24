// MISCHIEF half way up is noticed on every World, and the groove holds (W79). Noticed: something happens in two bars that a player could point
// at: a hit gone, new or moved by kFar ticks or more, or kLouder or more louder or softer. The groove: hits at rank 0 on a beat stay.
#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

using namespace worlds;

namespace {
constexpr int kBars = 64, kPass = 2, kHalf = 64;   // bars; bars a listener is given; MISCHIEF
constexpr int kFar = 8, kLouder = 20;              // ticks (40 ms at 120 BPM); velocity
constexpr int kEventsMin = 2, kPassesPct = 60, kBeatPct = 90;   // events in two bars on average; passes with one at least; rank-0 hits on a beat that stay
// The Worlds whose MISCHIEF decorates a groove that stays. In the others it is the place itself that changes (another firefly's time, a jam, a bead's fall).
bool keepsBeat(core::UnitId id) { return id == core::unit::Aftershock || id == core::unit::Loom || id == core::unit::Sandpile || id == core::unit::Constellation; }
constexpr uint32_t kSeeds[] = {1000, 1077, 1154};
int fails = 0;

using Hits = std::vector<TimedHit>;
Hits play(const WorldDesc& d, const uint8_t* knobs, uint8_t mischief, uint32_t seed) {
    static Slot s;
    s = Slot{};
    start(s, &d, seed, knobs);
    s.mischief = mischief;
    Hits all;
    TimedHit out[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    const WorldHit kick{0, 110, 64, 0};
    for (Tick t = 0; t < kBars * kTicksPerBar; ++t) {
        const bool hears = d.ear == Ear::Needs && t % (2 * kTicksPerBeat) == 0;
        const int n = hears ? tick(s, t, out, sizeof out / sizeof out[0], &kick, 1) : tick(s, t, out, sizeof out / sizeof out[0]);
        all.insert(all.end(), out, out + n);
    }
    return all;
}

// The hit of `in` on x's channel nearest to it, within kFar ticks, not taken yet; -1: none.
int nearest(const TimedHit& x, const Hits& in, const std::vector<bool>& taken) {
    int best = -1, far = kFar;
    for (size_t j = 0; j < in.size(); ++j) {
        const int off = abs((int)in[j].tick - (int)x.tick);
        if (!taken[j] && in[j].channel == x.channel && off < far) { best = (int)j; far = off; }
    }
    return best;
}
}   // namespace

int main() {
    for (int place = 1; place <= places(); ++place) {
        const WorldDesc& d = *atPlace(place);
        if (!d.channels) continue;   // (no hits of its own: tests/worlds/test_switchyard.cpp holds what its MISCHIEF does)
        for (int p = 0; p < d.presets; ++p) {
            int events = 0, passes = 0, beats = 0, kept = 0;
            for (uint32_t seed : kSeeds) {
                const Hits plain = play(d, d.preset[p].knobs, 0, seed), now = play(d, d.preset[p].knobs, kHalf, seed);
                std::vector<bool> taken(now.size());
                std::vector<int> in(kBars / kPass);
                const auto count = [&](const TimedHit& h) { ++in[h.tick / (kPass * kTicksPerBar) % in.size()]; };
                for (const TimedHit& x : plain) {
                    const int at = nearest(x, now, taken);
                    const bool beat = x.rank == 0 && x.tick % kTicksPerBeat < kFar;
                    beats += beat;
                    if (at < 0) { count(x); continue; }
                    taken[(size_t)at] = true;
                    kept += beat;
                    const bool otherBell = d.id == core::unit::Ringing && now[(size_t)at].value != x.value;   // (tapped by places, its value is which bell struck)
                    if (abs(now[(size_t)at].vel - x.vel) >= kLouder || otherBell) count(x);
                }
                for (size_t j = 0; j < now.size(); ++j) if (!taken[j]) count(now[j]);
                for (int n : in) { events += n; passes += n > 0; }
            }
            const int all = kBars / kPass * (int)(sizeof kSeeds / sizeof kSeeds[0]);
            printf("  %-14s %-14s %5.1f events in %d bars, %3d%% of passes, %3d%% of beats kept\n", d.name, d.preset[p].name, events / (double)all, kPass,
                   100 * passes / all, beats ? 100 * kept / beats : 100);
            if (events < kEventsMin * all || (passes * 100 < kPassesPct * all && d.id != core::unit::Ringing)) {   // (Ringing's calls come at a lead's end, so not in every two bars)
                ++fails;
                printf("FAIL %s, %s: MISCHIEF at half way goes unnoticed\n", d.name, d.preset[p].name);
            }
            if (keepsBeat(d.id) && kept * 100 < kBeatPct * beats) { ++fails; printf("FAIL %s, %s: MISCHIEF at half way breaks the beat\n", d.name, d.preset[p].name); }
        }
    }
    printf(fails ? "mischief heard: %d FAILED\n" : "mischief heard: all passed\n", fails);
    return fails ? 1 : 0;
}
