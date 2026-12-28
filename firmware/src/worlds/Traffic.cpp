// Traffic kernel. TrafficFace.cpp draws it.
//
// Once a step, on the model's own clock s.t (which CYCLE restores), for every car in parallel, the Nagel-Schreckenberg
// rules:
//   1. speed up by one, to LIMIT;
//   2. slow to the cells free before the next car;
//   3. with chance brakeQ16 lose one more, drawn by the transport tick so each pass of a loop differs;
//   4. move.
// A car that moves v cells passes the flag d cells ahead of it (d < v) at tick 24 d / v of the step.
//
// Past the critical density, 1 / (LIMIT + 1), more CARS mean fewer hits. In free flow at Mischief 0 the road loops
// every ROAD / gcd(ROAD, LIMIT) steps: 48 at 3 or 32 at 2 is a bar, 56 at 3 drifts against it. A pass's rank comes from
// its car, so a lower Energy silences whole cars.
#include "worlds/Traffic.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace traffic {
namespace {

enum Purpose : uint8_t { kPurposePlace = 1, kPurposeBrake };
constexpr uint8_t kRankOf[cap::kRanks] = {0, 2, 1, 3};   // car i's rank is kRankOf[i % kRanks]

uint8_t speedOf(const State& s, int i) { return (uint8_t)(s.vel[i] & kSpeedMask); }

// Cells free in front of car i
int gapOf(const State& s, int i, int L) {
    if (s.n <= 1) return L - 1;
    const int ahead = s.pos[i + 1 < s.n ? i + 1 : 0];
    return (ahead - s.pos[i] - 1 + 2 * L) % L;
}

// Re-lays the cars on a road of L cells, keeping their order and car 0 where it is: unrolled from car 0, scaled from
// the old road, pushed apart where they collide, and pulled back where the last would reach car 0 again.
void rescale(State& s, int L) {
    const int old = s.road ? s.road : L, n = s.n;
    int u[kMaxCars];
    u[0] = s.pos[0];
    for (int i = 1; i < n; ++i) u[i] = u[i - 1] + gapOf(s, i - 1, old) + 1;
    const int base = u[0] * L / old;
    for (int i = 0; i < n; ++i) {
        u[i] = base + (u[i] - u[0]) * L / old;
        if (i && u[i] <= u[i - 1]) u[i] = u[i - 1] + 1;
    }
    for (int i = n - 1; i > 0; --i)
        if (u[i] > base + L - (n - i)) u[i] = base + L - (n - i);
    for (int i = 0; i < n; ++i) s.pos[i] = (uint8_t)(u[i] % L);
    s.road = (uint8_t)L;
}

// A car joins in the middle of the widest gap.
void addCar(State& s, int L) {
    int best = 0, bestGap = -1;
    for (int i = 0; i < s.n; ++i) {
        const int g = gapOf(s, i, L);
        if (g > bestGap) {
            bestGap = g;
            best = i;
        }
    }
    if (bestGap < 1) return;
    const int at = best + 1;   // the new car's index: just ahead of `best`
    memmove(s.pos + at + 1, s.pos + at, (size_t)(s.n - at));
    memmove(s.vel + at + 1, s.vel + at, (size_t)(s.n - at));
    s.pos[at] = (uint8_t)((s.pos[best] + 1 + bestGap / 2) % L);
    s.vel[at] = 0;
    ++s.n;
}

void applyKnobs(State& s, const uint8_t* k) {
    const int L = road(k[kRoad]);
    const int want = cars(k[kCars], L);
    while (s.n > want) --s.n;
    if (L != s.road) rescale(s, L);
    while (s.n < want) {
        const uint8_t before = s.n;
        addCar(s, L);
        if (s.n == before) break;
    }
}

void readings(State& s) {
    const int L = s.road, n = s.n;
    int stopped = 0;
    uint32_t sum = 0;
    uint64_t sq = 0;
    for (int i = 0; i < n; ++i) {
        stopped += speedOf(s, i) == 0;
        const uint32_t g = (uint32_t)gapOf(s, i, L);
        sum += g;
        sq += (uint64_t)g * g;
    }
    s.readings[0] = (uint16_t)(n ? stopped * 65535 / n : 0);
    // The largest jam: the longest run of stopped cars, nose to tail; its tail is the rearmost. Kept while the road
    // flows.
    if (stopped == n && n) {
        s.tail = (uint16_t)(s.pos[0] * 65536u / (uint32_t)L);
    } else if (stopped) {
        int start = 0;
        while (speedOf(s, start) == 0) ++start;   // a moving car: no run crosses it
        int bestLen = 0, bestTail = 0, len = 0, tail = 0;
        for (int k = 1; k <= n; ++k) {
            const int i = (start + k) % n;
            if (speedOf(s, i) == 0) {
                if (!len) tail = i;
                if (++len > bestLen) {
                    bestLen = len;
                    bestTail = tail;
                }
            } else {
                len = 0;
            }
        }
        s.tail = (uint16_t)(s.pos[bestTail] * 65536u / (uint32_t)L);
    }
    s.readings[1] = s.tail;
    // SPREAD: how uneven the gaps are, as their squared coefficient of variation, full scale at 1
    const uint64_t num = (uint64_t)n * sq - (uint64_t)sum * sum, den = (uint64_t)sum * sum;
    s.readings[2] = (uint16_t)(den == 0 ? 0 : num >= den ? 65535 : num * 65535 / den);
}

void reset(void* p, uint32_t seed, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    const int L = road(knobs[kRoad]);
    s.road = (uint8_t)L;
    s.n = (uint8_t)cars(knobs[kCars], L);
    s.flags = (uint8_t)sensors(knobs[kSensors]);
    // One car to each equal stretch of road, seeded, already as fast as its gap allows: the road starts settled, so
    // CYCLE loops the flow and not the start.
    for (int i = 0; i < s.n; ++i) {
        const int lo = i * L / s.n, span = (i + 1) * L / s.n - lo;
        s.pos[i] = (uint8_t)(lo + (int)(core::rnd(seed, (uint8_t)i, 0, kPurposePlace) % (uint32_t)(span - 1)));
    }
    const int vmax = limit(knobs[kLimit]);
    for (int i = 0; i < s.n; ++i) {
        const int g = gapOf(s, i, L);
        s.vel[i] = (uint8_t)(g < vmax ? g : vmax);
    }
    s.sheepAge = 0xFF;
    memset(s.wave, 0xFF, sizeof s.wave);
    readings(s);
}

// Insertion sort by sub, stable
__attribute__((noinline)) void sortBySub(Pass* p, int n) {
    for (int a = 1; a < n; ++a)
        for (int b = a; b > 0 && p[b].sub < p[b - 1].sub; --b) {
            const Pass t = p[b];
            p[b] = p[b - 1];
            p[b - 1] = t;
        }
}

// One model step: the four rules for every car at once, then the step's flag passes, in tick order
void step(State& s, const WorldIn& in, WorldOut& out) {
    const uint8_t* k = in.knobs;
    applyKnobs(s, k);
    const int L = s.road, n = s.n, vmax = limit(k[kLimit]), flags = sensors(k[kSensors]);
    s.flags = (uint8_t)flags;
    const uint32_t brake = brakeQ16(in.mischief);
    uint8_t next[kMaxCars];
    for (int i = 0; i < n; ++i) {
        const int v = speedOf(s, i), g = gapOf(s, i, L);
        int nv = v + 1 < vmax ? v + 1 : vmax;
        if (nv > g) nv = g;
        uint8_t mark = 0;
        if (brake && nv > 0 && (core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeBrake) & 0xFFFF) < brake) {
            --nv;
            mark = kDawdled;
            if (s.sheepAge >= kSheepSteps) {
                s.sheepAt = (uint8_t)((s.pos[i] + nv + 2) % L);
                s.sheepAge = 0;
            }
            out.mischiefFired = 1;
        }
        next[i] = (uint8_t)(nv | mark | (nv < v ? kBraked : 0));
    }
    if (s.sheepAge < 0xFF) ++s.sheepAge;

