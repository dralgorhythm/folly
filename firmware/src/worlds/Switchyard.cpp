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
constexpr uint8_t kPair[] = {0x31, 0x42, 0x51, 0x62, 0x71, 0x64, 0x53, 0x73, 0x75};   // the swaps of like doors: door | door << 4 (a pair, everywhere here)
constexpr int kLikePairs = sizeof kPair;
constexpr int kTries = 2 * kLikePairs;
constexpr uint8_t kStride[] = {1, 2, 4, 5, 7, 8};     // each walks through all of them
constexpr uint8_t kLeads[] = {6, 2, 4};               // TURNED: only trams that run up to a backbeat, in this order (door 7 first)
constexpr uint8_t kHomes[] = {1, 2, 4, 8, 0};         // HOME's stops: every so many rounds, 0 never
constexpr uint8_t kCuts[] = {kBeat, 2 * kStep, kStep, kStep / 2};   // CUT's: ticks
constexpr uint8_t kTails[] = {0x00, 0x40, 0x44, 0x54};   // TURNED's: kLeads, one after the other, a bit a door
constexpr uint8_t kStops[kKnobs] = {kPairs + 1, sizeof kLeads + 1, sizeof kCuts, sizeof kHomes};
constexpr int kRest = 2;                              // rounds played as written after HOME is pressed
constexpr int kLongestHome = 8;                       // rounds: the largest of kHomes
enum : uint8_t { kPurposePick = 1, kPurposeStray };

uint32_t swapped(uint32_t o, uint32_t pair) {
    const uint32_t a = 4 * (pair & 7), b = pair >> 2 & 28, x = (o >> a ^ o >> b) & 7;   // count-ok: a nibble a door
    return o ^ x << a ^ x << b;
}
uint32_t both(uint32_t pair) { return 1u << (pair & 7) | 1u << (pair >> 4 & 7); }   // its doors, a bit each

__attribute__((noinline)) void leaves(State& s, uint32_t doors) {   // what stands in them now is seen to go (the face)
    if (s.movedAgo) {
        s.was = s.order;
        s.wasTails = s.tails;
        s.moved = 0;
        s.movedAgo = 0;
    }
    s.moved |= (uint8_t)doors;
}

void swap(State& s, uint32_t pair, bool ahead) {
    const uint32_t doors = both(pair);
    leaves(s, doors);
    s.order = swapped(s.order, pair);
    ++s.swaps;
    s.byHand &= (uint8_t)~doors;
    s.ahead = (uint8_t)(ahead ? s.ahead | doors : s.ahead & ~doors);
}

