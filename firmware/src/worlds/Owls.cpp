// Owls kernel. Integer only; the face (drawing) is in OwlsFace.cpp, the idea in Owls.h.
//
// A turn opens on the beat of the first hit heard while nobody speaks; half a 16th early still counts. TURN and WAIT are read then, AWAKE and MANNERS at
// every tick. When the turn is over the call is turned into a bit an owl, hit and time round, and a bit is cleared as it is sung. An answer is due at
// `from(owl) + way(place)` and can be held from there to a later 16th:
//   ROWDY   a quarter louder, held for nobody, and all of it once more over your next turn.
//   FAIR    a hit of yours within the last 16th holds it, if you leave gaps at all (a lane that fills every 16th is talked over).
//   POLITE  the same, half as strong, and one owl at a time: the one that has been quiet longest.
// Energy: the turn's strongest hit is rank 0, half its strength or more rank 1, the rest rank 2, for every owl alike.
#include "worlds/Owls.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace owls {
namespace {

enum Purpose : uint8_t { kPurposeWay = 1 };

constexpr int kStep = cap::kTicksPerStep, kBeat = (int)kTicksPerBeat;
constexpr int kGrace = kStep / 2;
constexpr int kStrong = 100;                                      // what leaves as breath in the cold
constexpr int kFree = kStep;                                      // you are speaking until this long after a hit
constexpr int16_t kTurns[] = {(int16_t)kBeat, (int16_t)(2 * kBeat), (int16_t)kTicksPerBar, (int16_t)(2 * kTicksPerBar)};
constexpr int16_t kWaits[] = {0, (int16_t)kStep, (int16_t)(3 * kStep), (int16_t)(6 * kStep)};
constexpr uint8_t kLoud[kMannersCount] = {5, 4, 2};               // quarters of the strength you played
constexpr int kStops[kKnobs] = {sizeof kTurns / sizeof kTurns[0], sizeof kWaits / sizeof kWaits[0], kMannersCount, kChannels};
constexpr int kMaxTurn = 2 * (int)kTicksPerBar, kVel = (1 << kVelBits) - 1;
static_assert(kMaxTurn / 2 <= 1 << (16 - kVelBits), "a place and a strength are one word");
constexpr int kLate = 1 << 14, kLateBack = 256 * kStep;           // an answered call this old grows no older: whole 16ths come off
static_assert(kLate - kLateBack > 5 * kMaxTurn, "and all of it stays due");

// What an owl still has to say: a word a time round, a bit a hit (State::todo holds the two as one string of bits)
struct List { uint32_t round[kTimes]; };
constexpr uint32_t kAll = (1u << kMost) - 1;
List listOf(const uint8_t* b) {
    const uint32_t low = b[0] | b[1] << 8 | b[2] << 16;
    return {{low & kAll, low >> kMost | (uint32_t)b[3] << (24 - kMost) | (uint32_t)b[4] << (32 - kMost)}};   // count-ok: bits in three bytes, in four
}
void keep(uint8_t* b, const List& l) {
    const uint32_t low = l.round[0] | l.round[1] << kMost;
    b[0] = (uint8_t)low;
    b[1] = (uint8_t)(low >> 8);
    b[2] = (uint8_t)(low >> 16);
    b[3] = (uint8_t)(low >> 24);
    b[4] = (uint8_t)(l.round[1] >> (32 - kMost));
}
static_assert(kTimes == 2 && kMost == 20 && kSaidBytes == 5, "List is written for two times round of twenty");
uint8_t older(uint8_t ticks) { return ticks < kQuiet ? (uint8_t)(ticks + 1) : ticks; }
int turnOf(uint8_t set) { return kTurns[set & 3]; }

// Where an answer to a hit at `p` falls in an owl's turn of `t` ticks, or under 0: it says nothing to that one.
int answerAt(int way, int p, int t) {
    const int q = way == kBarn ? t - kStep - p : way == kLongEar ? 2 * p : p;
    return q < t ? q : -1;
}

// The strongest third of a call, a bit a hit (the earlier of two alike)
uint32_t strongest(const uint16_t* hit, int n) {
    uint32_t all = 0;
    for (int left = n < 3 ? 1 : n / 3; left > 0; --left) {   // count-ok: a third
        int best = -1, vel = -1;
        for (int i = 0; i < n; ++i) if ((hit[i] & kVel) > vel && !(all >> i & 1)) best = i, vel = hit[i] & kVel;
        if (best < 0) break;
        all |= 1u << best;
    }
    return all;
}

// Your turn is over: what every owl will say, asleep or not.
void answers(State& s, const WorldIn& in) {
    const int c = s.at, n = s.n[c], t = turnOf(s.set[c]);
    const uint16_t* const hit = s.hit[c];
    s.phase = kAnswer;
    s.since = (uint16_t)s.now;
    s.at = (uint8_t)(c ^ 1);
    s.grid = 0;
    s.top = 0;
    for (int i = 0; i < n; ++i) if ((hit[i] & kVel) > s.top) s.top = (uint8_t)(hit[i] & kVel);
    const int round = t - s.end + (n ? (hit[0] >> kVelBits) * 2 : 0);   // from the last hit over the bar line to the first
    s.hush = (s.gap > round ? s.gap : round) > kFree;
    s.odd = s.way = 0;
    const bool again = stopAt(kManners, in.knobs[kManners]) == kRowdy;
    const uint32_t loudest = strongest(hit, n);
    for (int owl = 0; owl < kChannels; ++owl) {
        int way = owl;
        const uint32_t r = core::rnd(in.seed, (uint8_t)owl, in.tick - (Tick)s.now, kPurposeWay);
        if ((r & kVel) < in.mischief) {
            way = (owl + 1 + (int)((r >> 8) % (kChannels - 1))) % kChannels;
            s.odd = (uint8_t)(s.odd | 1 << owl);
        }
        s.way |= (uint8_t)(way << 2 * owl);
        uint32_t said = way == kLittle ? loudest : (1u << n) - 1;
        for (uint32_t more = said; more; more &= more - 1) {
            const int i = __builtin_ctz(more), q = answerAt(way, (hit[i] >> kVelBits) * 2, t);
            if (q < 0) said &= ~(1u << i);
            else s.grid |= (uint16_t)(1 << q % kStep / 2);
        }
        keep(s.todo[owl], {{said, again ? said : 0}});
    }
}

void hear(State& s, const WorldIn& in) {
    int vel = 0;
    for (int h = 0; h < in.nHeard && in.heard; ++h) if (in.heard[h].vel > vel) vel = in.heard[h].vel;
    if (!vel) return;
    if (s.phase == kIdle) {
        const int past = (int)((in.tick + kGrace) % (Tick)kBeat);
        s.phase = kCall;
        s.now = (int16_t)(past - kGrace);
        s.n[s.at] = 0;
        s.set[s.at] = (uint8_t)(stopAt(kTurn, in.knobs[kTurn]) | stopAt(kWait, in.knobs[kWait]) << 2);
        s.gap = s.end = 0;
    }
    if (s.phase == kCall) {
        const int p = s.now > 0 ? s.now : 0;
        uint8_t& n = s.n[s.at];
        if (n && p - s.end > s.gap) s.gap = (uint16_t)(p - s.end);   // the longest pause counts every hit, kept or not
        s.end = (uint16_t)p;
        if (n < kMost) s.hit[s.at][n++] = (uint16_t)(p / 2 << kVelBits | vel);
    }
    s.heard = 0;
}

struct Said { uint8_t vel, rank; };

// Takes what owl has due now off its list, and gives the first of it (vel 0: nothing)
Said due(State& s, int owl, bool take) {
    const int c = s.at ^ 1, t = turnOf(s.set[c]), way = s.way >> 2 * owl & 3, late = (int)s.since - startOf(s.set[c], owl);
    List l = listOf(s.todo[owl]);
    if (late < 0) return {0, 0};
    int first[kTimes] = {};
    for (uint32_t more = l.round[0] | l.round[1]; more; more &= more - 1) {
        const int i = __builtin_ctz(more), by = late - answerAt(way, (s.hit[c][i] >> kVelBits) * 2, t);
        if (by < 0 || by % kStep) continue;   // (a turn is whole 16ths: due once, due again)
        for (int k = 0; k < kTimes && by >= k * t; ++k) {
            if (!(l.round[k] >> i & 1)) continue;
            if (!first[k]) first[k] = s.hit[c][i] & kVel;
            l.round[k] &= ~(1u << i);
        }
    }
    if (take) keep(s.todo[owl], l);
    const int v = first[0] ? first[0] : first[1];
    return {(uint8_t)v, (uint8_t)(v == s.top ? 0 : v * 2 >= s.top ? 1 : 2)};
}

void sing(State& s, int owl, Said it, int manners, WorldOut& out) {
    if (s.sung[owl] < kMinHitGap || out.n >= out.cap) return;
    int v = it.vel * kLoud[manners] / 4;   // count-ok: quarters
    v = v < 1 ? 1 : v > kVel ? kVel : v;
    out.hits[out.n++] = WorldHit{(uint8_t)owl, (uint8_t)v, it.vel, it.rank};
    s.sung[owl] = 0;
    s.loud = (uint8_t)((s.loud & ~(1 << owl)) | (v >= kStrong) << owl);
    int at = 0;
    while ((s.order >> 2 * at & 3) != owl && at < kChannels - 1) ++at;   // to the back of the queue
    const int under = s.order & ((1 << 2 * at) - 1);
    s.order = (uint8_t)(under | (s.order >> 2 * (at + 1)) << 2 * at | owl << 2 * (kChannels - 1));
}

void reset(void* p, uint32_t, const uint8_t*) {
    State& s = *static_cast<State*>(p);
    memset(&s, 0, sizeof s);
    memset(s.sung, kQuiet, sizeof s.sung);
    s.heard = kQuiet;
    for (int i = 0; i < kChannels; ++i) s.order |= (uint8_t)(i << 2 * i);
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    for (uint8_t& q : s.sung) q = older(q);
    s.heard = older(s.heard);
    if (++s.now >= kLate) s.now = (int16_t)(s.now - kLateBack);   // (nobody has spoken for that long)
    if (++s.since >= kLate) s.since = (uint16_t)(s.since - kLateBack);

    const int awake = stopAt(kAwake, in.knobs[kAwake]) + 1, manners = stopAt(kManners, in.knobs[kManners]);
    if (s.phase == kCall && s.now >= turnOf(s.set[s.at])) {
        answers(s, in);
        if (s.odd & ((1 << awake) - 1)) out.mischiefFired = 1;
    }
    const bool heard = in.nHeard && in.heard;
    if (s.phase == kAnswer && s.now >= 2 * turnOf(s.set[s.at ^ 1]) - (heard ? kGrace : 0)) s.phase = kIdle;
    if (heard) hear(s, in);

    // LITTLE's second time waits for nobody
    const bool second = s.twiceIn && !--s.twiceIn && kLittle < awake;
    int one = -1;   // POLITE: who may speak
    if (manners == kPolite && second) one = kLittle;
    if (!(s.since & 1) && s.grid >> s.since % kStep / 2 & 1 && (manners == kRowdy || !s.hush || s.heard >= kFree)) {
        for (int i = 0; i < kChannels && manners == kPolite && one < 0; ++i) {
            const int owl = s.order >> 2 * i & 3;
            if (owl < awake && due(s, owl, false).vel) one = owl;
        }
        for (int owl = 0; owl < awake; ++owl) {
            if (manners == kPolite && owl != one) continue;
            const Said it = due(s, owl, true);
            if (!it.vel || s.sung[owl] < kMinHitGap) continue;
            sing(s, owl, it, manners, out);
            if (owl == kLittle && !second) s.twice = it.vel, s.twiceRank = it.rank, s.twiceIn = kStep / 2;
        }
    }
    if (second) sing(s, kLittle, {s.twice, s.twiceRank}, manners, out);
    for (int owl = awake; owl < kChannels; ++owl) memset(s.todo[owl], 0, sizeof s.todo[owl]);   // who falls asleep forgets it

    // TENSION holds its breath through your turn and lets go through theirs, PHASE is where the two turns are, SPREAD how many owls are heard
    const int turn = s.phase == kIdle ? 1 : turnOf(s.set[s.phase == kCall ? s.at : s.at ^ 1]), at = s.phase == kIdle || s.now < 0 ? 0 : s.now < 2 * turn ? s.now : 2 * turn - 1;
    out.readings[0] = (uint16_t)((at < turn ? at : 2 * turn - 1 - at) * 65535 / turn);
    out.readings[1] = (uint16_t)(at * 32767 / turn);
    int voices = 0;
    for (const uint8_t q : s.sung) voices += q < kStep;
    out.readings[2] = (uint16_t)(voices * 65535 / kChannels);
}

}   // namespace

