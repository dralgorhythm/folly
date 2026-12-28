// Constellation kernel: a line sweeps the sky a 16th at a time. ConstellationFace.cpp draws it.
//
// A star sounds on the step its place in the sector falls on. Per step, each channel sounds its brightest star: channel
// = the star's strip of latitude (eight across 90 degrees, north first, middle set by TILT), velocity its brightness,
// value its colour (blue 0 .. red 127), rank its magnitude in quarters between 1 and LIMIT. The cycle is SKY's sectors
// (12, 28 or 27) times SPEED's steps a sector. Turning either keeps the line's place, as a share of the cycle. Mischief
// throws a shooting star, at most one a bar: one hit per strip, half a step apart, off the stars' own ticks, quieter
// than any star.
#include "worlds/Constellation.h"

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace constellation {
namespace {
#include "worlds/ConstellationSky.inc"

constexpr int kSkies = sizeof(kSkyRows) / sizeof(kSkyRows[0]);
constexpr uint8_t kSteps[] = {8, 4, 2, 1};   // steps a sector, SPEED low to high
constexpr int kSpeeds = sizeof(kSteps) / sizeof(kSteps[0]);
constexpr int kStrip = 90;   // degrees of latitude under the line
constexpr int kTiltMax = 45;   // degrees the strip's middle moves either way
constexpr uint8_t kMag1 = 60, kMagSpan = 46;   // LIMIT: magnitude 1.0 .. 3.3, as (V+2)x20 (tools/bake_sky.py MAG_LIMIT)
constexpr uint8_t kMagBrightest = 10;   // V -1.5 (Sirius): velocity 127
constexpr int kVelFloor = 36;
constexpr uint8_t kColourLo = 10, kColourSpan = 105;   // B-V -0.3 .. 1.8 is value 0 .. 127
constexpr uint8_t kNoColour = 255;
constexpr int kTensionFull = 16;   // stars heard in the next sector for full TENSION
constexpr uint8_t kMeteorVel = kVelFloor - 6;   // quieter than any star
constexpr uint32_t kMeteorScale = 68;   // chance a step: mischief * 68 / 65536, about nine bars in ten at the top
constexpr uint32_t kMeteorGap = cap::kTicksPerStep / 2;
constexpr uint8_t kMeteorRank = 1;
static_assert(kMeteorGap >= 2 * kMinHitGap,
              "a star's hits keep the host's gap from each other and from the stars on the step");
enum Purpose : uint8_t { kPurposeMeteor = 1 };
static_assert(sizeof(kStars) / sizeof(kStars[0]) < 0xFFFF, "a star index is a uint16_t");
static_assert(255u * 8 * cap::kTicksPerStep < (1u << 16), "PHASE is worked in 32 bits (sectors are a uint8_t)");

int sectors(int sky) { return kSkyRows[sky].sectors; }

}   // namespace

uint8_t velOf(uint8_t mag) {
    const int v = 127 - ((int)mag - kMagBrightest) * 4 / 5;
    return (uint8_t)(v > 127 ? 127 : v < kVelFloor ? kVelFloor : v);
}

namespace {
uint8_t valueOf(uint8_t colour) {
    if (colour == kNoColour) return 64;
    const int v = ((int)colour - kColourLo) * 127 / kColourSpan;
    return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
}

// The heard stars of a sector: how many, and the channels they span
void heard(int sky, int sector, int centre, uint8_t limit, int& count, int& lo, int& hi) {
    int n;
    const Star* st = sectorStars(sky, sector, n);
    count = 0;
    lo = cap::kWorldChannels;
    hi = -1;
    for (int j = 0; j < n; ++j) {
        if (st[j].mag > limit) continue;
        const int ch = channelOf(st[j].lat, centre);
        if (ch < 0) continue;
        ++count;
        if (ch < lo) lo = ch;
        if (ch > hi) hi = ch;
    }
}

void readSector(State& s, const uint8_t* k, int sector) {
    const int centre = tiltCentre(k[kTilt]);
    const uint8_t limit = limitMag(k[kLimit]);
    int count, lo, hi;
    heard(s.sky, (sector + 1) % sectors(s.sky), centre, limit, count, lo, hi);
    s.tension = (uint16_t)(count >= kTensionFull ? 65535 : count * 65535 / kTensionFull);
    heard(s.sky, sector, centre, limit, count, lo, hi);
    s.spread = (uint16_t)(count > 1 ? (hi - lo) * 65535 / (cap::kWorldChannels - 1) : 0);
}

void reset(void* p, uint32_t, const uint8_t* knobs) {
    State& s = *static_cast<State*>(p);
    s = State{};
    s.sky = (uint8_t)skyOf(knobs[kSky]);
    s.sps = (uint8_t)stepsPerSector(knobs[kSpeed]);
    for (int i = 0; i < cap::kWorldChannels; ++i) {
        s.lit[i] = 0xFFFF;
        s.age[i] = 255;
    }
    s.meteorAge = 255;
    readSector(s, knobs, 0);
}

void tick(void* p, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(p);
    const uint8_t* k = in.knobs;
    const int sky = skyOf(k[kSky]), sps = stepsPerSector(k[kSpeed]);
    if (sky != s.sky || sps != s.sps) {   // keep the line's place, as a share of the cycle
        const uint32_t was = (uint32_t)sectors(s.sky < kSkies ? s.sky : 0) * (s.sps ? s.sps : 1),
                       now = (uint32_t)sectors(sky) * sps;
        s.at = (uint16_t)((uint32_t)s.at * now / was);
        if (sky != s.sky) s.nFigure = 0;   // the indices are another sky's
        s.sky = (uint8_t)sky;
        s.sps = (uint8_t)sps;
    }
    const uint32_t cycle = (uint32_t)sectors(sky) * sps;
    for (uint8_t& a : s.age)
        if (a != 255) ++a;
    if (s.meteorAge != 255) ++s.meteorAge;
    const uint32_t sub = s.t % cap::kTicksPerStep;
    const int sector = s.at / sps, inSector = s.at % sps;

    if (sub == 0) {
        if (inSector == 0) readSector(s, k, sector);
        const int centre = tiltCentre(k[kTilt]);
        const uint8_t limit = limitMag(k[kLimit]);
        int n, first;
        const Star* st = sectorStars(sky, sector, n, &first);
        uint8_t best[cap::kWorldChannels];
        uint16_t idx[cap::kWorldChannels];
        for (uint8_t& b : best) b = 255;
        for (int j = 0; j < n; ++j) {
            const int on = st[j].place * sps >> 8;
            if (on < inSector) continue;
            if (on > inSector) break;   // sorted by place
            if (st[j].mag > limit) continue;
            const int ch = channelOf(st[j].lat, centre);
            if (ch >= 0 && st[j].mag < best[ch]) {
                best[ch] = st[j].mag;
                idx[ch] = (uint16_t)(first + j);
            }
        }
        for (int ch = 0; ch < cap::kWorldChannels; ++ch) {
            if (best[ch] == 255) continue;
            if (out.n < out.cap)
                out.hits[out.n++] =
                    WorldHit{(uint8_t)ch, velOf(best[ch]), valueOf(kStars[idx[ch]].colour), rankOf(best[ch], limit)};
            s.lit[ch] = idx[ch];
            s.age[ch] = 0;
            for (int i = kFigure - 1; i > 0; --i) s.figure[i] = s.figure[i - 1];
            s.figure[0] = idx[ch];
            if (s.nFigure < kFigure) ++s.nFigure;
        }
        // the transport's bar, so each pass of a CYCLE loop draws anew
        const uint16_t bar = (uint16_t)(in.tick / kTicksPerBar + 1);
        if (in.mischief && !s.meteorLeft && s.meteorBar != bar) {
            const uint32_t r = core::rnd(in.seed, 0, in.tick, kPurposeMeteor);
            if ((r & 0xFFFF) < in.mischief * kMeteorScale) {
                s.meteorLeft = cap::kWorldChannels;
                s.meteorAge = 0;
                s.meteorBar = bar;
            }
        }
    } else if (s.meteorLeft && sub % kMeteorGap == kMinHitGap) {   // the next strip, between the stars
        if (out.n < out.cap)
            out.hits[out.n++] = WorldHit{(uint8_t)(cap::kWorldChannels - s.meteorLeft), kMeteorVel, 127, kMeteorRank};
        out.mischiefFired = 1;
        --s.meteorLeft;
    }

    // TENSION: the stars ahead, in the next sector. PHASE: the line's place in the cycle. SPREAD: the strips this
    // sector's stars span.
    out.readings[0] = s.tension;
    // < 2^29: 32-bit
    out.readings[1] = (uint16_t)((((uint32_t)s.at * cap::kTicksPerStep + sub) << 16) / (cycle * cap::kTicksPerStep));
    out.readings[2] = s.spread;
    ++s.t;
    if (sub == cap::kTicksPerStep - 1) s.at = (uint16_t)((s.at + 1u) % cycle);
}

}   // namespace

int skies() { return kSkies; }
const SkyRow& skyRow(int sky) { return kSkyRows[sky < 0 ? 0 : sky >= kSkies ? kSkies - 1 : sky]; }
const Star* sectorStars(int sky, int sector, int& n, int* first) {
    const SkyRow& row = skyRow(sky);
    if (sector < 0 || sector >= row.sectors) sector = 0;
    const int a = kSectorStart[row.first + sector], b = kSectorStart[row.first + sector + 1];
    n = b - a;
    if (first) *first = a;
    return kStars + a;
}
int skyOf(uint8_t k) { return k * kSkies / 128; }
int stepsPerSector(uint8_t k) { return kSteps[k * kSpeeds / 128]; }
int cycleSteps(const uint8_t* knobs) { return sectors(skyOf(knobs[kSky])) * stepsPerSector(knobs[kSpeed]); }
int tiltCentre(uint8_t k) { return ((int)k - 64) * kTiltMax / 63; }
uint8_t limitMag(uint8_t k) { return (uint8_t)(kMag1 + k * kMagSpan / 127); }
int channelOf(int lat, int centre) {
    const int d = lat - (centre - kStrip / 2);
    if (d < 0 || d >= kStrip) return -1;
    return cap::kWorldChannels - 1 - d * cap::kWorldChannels / kStrip;
}
uint8_t rankOf(uint8_t mag, uint8_t limit) {
    if (mag <= kMag1) return 0;
    const int r = ((int)mag - kMag1) * cap::kRanks / ((int)limit - kMag1 + 1);
    return (uint8_t)(r >= cap::kRanks ? cap::kRanks - 1 : r);
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kSkyName[kSkies] = {"ZODIAC", "LODGES", "NAKSHATRAS"};
    static constexpr const char* kSpeedName[kSpeeds] = {"1/2", "1/4", "1/8", "1/16"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kSky: return {(uint8_t)skyOf(v), 0, kSkyName[skyOf(v)]};
        case kSpeed: {
            const int i = v * kSpeeds / 128;
            return {(uint8_t)i, 0, kSpeedName[i]};
        }
        case kTilt: return {(uint8_t)(tiltCentre(v) - tiltCentre(0)), (int16_t)tiltCentre(v)};
        default: return {(uint8_t)(limitMag(v) - kMag1), v};
    }
}

const WorldDesc kDesc = {
    core::unit::Constellation,
    "Constellation",
    {{"SKY", 0}, {"SPEED", 48}, {"TILT", 64}, {"LIMIT", 70}},
    cap::kWorldChannels,
    {"STRIP 1", "STRIP 2", "STRIP 3", "STRIP 4", "STRIP 5", "STRIP 6", "STRIP 7", "STRIP 8"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Deaf,
    3,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Zodiac", {0, 48, 64, 70}},
    {"Lodges", {64, 80, 64, 76}},
    {"Nakshatras", {110, 80, 64, 76}},
    {"Long Night", {0, 0, 80, 88}},
};

}   // namespace constellation
}   // namespace worlds
