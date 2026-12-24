#include "worlds/Switchyard.h"

#if DBOY_RIDE
#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace switchyard {
namespace {

constexpr int kStep = cap::kTicksPerStep, kBeat = (int)kTicksPerBeat, kBeatSteps = cap::kStepsPerBeat;
constexpr int kSpare = kBeat * 2 / 5;                 // ticks: a door due sooner than this is left alone, its step may have been read
constexpr int kLateCut = kBeat / 7;                   // ... and one due sooner than this plays whole when CUT is turned: the next one is cut
constexpr uint8_t kLike[] = {0xAA, 0x54};             // a bit a door: 2 4 6 8 carry the backbeat, 3 5 7 the rest
constexpr uint8_t kPair[] = {0x31, 0x42, 0x51, 0x62, 0x71, 0x64, 0x53, 0x73, 0x75};   // the swaps of like doors: door | door << 4
constexpr int kLikePairs = sizeof kPair;
constexpr int kTries = 2 * kLikePairs;
constexpr uint8_t kStride[] = {1, 2, 4, 5, 7, 8};     // each walks through all of them
constexpr uint8_t kLeads[] = {6, 2, 4};               // TURNED: only trams that run up to a backbeat, in this order (door 7 first)
constexpr uint8_t kHomes[] = {1, 2, 4, 8, 0};         // HOME's stops: every so many rounds, 0 never
constexpr uint8_t kCuts[] = {kBeatSteps, 2, 1, 0};    // CUT's: steps, 0 half a step
constexpr uint8_t kStops[kKnobs] = {kPairs + 1, sizeof kLeads + 1, sizeof kCuts, sizeof kHomes};
constexpr int kRest = 2;                              // rounds played as written after HOME is pressed
constexpr int kLongestHome = 8;                       // rounds: the largest of kHomes
enum : uint8_t { kPurposePick = 1, kPurposeStray };

uint32_t swapped(uint32_t o, int a, int b) {
    const uint32_t x = (uint32_t)(tramAt(o, a) ^ tramAt(o, b));
    return o ^ x << 4 * a ^ x << 4 * b;
}

void leaves(State& s, uint8_t doors) {   // what stands in them now is seen to go (the face)
    if (s.movedAgo) {
        s.was = s.order;
        s.wasTails = s.tails;
        s.moved = 0;
        s.movedAgo = 0;
    }
    s.moved |= doors;
}

void swap(State& s, int a, int b, bool ahead) {
    const uint8_t both = (uint8_t)(1u << a | 1u << b);
    leaves(s, both);
    s.order = swapped(s.order, a, b);
    ++s.swaps;
    s.byHand &= (uint8_t)~both;
    s.ahead = (uint8_t)(ahead ? s.ahead | both : s.ahead & ~both);
}

// Whoever is out of place goes home, as far as both doors are free (`ok`), `most` swaps at most
void goHome(State& s, uint8_t ok, int most = kDoors) {
    for (bool go = true; go && most;) {
        go = false;
        for (int d = 0; d < kDoors && most; ++d) {
            const int e = tramAt(s.order, d);
            if (e == d || !(ok >> d & 1) || !(ok >> e & 1)) continue;
            swap(s, d, e, false);
            go = true;
            --most;
        }
    }
}

// How much an order was heard before: the more, the fewer rounds ago
int stale(const State& s, uint32_t order) {
    for (int n = kPast; n > 0; --n) if (s.past[(uint32_t)(s.atPast + n - 1) % kPast] == order) return n;
    return 0;
}

// The trams that stand on another beat of the bar than their own: a swap that puts none there is hard to hear (2 for 6)
int heardOut(uint32_t order) {
    const uint32_t x = (order ^ kHomeOrder) & 0x33333333u;
    return __builtin_popcount((x | x >> 1) & 0x11111111u);
}

// The best swaps between free doors (`ok`), at most `most`, no door twice: what is heard, and an order that is new or was heard longest ago. Every pair of like
// doors opens two tries, and the dice say in what order the others follow. `soon`: the door that plays now, the sooner the pair is heard the better (-1: any).
int choose(const State& s, uint32_t dice, uint8_t ok, int most, int soon, uint8_t pair[kPairs]) {
    int top = INT32_MIN, found = 0;
    for (int t = 0; t < (most > 1 ? kTries : kLikePairs); ++t) {
        const int stride = kStride[(dice + (uint32_t)t / kLikePairs) % sizeof kStride];
        uint32_t order = s.order;
        uint8_t left = ok, now[kPairs] = {};
        int n = 0, w = (int)(core::nth(dice, (uint32_t)t + 1) >> 27);
        for (int i = 0, at = t % kLikePairs; i < kLikePairs && n < most; ++i, at = (at + stride) % kLikePairs) {
            const int a = kPair[at] & 7, b = kPair[at] >> 4;
            const uint8_t both = (uint8_t)(1u << a | 1u << b);
            if ((left & both) != both) continue;
            left &= (uint8_t)~both;
            order = swapped(order, a, b);
            now[n++] = kPair[at];
            const int p = (a - soon) & 7, q = (b - soon) & 7;
            if (soon >= 0) w -= 8 * (p < q ? p : q);
        }
        w += 60 * heardOut(order) - 20 * stale(s, order);
        if (!n || w <= top) continue;
        top = w;
        found = n;
        memcpy(pair, now, sizeof now);
    }
    return found;
}

void turnTails(State& s, int playing) {   // the tram that is out keeps the way it came out
    const uint8_t turns = (uint8_t)((s.tails ^ s.turned) & ~(1u << playing));
    if (!turns) return;
    leaves(s, turns);
    s.tails ^= turns;
}

uint8_t heldDoors(const Hand* h) {
    uint8_t doors = 0;
    if (h && h->let == Hand::kHeld) for (int i = 0; i < h->count(); ++i) doors |= (uint8_t)(1u << h->key(i));
    return doors;
}

uint16_t holdOf(const Hand& h) { return (uint16_t)(h.from / kStep << 1 | 1); }   // names a hold, by the line it began on

// This round's pairs
DBOY_COLD void deal(State& s, const WorldIn& in, int beat, WorldOut& out) {
    memset(s.pair, 0, sizeof s.pair);
    const int n = choose(s, core::rnd(in.seed, (uint8_t)beat, s.swaps, kPurposePick), 0xff, s.knob[kShunt], -1, s.pair);
    uint8_t left = (uint8_t)~1u;
    for (int i = 0; i < n; ++i) left &= (uint8_t)~(1u << (s.pair[i] & 7) | 1u << (s.pair[i] >> 4));
    for (int i = 0; i < n; ++i) {   // MISCHIEF: this pair crosses the backbeat (by the tick, so a loop is not the same twice)
        const uint32_t stray = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeStray);
        const int a = s.pair[i] & 7, was = s.pair[i] >> 4;
        uint32_t across = kLike[a & 1] & left;
        if ((stray >> 25) >= in.mischief || !across) continue;
        for (uint32_t k = core::below(core::nth(stray, 1), (uint32_t)__builtin_popcount(across)); k--;) across &= across - 1;
        const int b = __builtin_ctz(across);
        s.pair[i] = (uint8_t)(a < b ? a | b << 4 : b | a << 4);
        left = (uint8_t)((left & ~(1u << b)) | 1u << was);
        out.mischiefFired = 1;
    }
}

