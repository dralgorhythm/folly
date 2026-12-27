// Ringing kernel. RingingFace.cpp draws it.
//
// row[p] is the bell in place p. Bells strike in place order, one every RATE; after each row the method swaps every
// pair of neighbours it does not hold in place (place notation: "x" swaps every pair, "14" keeps places 1 and 4). A
// lead of changes repeats until the row comes home to rounds: the plain course.
//
// The methods, for w working bells:
//   Plain Hunt   even w: x.1w repeated     odd w: w.1 repeated            lead 2w rows (the course is one lead)
//   Plain Bob    Plain Hunt with the lead end 12 (even) or 12w (odd)      Minimus 24, Doubles 40, Minor 60, Major 112
//   Grandsire    3.1.w.1.w.1 ... (odd w)                                  Doubles 30, Triples 70
//   Stedman      3.1.w.3.1.3.1.3.w.1.3.1 (odd w)                          Doubles 60, Triples 84
// Grandsire and Stedman need an odd number: on an even BELLS the back bell covers, ringing last in every row.
//
// A heard hit calls a bob at the next call; MISCHIEF calls at random, and clips a strike by up to three ticks, given
// back on the next.
//
// Rank is where a hit falls in the bar (beat 0, 8th 1, 16th 2, else 3). Velocity is the bell's weight, plus an accent
// on the handstroke's lead.
#include "worlds/Ringing.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace ringing {
namespace {

enum Purpose : uint8_t { kPurposeCall = 1, kPurposeClip = 2 };

// RATE, slow to fast. OPEN leaves a whole strike's rest before every handstroke row, as towers do, which pulls the row
// against the bar.
struct Rate {
    uint8_t strike, open;
};
constexpr Rate kRates[] = {{kTicksPerBeat, 0},     {kTicksPerBeat / 2, 1},  {kTicksPerBeat / 2, 0},
                           {kTicksPerBeat / 3, 0}, {cap::kTicksPerStep, 1}, {cap::kTicksPerStep, 0},
                           {kTicksPerBeat / 6, 0}};
constexpr int kRateCount = sizeof(kRates) / sizeof(kRates[0]);
constexpr int kTaps = 2;
constexpr int kBellsCount = kMaxBells - kMinBells + 1;
constexpr int kClipMax = 3;   // ticks a clipped strike moves
// strikes stay the host's gap apart
static_assert(kTicksPerBeat / 6 - 2 * kClipMax >= (int)kMinHitGap,
              "a clip never brings two strikes closer than the host's gap");
// MISCHIEF chances, of 65536 per decision, times the knob: at the top a call at 1 lead end in 2, a clip 1 in 8
constexpr uint32_t kCallScale = 258, kClipScale = 64;
constexpr uint8_t kFloor = 6;   // a heard hit quieter than this calls nothing
constexpr uint8_t kVelBase = 84, kVelWeight = 4, kVelHand = 12;

bool isRounds(const State& s) {
    for (int p = 0; p < s.n; ++p)
        if (s.row[p] != p) return false;
    return true;
}

void measure(State& s) {   // TENSION: inversions over their most. SPREAD: the bells' distance from home over its most
    const int w = s.w;
    uint32_t inv = 0, disp = 0;
    for (int i = 0; i < w; ++i) {
        for (int j = i + 1; j < w; ++j) inv += s.row[i] > s.row[j];
        disp += (uint32_t)(s.row[i] > i ? s.row[i] - i : i - s.row[i]);
    }
    const uint32_t maxInv = (uint32_t)(w * (w - 1) / 2), maxDisp = (uint32_t)(w * w / 2);
    s.tension = (uint16_t)(maxInv ? inv * 65535 / maxInv : 0);
    s.spread = (uint16_t)(maxDisp ? (disp > maxDisp ? maxDisp : disp) * 65535 / maxDisp : 0);
}

void rounds(State& s, uint8_t n, uint8_t m) {   // start again from rounds
    for (int p = 0; p < kMaxBells; ++p) s.row[p] = s.leadHead[p] = (uint8_t)p;
    s.n = n;
    s.method = m;
    s.w = working(m, n);
    s.place = s.change = 0;
    s.call = s.conducted = 0;
    s.rowInCourse = 0;
    s.course = courseRows(m, s.w);
    s.tension = s.spread = 0;
}

// The row has rung: latch METHOD and BELLS, make the next change and its call, and keep the course's count.
void endRow(State& s, const WorldIn& in, WorldOut& out) {
    const uint8_t m = methodOf(in.knobs[kMethod]), n = bellsOf(in.knobs[kBells]);
    if (n != s.n) {
        rounds(s, n, m);
        return;
    }
    if (m != s.method) {   // a new method starts a lead from the row it finds
        s.method = m;
        s.w = working(m, n);
        s.change = 0;
        s.call = 0;
        memcpy(s.leadHead, s.row, sizeof s.row);
        s.course = courseRows(m, s.w);
        s.rowInCourse = 0;
    }
    if (s.change == callAt(s.method, s.w)) {
        uint8_t c = s.conducted ? kBobCall : kPlain;
        s.conducted = 0;
        if (in.mischief) {
            const uint32_t r = core::rnd(in.seed, 0, in.tick, kPurposeCall);
            if ((r & 0xFFFF) < in.mischief * kCallScale) {
                c = (r >> 16) & 3 ? kBobCall : kSingle;   // bobs three times as often as singles
                out.mischiefFired = 1;
            }
        }
        s.call = c;
    }
    apply(s.row, s.w, placesMade(s.method, s.w, s.change, s.call));
    if (++s.change >= leadLength(s.method, s.w)) {
        s.change = 0;
        s.lastCall = s.call;
        s.call = 0;
        memcpy(s.leadHead, s.row, sizeof s.row);
    }
    if (isRounds(s)) s.rowInCourse = 0;
    else if (s.rowInCourse < 65535) ++s.rowInCourse;
    s.place = 0;
    measure(s);
}

void reset(void* st, uint32_t, const uint8_t* k) {
    State& s = *static_cast<State*>(st);
    s = State{};
    rounds(s, bellsOf(k[kBells]), methodOf(k[kMethod]));
    s.hand = 1;
    s.age = 255;
}

uint8_t rankAt(Tick t) {
    const Tick b = t % kTicksPerBar;
    return b % kTicksPerBeat == 0 ? 0 : b % (kTicksPerBeat / 2) == 0 ? 1 : b % cap::kTicksPerStep == 0 ? 2 : 3;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const uint8_t* k = in.knobs;
    if (s.age < 255) ++s.age;
    for (int h = 0; h < in.nHeard && in.heard; ++h)
        if (in.heard[h].vel >= kFloor) s.conducted = 1;
    if (s.wait) --s.wait;
    if (!s.wait) {
        const uint8_t place = s.place < s.n ? s.place : 0;
        const uint8_t bell = s.row[place] < kMaxBells ? s.row[place] : 0;
        const uint8_t vel = (uint8_t)(kVelBase + kVelWeight * bell + (s.hand && place == 0 ? kVelHand : 0));
        if (out.n < out.cap)
            out.hits[out.n++] = tapOf(k[kTap]) == kTapPlace
                ? WorldHit{place, vel, bell, rankAt(in.tick)}
                : WorldHit{bell, vel, (uint8_t)(s.n > 1 ? place * 127 / (s.n - 1) : 0), rankAt(in.tick)};
        s.lastBell = bell;
        s.age = 0;
        const uint32_t strike = strikeTicks(k[kRate]);
        int32_t next = (int32_t)strike + s.hold;
        s.hold = 0;
        if (in.mischief) {
            const uint32_t r = core::rnd(in.seed, 0, in.tick, kPurposeClip);
            if ((r & 0xFFFF) < in.mischief * kClipScale) {
                const int d = 1 + (int)((r >> 16) % kClipMax);
                const int sign = (r >> 20) & 1 ? 1 : -1;
                next += sign * d;
                s.hold = (int8_t)(-sign * d);
                out.mischiefFired = 1;
            }
        }
        if (++s.place >= s.n) {
            const bool backstroke = !s.hand;
            s.hand ^= 1;
            endRow(s, in, out);
            if (backstroke) next += (int32_t)gapTicks(k[kRate]);
        }
        s.wait = (uint16_t)next;
    }
    out.readings[0] = s.tension;
    // PHASE counts strikes rung, so the row home to rounds reads 0 from the row end that made it through its first
    // strike.
    const uint32_t len = (uint32_t)s.course * s.n, at = (uint32_t)s.rowInCourse * s.n + (s.place ? s.place - 1 : 0);
    out.readings[1] = (uint16_t)(len && at < len ? (uint64_t)at * 65535 / len : 65535);
    out.readings[2] = s.spread;
}

}   // namespace