    // Car i crosses the flag d cells ahead at tick 24 d / nv. One flag's passes are kept kMinHitGap apart, counting
    // from its last wave: a pass too close is held back, and one held past the step is not sounded.
    s.nEv = 0;
    for (int j = 0; j < flags; ++j) {
        const int cell = flagCell(j, flags, L);
        Pass pass[kMaxLimit];
        int np = 0;
        for (int i = 0; i < n && np < kMaxLimit; ++i) {
            const int nv = next[i] & kSpeedMask;
            const int d = (cell - s.pos[i] - 1 + 2 * L) % L;
            if (d < nv) pass[np++] = Pass{(uint8_t)(cap::kTicksPerStep * d / nv), (uint8_t)(j << kFlagShift | i)};
        }
        sortBySub(pass, np);
        int earliest = s.wave[j] < kMinHitGap ? kMinHitGap - s.wave[j] : 0;
        for (int a = 0; a < np; ++a) {
            const int sub = pass[a].sub > earliest ? pass[a].sub : earliest;
            if (sub >= cap::kTicksPerStep || s.nEv >= kMaxEvents) continue;
            s.ev[s.nEv++] = Pass{(uint8_t)sub, pass[a].who};
            earliest = sub + kMinHitGap;
        }
    }
    sortBySub(s.ev, s.nEv);   // by tick (stable: flag order within a tick)
    s.nextEv = 0;