// At the start of each beat but the first. Door `beat` plays now, `done` doors have had their turn in the round that is ending or has just ended.
DBOY_COLD void yard(State& s, const WorldIn& in, int beat, WorldOut& out) {
    const int done = beat ? beat : kDoors, next = beat ? s.round + 1 : s.round;   // `next`: the round a swap made now is for
    const uint8_t quiet = (uint8_t)~(1u << beat | heldDoors(in.hand) | (s.byHand & s.unheard));   // (a swap by hand stands until it was heard)
    if (done == 1) deal(s, in, beat, out);
    if (homeRound(s, s.round)) goHome(s, (uint8_t)(quiet & ~s.ahead));               // everyone is due home: whoever is not, goes as soon as the door is free
    if (homeRound(s, next)) goHome(s, (uint8_t)(quiet & ((1u << done) - 1)));        // the round before: each goes home after its turn
    else if (!s.knob[kShunt]) goHome(s, (uint8_t)(quiet & ~s.byHand));
    else for (int i = 0; i < s.knob[kShunt]; ++i) {
        const int a = s.pair[i] & 7, b = s.pair[i] >> 4;
        if (s.pair[i] && b + 1 == done && (quiet >> a & quiet >> b & 1)) swap(s, a, b, beat != 0);   // both have had their turn
    }
}