uint8_t methodOf(uint8_t k) { return (uint8_t)(k * kMethods / 128); }
uint8_t bellsOf(uint8_t k) { return (uint8_t)(kMinBells + k * kBellsCount / 128); }
uint8_t working(uint8_t m, uint8_t n) { return (m == kGrandsire || m == kStedman) && !(n & 1) ? n - 1 : n; }
uint32_t strikeTicks(uint8_t k) { return kRates[k * kRateCount / 128].strike; }
uint32_t gapTicks(uint8_t k) {
    const Rate& r = kRates[k * kRateCount / 128];
    return r.open ? r.strike : 0;
}
uint8_t tapOf(uint8_t k) { return (uint8_t)(k * kTaps / 128); }

uint8_t leadLength(uint8_t m, uint8_t w) {
    constexpr uint8_t kStedmanLead = 12;   // two sixes
    return m == kStedman ? kStedmanLead : (uint8_t)(2 * w);
}

uint8_t callAt(uint8_t m, uint8_t w) {
    constexpr uint8_t kStedmanSixEnd = 8;   // the second six end
    return m == kStedman ? kStedmanSixEnd : m == kGrandsire ? leadLength(m, w) - 2 : leadLength(m, w) - 1;
}

uint8_t placesMade(uint8_t m, uint8_t w, uint8_t c, uint8_t call) {
    const uint8_t top = (uint8_t)(1u << (w - 1)), third = 1u << 2;
    const bool odd = w & 1;
    const uint8_t last = leadLength(m, w) - 1;
    switch (m) {
        case kGrandsire:   // a bob makes 3rds at the change before the lead end, a single 123 at the end too
            if (call && c == last - 1) return third;
            if (call == kSingle && c == last) return 0x07;
            return c == 0 ? third : c & 1 ? 1 : top;
        case kStedman: {   // at the second six end a bob makes w-2, a single (and Doubles' only call) w-2, w-1, w
            static constexpr uint8_t kSix[] = {3, 1, 0, 3, 1, 3, 1, 3, 0, 1, 3, 1};   // 0: w
            if (call && c == callAt(m, w) && w >= 5)
                return call == kBobCall && w >= 7 ? (uint8_t)(1u << (w - 3))
                                                  : (uint8_t)(1u << (w - 3) | 1u << (w - 2) | top);
            const uint8_t pn = kSix[c % sizeof kSix];
            return pn ? (uint8_t)(1u << (pn - 1)) : top;
        }
        default: {   // Plain Hunt and Plain Bob; a call at the lead end: bob 14 (14w), single 1234 (123, 123w from 7)
            if (c == last && w >= kMinBells) {
                if (call == kBobCall) return (uint8_t)(0x09 | (odd ? top : 0));
                if (call == kSingle) return odd ? (uint8_t)(0x07 | (w >= 7 ? top : 0)) : 0x0F;
                if (m == kBob) return (uint8_t)(0x03 | (odd ? top : 0));
            }
            return odd ? (c & 1 ? 1 : top) : (c & 1 ? (uint8_t)(1 | top) : 0);
        }
    }
}