    for (int i = 0; i < n; ++i) {
        s.pos[i] = (uint8_t)((s.pos[i] + (next[i] & kSpeedMask)) % L);
        s.vel[i] = next[i];
    }
    readings(s);
}

void tick(void* p, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(p);
    const int sub = (int)(s.t % cap::kTicksPerStep);
    for (uint8_t& w : s.wave)
        if (w < 0xFF) ++w;
    if (sub == 0) step(s, in, out);
    while (s.nextEv < s.nEv && s.ev[s.nextEv].sub == sub) {
        const Pass& e = s.ev[s.nextEv++];
        const int car = e.who & ((1 << kFlagShift) - 1), flag = e.who >> kFlagShift;
        const int v = speedOf(s, car < s.n ? car : 0);
        s.wave[flag] = 0;
        if (out.n < out.cap)
            out.hits[out.n++] =
                WorldHit{(uint8_t)flag, (uint8_t)(56 + 14 * v), (uint8_t)(25 * v), kRankOf[car % cap::kRanks]};
    }
    ++s.t;
    memcpy(out.readings, s.readings, sizeof s.readings);
}

}   // namespace

int road(uint8_t k) { return kMinRoad + k * ((kMaxRoad - kMinRoad) / kRoadStep + 1) / 128 * kRoadStep; }
int cars(uint8_t k, int L) {
    const int c = 1 + k * kMaxCars / 128;
    return c < L / 2 ? c : L / 2;
}
int limit(uint8_t k) { return 1 + k * kMaxLimit / 128; }
int sensors(uint8_t k) { return 1 + k * kChannels / 128; }
int flagCell(int j, int flags, int L) { return (2 * j + 1) * L / (2 * flags); }
uint32_t brakeQ16(uint8_t m) { return (uint32_t)m * 258; }

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    const uint8_t v = knobs[knob];
    int n = 0;
    switch (knob) {
        case kCars: n = cars(v, road(knobs[kRoad])); break;
        case kLimit: n = limit(v); break;
        case kRoad: return {(uint8_t)((road(v) - kMinRoad) / kRoadStep), (int16_t)road(v)};
        default: n = sensors(v); break;
    }
    return {(uint8_t)(n - 1), (int16_t)n};
}

const WorldDesc kDesc = {
    core::unit::Traffic,
    "Traffic",
    {{"CARS", 22}, {"LIMIT", 77}, {"ROAD", 80}, {"SENSORS", 96}},
    kChannels,
    {"FLAG 1", "FLAG 2", "FLAG 3", "FLAG 4"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Deaf,
    0,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Lane", {16, 26, 40, 32}},
    {"Ring Road", {22, 77, 80, 96}},
    {"Rush Hour", {72, 127, 127, 127}},
    {"Market Day", {112, 51, 80, 64}},
};

}   // namespace traffic
}   // namespace worlds