// The doors that have time for a move now: not one that plays, nor the next with its step about to be read
uint8_t freeNow(const Hand* h, int beat, int sub) {
    uint8_t ok = (uint8_t)~(1u << beat | heldDoors(h));
    if (kBeat - sub <= kSpare) ok &= (uint8_t)~(1u << (beat + 1) % kDoors);
    return ok;
}

DBOY_COLD void turn(State& s, int n, int beat, uint8_t ok) {   // the next that can still turn, turns first
    for (int have; (have = __builtin_popcount(s.turned)) != n;) {
        int pick = -1, near = 2 * kDoors;
        for (const uint8_t d : kLeads) {
            if ((s.turned >> d & 1) == (have < n)) continue;
            const int away = ((d - beat + kDoors - 1) & (kDoors - 1)) + (ok >> d & 1 ? 0 : kDoors);
            if (away < near) { near = away; pick = d; }
        }
        s.turned ^= (uint8_t)(1u << pick);
    }
    turnTails(s, beat);
}

// Two trams swap now, by the hand: the best that are free, the sooner heard the better, or (`key`: SWAP) the two whose doors are held
DBOY_COLD void swapNow(State& s, const WorldIn& in, int beat, int sub, bool key) {
    uint8_t q[kPairs];
    int a, b;
    if (key && __builtin_popcount(heldDoors(in.hand)) == 2) {   // count-ok: two doors
        a = in.hand->key(0);
        b = in.hand->key(1);
        s.crossed = s.crossed == holdOf(*in.hand) ? (uint16_t)0 : holdOf(*in.hand);
    } else {
        const uint8_t ok = freeNow(in.hand, beat, sub), still = s.movedAgo ? ok : (uint8_t)(ok & ~s.moved);   // (not the pair that swapped on this very line, back again)
        if (!choose(s, core::rnd(in.seed, kDoors, s.swaps, kPurposePick), still, 1, beat, q)) return;
        a = q[0] & 7;
        b = q[0] >> 4;
    }
    swap(s, a, b, false);
    const uint8_t both = (uint8_t)(1u << a | 1u << b);
    s.byHand |= both;
    s.unheard |= both;
}

// Everyone home as soon as their door is free, and home for two rounds
DBOY_COLD void homeNow(State& s, uint8_t ok, int beat) {
    s.rest = (uint16_t)(s.round + (beat == kDoors - 1));
    s.since = (uint16_t)(s.rest + kRest);
    s.byHand = s.ahead = 0;
    memset(s.pair, 0, sizeof s.pair);
    goHome(s, ok);
}

// A knob moved: it answers now, on the first door that has the time
DBOY_COLD void knobs(State& s, const WorldIn& in, int beat, int sub) {
    for (int k = 0; k < kKnobs; ++k) {
        const int v = stopAt(k, in.knobs[k]), was = s.knob[k];
        if (v == was) continue;
        s.knob[k] = (uint8_t)v;
        const uint8_t ok = freeNow(in.hand, beat, sub);
        switch (k) {
            case kShunt:
                if (v < was) goHome(s, ok, was - v);
                else swapNow(s, in, beat, sub, false);
                break;
            case kTurned: turn(s, v, beat, ok); break;
            case kCut:   // (a held door's pieces are the new length already)
                if (v && !heldDoors(in.hand)) s.tryCut = (uint8_t)((beat + (kBeat - sub < kLateCut ? 2 : 1)) % kDoors);
                break;
            default:
                s.since = s.round;
                s.rest = kNever;
                if (kHomes[v] == 1) goHome(s, ok);
        }
    }
}

void reset(void* st, uint32_t, const uint8_t* k) {
    State& s = *static_cast<State*>(st);
    memset(&s, 0, sizeof s);
    s.order = kHomeOrder;
    s.from = s.tryCut = s.movedAgo = kNone;
    s.rest = kNever;
    for (int i = 0; i < kKnobs; ++i) s.knob[i] = (uint8_t)stopAt(i, k[i]);
    s.tails = s.turned = turnedBy(s.knob[kTurned]);
}

// PLAY or a new Ground: its first swaps are made at once and heard from the second beat, or a song of two-bar Grounds would never have any
DBOY_COLD void begin(State& s, const WorldIn& in, WorldOut& out) {
    s.from = (uint8_t)(in.tick / kStep % kRideSteps);
    s.now = 0;
    if (homeRound(s, 0)) return;
    deal(s, in, 0, out);
    for (int i = 0; i < s.knob[kShunt]; ++i) if (s.pair[i]) swap(s, s.pair[i] & 7, s.pair[i] >> 4, false);
    s.movedAgo = kNone;
}