void apply(uint8_t* row, uint8_t w, uint8_t made) {
    for (int i = 0; i + 1 < w;) {
        if ((made >> i & 1) || (made >> (i + 1) & 1)) {
            ++i;
            continue;
        }
        const uint8_t t = row[i];
        row[i] = row[i + 1];
        row[i + 1] = t;
        i += 2;
    }
}

uint16_t courseRows(uint8_t m, uint8_t w) {   // a plain lead's lead head, and the order of that permutation
    uint8_t row[kMaxBells];
    for (int p = 0; p < kMaxBells; ++p) row[p] = (uint8_t)p;
    const uint8_t len = leadLength(m, w);
    for (uint8_t c = 0; c < len; ++c) apply(row, w, placesMade(m, w, c, kPlain));
    uint32_t order = 1;
    uint8_t seen = 0;
    for (int i = 0; i < w; ++i) {
        if (seen >> i & 1) continue;
        uint32_t cyc = 0;
        for (int j = i; !(seen >> j & 1); j = row[j]) {
            seen |= (uint8_t)(1u << j);
            ++cyc;
        }
        uint32_t a = order, b = cyc;
        while (b) {
            const uint32_t t = a % b;
            a = b;
            b = t;
        }
        order = order / a * cyc;
    }
    return (uint16_t)(order * len);
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kMethodName[kMethods] = {"PLAIN HUNT", "PLAIN BOB", "GRANDSIRE", "STEDMAN"};
    static constexpr const char* kRateName[kRateCount] = {"1/4",       "1/8 OPEN", "1/8",  "1/8T",
                                                          "1/16 OPEN", "1/16",     "1/16T"};
    const uint8_t v = knobs[knob];
    switch (knob) {
        case kMethod: return {methodOf(v), 0, kMethodName[methodOf(v)]};
        case kBells: return {(uint8_t)(bellsOf(v) - kMinBells), bellsOf(v)};
        case kRate: {
            const int i = v * kRateCount / 128;
            return {(uint8_t)i, 0, kRateName[i]};
        }
        default: return {tapOf(v), 0, tapOf(v) == kTapPlace ? "PLACES" : "BELLS"};
    }
}

const WorldDesc kDesc = {
    core::unit::Ringing,
    "Ringing",
    {{"METHOD", 40}, {"BELLS", 120}, {"RATE", 100}, {"TAP", 0}},
    kMaxBells,
    // the bell (1 the treble) with TAP on BELLS, the place (1 the lead) on PLACES
    {"1", "2", "3", "4", "5", "6", "7", "8"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Listens,
    0,
    stop,
};

const WorldPreset kPreset[kPresets] = {
    {"Evensong", {40, 120, 100, 0}},   // Plain Bob Major: a row every half bar, 56 bars home
    {"Village peal", {72, 64, 28, 0}},   // Grandsire Doubles on six: 13 strikes against the bar's 8
    {"Wedding", {110, 120, 118, 0}},   // Stedman Triples on eight
    {"Tolling", {0, 30, 46, 100}},   // Plain Hunt on five: five against four
};

}   // namespace ringing
}   // namespace worlds