int stopAt(int knob, uint8_t value) { return value * kStops[knob] >> 7; }
int stopsOf(int knob) { return kStops[knob]; }
int turnTicks(int stop) { return kTurns[stop]; }
int waitTicks(int stop) { return kWaits[stop]; }
int startOf(uint8_t set, int owl) { const int t = turnOf(set); return t + kWaits[set >> 2 & 3] * (owl + 1) % t; }

void draw(const void* st, gfx::Canvas& c, WorldRect area, uint32_t accent);   // OwlsFace.cpp
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area);                 // OwlsFace.cpp

// What the hand steps through (World.h KnobStop).
DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kWord[][4] = {{"1 BEAT", "2 BEATS", "1 BAR", "2 BARS"}, {"NONE", "1/16", "3/16", "3/8"}, {"ROWDY", "FAIR", "POLITE", nullptr}};   // count-ok: the longest list
    const int i = stopAt(knob, knobs[knob]);
    return {(uint8_t)i, (int16_t)(i + 1), knob == kAwake ? nullptr : kWord[knob][i]};
}

DBOY_COLD const char* why(const uint8_t* knobs, uint8_t channel, uint8_t cycle) {
    static constexpr const char* kAsleep[kChannels] = {nullptr, "ASLEEP: AWAKE 2", "ASLEEP: AWAKE 3", "ASLEEP: AWAKE 4"};
    if (channel < kChannels && channel > stopAt(kAwake, knobs[kAwake])) return kAsleep[channel];
    const uint8_t set = (uint8_t)(stopAt(kTurn, knobs[kTurn]) | stopAt(kWait, knobs[kWait]) << 2);
    return cycle && cycle * (int)kTicksPerBar <= startOf(set, channel < kChannels ? channel : (int)kBarn) ? "CYCLE CUTS THEM OFF" : nullptr;   // back at the start before this owl's turn comes
}

const WorldDesc kDesc = {
    core::unit::Owls, "Owls",
    {{"TURN", 48}, {"WAIT", 16}, {"MANNERS", 64}, {"AWAKE", 48}},
    kChannels,
    {"BARN", "LONG EAR", "TAWNY", "LITTLE"},
    {"TENSION", "PHASE", "SPREAD"},
    sizeof(State),
    reset, tick, draw, face,
    kPreset, kPresets, Ear::Needs, kBarn, stop, 1 << kTurn | 1 << kWait, why,
};

const WorldPreset kPreset[kPresets] = {
    {"First answer", {48, 16, 64, 48}},    // two beats of yours, two of theirs
    {"Quick wits", {16, 48, 112, 80}},     // a beat each, one after another
    {"Parliament", {112, 16, 16, 112}},    // two bars, all four at once, and again over you
    {"Night watch", {80, 112, 112, 112}},  // a bar, and a canon of quiet voices
};

}   // namespace owls
}   // namespace worlds