void keep(State& s) {   // the order this round is heard in
    s.past[s.atPast] = s.order;
    s.atPast = (uint8_t)((s.atPast + 1) % kPast);
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    if (s.movedAgo < kNone) ++s.movedAgo;
    ++s.now;
    if (in.tick % kStep == 0) {
        const bool first = s.from == kNone;
        if (first) { begin(s, in, out); keep(s); }
        const int beat = doorAt(s, in.tick), sub = (int)(in.tick % kTicksPerBeat);
        if (!sub && !first) {
            if (!beat) {
                ++s.round;
                s.now = 0;
                s.ahead = 0;
                if ((int16_t)(s.round - s.since) >= 2 * kLongestHome) s.since = (uint16_t)(s.since + kLongestHome);   // (so the count can go round)
            }
            if (((beat - 1) & (kDoors - 1)) == s.tryCut) s.tryCut = kNone;
            yard(s, in, beat, out);
            turnTails(s, beat);
            s.unheard &= (uint8_t)~(1u << beat);
            if (!beat) keep(s);
        }
        bool turnedOne = false;
        for (int k = 0; k < kKnobs; ++k) turnedOne |= stopAt(k, in.knobs[k]) != s.knob[k];
        if (turnedOne) knobs(s, in, beat, sub);
    }
    if (in.pressed) {
        const int beat = doorAt(s, in.tick), sub = (int)(in.tick % kTicksPerBeat);
        if (in.pressed & 1) swapNow(s, in, beat, sub, true);
        if (in.pressed & 2) homeNow(s, freeNow(in.hand, beat, sub), beat);
    }
    out.readings[0] = (uint16_t)(awayFrom(s.order) * (UINT16_MAX / kDoors));
}

int cutOf(const State& s, int door) {   // the piece of door `door`'s beat that plays again and again, in steps; 0: half a step
    const bool last = door == kDoors - 1 && homeEvery(s.knob[kHome]) > 1 && homeRound(s, s.round + 1) && !homeRound(s, s.round);   // the last beat before everyone is home
    return last || door == s.tryCut ? kCuts[s.knob[kCut] % sizeof kCuts] : kBeatSteps;
}
int ticksOf(int cut) { return cut ? cut * kStep : kStep / 2; }
int turnOf(const State& s) { const int cut = kCuts[s.knob[kCut] % sizeof kCuts]; return cut ? cut * kStep : kStep; }   // a held door's turn: a piece, or the step it plays twice

// The tick a hold is over on: whole turns, one at least
Tick overOn(const State& s, const Hand& h) {
    if (h.let == Hand::kHeld) return Hand::kHeld;
    const int turn = turnOf(s), held = (int)(h.let - h.from);
    return h.from + (Tick)(held <= turn ? turn : (held + turn - 1) / turn * turn);
}

uint16_t ride(const void* st, const WorldIn& in) {
    const State& s = *static_cast<const State*>(st);
    if (s.from == kNone && !in.hand) return 0;
    const Heard p = heard(s, in.hand, in.tick);
    const int piece = p.piece < kStep ? 1 : p.piece / kStep, gone = p.into / kStep % piece;
    const bool back = s.tails >> p.door & 1;
    const int step = p.tram * kBeatSteps + (back ? piece - 1 - gone : gone), clock = doorAt(s, in.tick) * kBeatSteps + (int)(in.tick / kStep % kBeatSteps);
    const int begins = p.held && !gone && piece < kBeatSteps ? piece : 0;
    return (uint16_t)(((step - clock) & kRideStep) | (back ? kRideBack : 0) | (p.piece < kStep ? kRideTwice : 0) | begins << kRideHeldAt);
}

// A door's light: on while its tram is home, turned over as its beat begins. SWAP's goes out for a moment when two have swapped; HOME's is on while somebody is away
uint16_t lights(const void* st, const WorldIn& in) {
    const State& s = *static_cast<const State*>(st);
    if (s.from == kNone) return 0;
    const Heard p = heard(s, in.hand, in.tick);
    uint16_t bits = 0;
    for (int d = 0; d < kDoors; ++d) if (tramAt(s.order, d) == d) bits |= (uint16_t)(1u << d);
    if (p.into % (p.piece < kStep ? kStep : p.piece) < (p.piece < kBeat / 2 ? kStep / 2 : kStep)) bits ^= (uint16_t)(1u << p.door);
    if (s.movedAgo > kStep) bits |= 1u << kSwapKey;
    if (awayFrom(s.order)) bits |= 1u << kHomeKey;
    return bits;
}