// Whoever is out of place goes home, as far as both doors are free (`ok`), `most` swaps at most
void goHome(State& s, uint32_t ok, int most = kDoors) {
    for (int d = 0, still = 0; still < kDoors && most; d = (d + 1) % kDoors, ++still) {
        const int e = tramAt(s.order, d);
        if (e == d || !(ok >> d & ok >> e & 1)) continue;
        swap(s, (uint32_t)(d | e << 4), false);
        --most;
        still = -1;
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
// The pairs found, a byte each, 0 after the last
uint32_t choose(const State& s, uint32_t dice, uint32_t ok, int most, int soon) {
    int top = INT32_MIN;
    uint32_t found = 0;
    for (int t = 0; t < (most > 1 ? kTries : kLikePairs); ++t) {
        const int stride = kStride[(dice + (uint32_t)t / kLikePairs) % sizeof kStride];
        uint32_t order = s.order, left = ok, now = 0;
        int n = 0, w = (int)(core::nth(dice, (uint32_t)t + 1) >> 27);
        for (int i = 0, at = t % kLikePairs; i < kLikePairs && n < most; ++i, at = (at + stride) % kLikePairs) {
            const uint32_t pair = kPair[at], doors = both(pair);
            if (doors & ~left) continue;
            left ^= doors;
            order = swapped(order, pair);
            now |= pair << 8 * n++;   // count-ok: a byte a pair
            const int p = ((int)pair - soon) & 7, q = ((int)(pair >> 4) - soon) & 7;
            if (soon >= 0) w -= 8 * (p < q ? p : q);
        }
        w += 60 * heardOut(order) - 20 * stale(s, order);
        if (!n || w <= top) continue;
        top = w;
        found = now;
    }
    return found;
}

void turnTails(State& s, int playing) {   // the tram that is out keeps the way it came out
    const uint8_t turns = (uint8_t)((s.tails ^ s.turned) & ~(1u << playing));
    if (!turns) return;
    leaves(s, turns);
    s.tails ^= turns;
}

uint32_t heldDoors(const Hand* h) {
    uint32_t doors = 0;
    if (h && h->let == Hand::kHeld) for (uint32_t k = h->keys; k; k >>= 4) doors |= 1u << (k & 15) >> 1;   // count-ok: a nibble a key
    return doors;
}

// Names a hold of two doors: by the line it began on, and by the doors, as one of them that goes up a little late leaves a hold that began there too
uint32_t holdOf(const Hand& h) { return (uint32_t)(h.from / kStep) << 8 | (h.keys & 0xff); }   // count-ok: Hand::keys' two newest

// This round's pairs
DBOY_COLD void deal(State& s, const WorldIn& in, int beat, WorldOut& out) {
    s.pairs = choose(s, core::rnd(in.seed, (uint8_t)beat, s.swaps, kPurposePick), 0xff, s.knob[kShunt], -1);
    uint32_t left = ~1u;
    for (uint32_t p = s.pairs; p; p >>= 8) left &= ~both(p);
    for (int i = 0; s.pairs >> 8 * i; ++i) {   // MISCHIEF: this pair crosses the backbeat (by the tick, so a loop is not the same twice)
        const uint32_t stray = core::rnd(in.seed, (uint8_t)i, in.tick, kPurposeStray), p = s.pairs >> 8 * i, a = p & 7, was = p >> 4 & 7;
        uint32_t across = kLike[a & 1] & left;
        if ((stray >> 25) >= in.mischief || !across) continue;
        for (uint32_t k = core::below(core::nth(stray, 1), (uint32_t)__builtin_popcount(across)); k--;) across &= across - 1;
        const uint32_t b = (uint32_t)__builtin_ctz(across);
        s.pairs ^= (was ^ b) << (8 * i + 4);
        left ^= 1u << b | 1u << was;
        out.mischiefFired = 1;
    }
}

// At the start of each beat but the first. Door `beat` plays now, `done` doors have had their turn in the round that is ending or has just ended.
DBOY_COLD void yard(State& s, const WorldIn& in, int beat, WorldOut& out) {
    const int done = beat ? beat : kDoors, next = beat ? s.round + 1 : s.round;   // `next`: the round a swap made now is for
    const uint32_t quiet = ~(1u << beat | heldDoors(in.hand) | (s.byHand & s.unheard));   // (a swap by hand stands until it was heard)
    if (done == 1) deal(s, in, beat, out);
    if (homeRound(s, s.round)) goHome(s, quiet & ~s.ahead);               // everyone is due home: whoever is not, goes as soon as the door is free
    if (homeRound(s, next)) goHome(s, quiet & ((1u << done) - 1));        // the round before: each goes home after its turn
    else if (!s.knob[kShunt]) goHome(s, quiet & ~s.byHand);
    else for (int i = 0; i < s.knob[kShunt]; ++i) {
        const uint32_t p = s.pairs >> 8 * i & 0xff, doors = both(p);
        if (p && doors >> (done - 1) == 1 && !(doors & ~quiet)) swap(s, p, beat != 0);   // both have had their turn
    }
}

// The doors that have time for a move now: not one that plays, nor the next with its step about to be read
uint32_t freeNow(const Hand* h, int beat, int sub) {
    uint32_t busy = 1u << beat | heldDoors(h);
    if (kBeat - sub <= kSpare) busy |= 1u << (beat + 1) % kDoors;
    return ~busy & 0xff;
}

DBOY_COLD void turn(State& s, int n, int beat, uint32_t ok) {   // the next that can still turn, turns first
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
    uint32_t pair;
    if (key && __builtin_popcount(heldDoors(in.hand)) == 2) {   // count-ok: two doors
        pair = in.hand->keys - 0x11;   // (its two nibbles, each a door + 1)
        s.crossed = s.crossed == holdOf(*in.hand) ? 0 : holdOf(*in.hand);
    } else {
        const uint32_t ok = freeNow(in.hand, beat, sub);
        pair = choose(s, core::rnd(in.seed, kDoors, s.swaps, kPurposePick), s.movedAgo ? ok : ok & ~s.moved, 1, beat);   // (not the pair that swapped on this very line, back again)
        if (!pair) return;
    }
    swap(s, pair, false);
    s.byHand |= (uint8_t)both(pair);
    s.unheard |= (uint8_t)both(pair);
}

// Everyone home as soon as their door is free, and home for two rounds
DBOY_COLD void homeNow(State& s, uint32_t ok, int beat) {
    s.rest = (uint16_t)(s.round + (beat == kDoors - 1));
    s.since = (uint16_t)(s.rest + kRest);
    s.byHand = s.ahead = 0;
    s.pairs = 0;
    goHome(s, ok);
}

// A knob moved: it answers now, on the first door that has the time
DBOY_COLD void knobs(State& s, const WorldIn& in, int beat, int sub) {
    for (int k = 0; k < kKnobs; ++k) {
        const int v = stopAt(k, in.knobs[k]), was = s.knob[k];
        if (v == was) continue;
        s.knob[k] = (uint8_t)v;
        const uint32_t ok = freeNow(in.hand, beat, sub);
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
    s.tails = s.turned = kTails[s.knob[kTurned]];
}

// PLAY or a new Ground: its first swaps are made at once and heard from the second beat, or a song of two-bar Grounds would never have any
DBOY_COLD void begin(State& s, const WorldIn& in, WorldOut& out) {
    s.from = (uint8_t)(in.tick / kStep % kRideSteps);
    s.now = 0;
    if (homeRound(s, 0)) return;
    deal(s, in, 0, out);
    for (uint32_t p = s.pairs; p; p >>= 8) swap(s, p, false);
    s.movedAgo = kNone;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    if (s.movedAgo < kNone) ++s.movedAgo;
    ++s.now;
    const int sub = (int)(in.tick % kTicksPerBeat);
    const bool line = sub % kStep == 0;
    if (line || in.pressed) {
        const int beat = doorAt(s, in.tick);   // (0 on the first tick, a bar line)
        if (!sub) {
            if (s.from == kNone) begin(s, in, out);
            else {
                if (!beat) {
                    ++s.round;
                    s.now = 0;
                    s.ahead = 0;
                }
                if (((beat - 1) & (kDoors - 1)) == s.tryCut) s.tryCut = kNone;
                yard(s, in, beat, out);
                turnTails(s, beat);
                s.unheard &= (uint8_t)~(1u << beat);
            }
            if (!beat) {   // the order this round is heard in
                s.past[s.atPast] = s.order;
                s.atPast = (uint8_t)((s.atPast + 1) % kPast);
            }
        }
        if (line) knobs(s, in, beat, sub);
        if (in.pressed & 1) swapNow(s, in, beat, sub, true);
        if (in.pressed & 2) homeNow(s, freeNow(in.hand, beat, sub), beat);
    }
    out.readings[0] = (uint16_t)(awayFrom(s.order) * (UINT16_MAX / kDoors));
}

int cutOf(const State& s) { return kCuts[s.knob[kCut] % sizeof kCuts]; }   // (the page's copy may be torn: never out of the table)

// The tick a hold is over on: whole turns (a piece, or the step it plays twice), one at least
int turnOf(const State& s) { return cutOf(s) < kStep ? kStep : cutOf(s); }
Tick overOn(const State& s, const Hand& h) {
    const int turn = turnOf(s), held = (int)(h.let - h.from);
    return h.let == Hand::kHeld ? h.let : h.from + (Tick)(held <= turn ? turn : (held + turn - 1) / turn * turn);
}

int clockStep(const State& s, Tick t) { const uint32_t at = t / kStep; return (int)(s.from == kNone ? at % kBeatSteps : (at - s.from) % kRideSteps); }

uint16_t ride(const void* st, const WorldIn& in) {
    const State& s = *static_cast<const State*>(st);
    const Heard p = heard(s, in.hand, in.tick);
    const int last = (p.piece - 1) / kStep, gone = p.into % p.piece / kStep;
    const bool back = s.tails >> p.door & 1;
    uint32_t a = (uint32_t)(p.tram * kBeatSteps + (back ? last - gone : gone) - clockStep(s, in.tick)) & kRideStep;
    if (back) a |= kRideBack;
    if (p.piece < kStep) a |= kRideTwice;
    if (p.held && !gone && p.piece < kBeat) a |= (uint32_t)(last + 1) << kRideHeldAt;
    return (uint16_t)a;
}

// A door's light: on while its tram is home, turned over as its beat begins. SWAP's goes out for a moment when two have swapped; HOME's is on while somebody is away
uint16_t lights(const void* st, const WorldIn& in) {
    const State& s = *static_cast<const State*>(st);
    const Heard p = heard(s, in.hand, in.tick);
    uint32_t bits = 0;
    for (int d = 0; d < kDoors; ++d) bits |= (uint32_t)(tramAt(s.order, d) == d) << d;
    if (bits != 0xff) bits |= 1u << kHomeKey;
    if (p.into % (p.piece < kStep ? kStep : p.piece) < (p.piece < kBeat / 2 ? kStep / 2 : kStep)) bits ^= 1u << p.door;
    if (s.movedAgo > kStep) bits |= 1u << kSwapKey;
    return (uint16_t)bits;
}

}   // namespace

int stopAt(int knob, uint8_t v) { return (v & 127) * kStops[knob] >> 7; }
int homeEvery(int stop) { return kHomes[(uint32_t)stop % sizeof kHomes]; }
uint8_t turnedBy(int stop) { return kTails[stop]; }
int tramIn(const State& s, const Hand* h, int d) {
    if (h && s.crossed == holdOf(*h)) d = d == h->key(0) ? h->key(1) : d == h->key(1) ? h->key(0) : d;
    return tramAt(s.order, d);
}
Heard heard(const State& s, const Hand* h, Tick t) {
    const int door = doorAt(s, t), into = (int)(t % kTicksPerBeat);
    const bool last = door == kDoors - 1 && homeEvery(s.knob[kHome]) > 1 && homeRound(s, s.round + 1) && !homeRound(s, s.round);   // the last beat before everyone is home
    Heard p = {door, tramAt(s.order, door), false, last || door == s.tryCut ? cutOf(s) : kBeat, into, into};
    if (!h || !h->keys || t < h->from) return p;
    const Tick over = overOn(s, *h);
    if (t < over) {
        const int turn = turnOf(s), gone = (int)(t - h->from), n = h->count();
        p.door = h->key(gone / turn % n);
        p.tram = tramIn(s, h, p.door);
        p.held = true;
        p.piece = cutOf(s);
        p.into = gone % turn;
        p.run = n > 1 ? p.into : gone;
    } else if (t - over < (Tick)into) p.run = (int)(t - over);
    return p;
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

int doorAt(const State& s, Tick t) { return clockStep(s, t) / kBeatSteps; }

const WorldPreset kPreset[kPresets] = {
    {"Last Tram", {80, 0, 48, 64}},
    {"Shift Change", {112, 48, 80, 38}},
    {"Tail First", {48, 112, 48, 38}},
    {"Night Line", {112, 80, 112, 115}},
};

const WorldDesc kDesc = {
    core::unit::Switchyard, "Switchyard",
    {{"SHUNT", 80}, {"TURNED", 0}, {"CUT", 48}, {"HOME", 64}},
    0, {}, {"AWAY"}, sizeof(State), reset, tick, draw, face,
    kPreset, kPresets, Ear::Deaf, 0, stop, 0, why, ride, lights,
};

}   // namespace switchyard
}   // namespace worlds
#endif