constexpr const char* kShuntName[] = {"OFF", "1 PAIR", "2 PAIRS", "3 PAIRS"};
constexpr const char* kTurnedName[] = {"NONE", "1 OF 8", "2 OF 8", "3 OF 8"};
constexpr const char* kCutName[] = {"1 BEAT", "1/8", "1/16", "1/32"};
constexpr const char* kHomeName[] = {"ALWAYS", "4 BARS", "8 BARS", "16 BARS", "NEVER"};
constexpr const char* const* kNames[kKnobs] = {kShuntName, kTurnedName, kCutName, kHomeName};
KnobStop stop(const uint8_t* k, int knob) {
    const int at = stopAt(knob, k[knob]);
    return {(uint8_t)at, (int16_t)at, kNames[knob][at]};
}

}   // namespace

int stopAt(int knob, uint8_t v) { return (v & 127) * kStops[knob] >> 7; }
int homeEvery(int stop) { return kHomes[(uint32_t)stop % sizeof kHomes]; }
uint8_t turnedBy(int stop) {
    uint8_t t = 0;
    for (int i = 0; i < stop; ++i) t |= (uint8_t)(1u << kLeads[i]);
    return t;
}
bool handPlays(const State& s, const Hand* h, Tick t) { return h && h->keys && t >= h->from && t < overOn(s, *h); }
int tramIn(const State& s, const Hand* h, int d) {
    if (h && s.crossed == holdOf(*h)) d = d == h->key(0) ? h->key(1) : d == h->key(1) ? h->key(0) : d;
    return tramAt(s.order, d);
}
Heard heard(const State& s, const Hand* h, Tick t) {
    if (handPlays(s, h, t)) {
        const int turn = turnOf(s), gone = (int)(t - h->from), n = h->count(), door = h->key(gone / turn % n);
        return {door, tramIn(s, h, door), true, ticksOf(kCuts[s.knob[kCut] % sizeof kCuts]), gone % turn, n > 1 ? gone % turn : gone};
    }
    const int door = doorAt(s, t), into = (int)(t % kTicksPerBeat);
    const bool after = h && h->keys && h->from <= t && t - overOn(s, *h) < (Tick)into;
    return {door, tramAt(s.order, door), false, ticksOf(cutOf(s, door)), into, after ? (int)(t - overOn(s, *h)) : into};
}

int awayFrom(uint32_t order) {
    int n = 0;
    for (uint32_t x = order ^ kHomeOrder; x; x >>= 4) n += (x & 15) != 0;   // count-ok: a nibble
    return n;
}

bool homeRound(const State& s, int round) {
    const int h = homeEvery(s.knob[kHome]);
    return h == 1 || (s.rest != kNever && (uint16_t)(round - s.rest) < kRest) || (h && ((uint16_t)(round - s.since) & (h - 1)) == h - 1);
}

int doorAt(const State& s, Tick t) { return s.from == kNone ? 0 : (int)((t / kStep - s.from) % kRideSteps / kBeatSteps); }

const WorldPreset kPreset[kPresets] = {
    {"Last Tram", {80, 0, 48, 64}},
    {"Shift Change", {112, 48, 80, 38}},
    {"Tail First", {48, 112, 48, 38}},
    {"Night Line", {112, 80, 112, 115}},
};

const char* why(const uint8_t*, uint8_t channel, uint8_t) { return channel == kNoChannel ? nullptr : "MAKES NO HITS"; }   // (a lane that plays it, where one that rides it plays its own)

const WorldDesc kDesc = {
    core::unit::Switchyard, "Switchyard",
    {{"SHUNT", 80}, {"TURNED", 0}, {"CUT", 48}, {"HOME", 64}},
    0, {}, {"AWAY"}, sizeof(State), reset, tick, draw, face,
    kPreset, kPresets, Ear::Deaf, 0, stop, 0, why, ride, lights,
};

}   // namespace switchyard
}   // namespace worlds
#endif
