// Pawnshop kernel.
// Hearing: a shelf's eye keeps one sound of its height in the bar: one from a place that shelf has nothing from comes
// first, then the stronger; of two about as strong the later. So the shop learns a bar that repeats, a sound at a
// time. On the last beat it buys up to BUYS of them, the strongest first, and on the bar line each goes on its shelf:
// for one from the same place, else in a gap, else for the oldest.
// Interest: on the bar line after a quiet bar every debt grows by RATE (the low shelf's by less than half of it, the
// middle's by three quarters); after a bar you played in it halves. A thing that owes n strikes n times a bar, spread
// from its own place as kSpread says. A shelf has one voice: on a step that several want, the one at home speaks, else
// they take turns.
// A lane without names (steps, a Phrase, a World's, keys) sells hits. Their shelf is their height among those heard; a
// lane of one height, a drum's, fills the shelves in turn. Such a lane may never rest, so its bars all count as quiet,
// the shop plays over it and the last bar of a term is the one called in, counted from the song's start; it buys only
// in the first quarter of a term or for an empty shelf, else nothing would grow old enough to owe. TERM quiet bars, and
// all is called in: one stroke, a bar's silence, and every debt is 1 again. Rank: at home 0 (low) or 1, a repeat an
// even number of 16ths on 1, so that GROUND hears a debt grow; an odd one 2, and 3 of a thing that owes more than six.
#include "worlds/Pawnshop.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Id.h"
#include "core/Random.h"

#pragma GCC poison float double

namespace worlds {
namespace pawnshop {
namespace {

enum Purpose : uint8_t { kPurposeSwap = 1 };
constexpr int kStep = cap::kTicksPerStep, kBarSteps = cap::kStepsPerBar;
constexpr int kDecide = 12;   // the step it buys on
constexpr uint8_t kQuiet = 255;
constexpr int kPolite = 2;   // steps it leaves you
constexpr uint16_t kOne = 256;
constexpr int kBuysFor = 4;   // of a term, the part in which it buys hits: 1 / this
constexpr int kLearns = 16;   // bars, where no term ends
constexpr uint8_t kPercent[] = {0, 15, 20, 26, 33, 41, 60, 100};   // 26 doubles a debt in three bars, 41 in two
constexpr uint8_t kTerms[] = {2, 4, 8, 16, 0};
constexpr uint8_t kShare[kRows] = {115, 192, 255};   // of RATE, in 256ths
constexpr uint8_t kMost[kRows] = {4, 8, 16};
// Where in the bar n strikes fall, a bit a 16th from the thing's own place, the first lowest. 3 is a tresillo at half
// speed, 5 the son clave, 6 two tresillos; the others are as even as can be.
constexpr uint16_t kSpread[kBarSteps + 1] = {
    0,      0x0001, 0x0101, 0x1041, 0x1111, 0x1449, 0x4949, 0x4aa5, 0x5555,
    0x5ab5, 0x6d6d, 0xb6db, 0xbbbb, 0xdef7, 0xefef, 0xfeff, 0xffff,
};
constexpr int kStops[kKnobs] = {4, sizeof kPercent, sizeof kTerms, kRows* kOnRow};

uint8_t older(uint8_t n) { return n < kQuiet ? (uint8_t)(n + 1) : n; }

// does the shelf have something from that place
bool from(const State& s, int row, int step) {
    for (const Thing& t : s.on[row])
        if (t.name && t.step() == step) return true;
    return false;
}

bool empty(const State& s, int row) {
    for (const Thing& t : s.on[row])
        if (t.name) return false;
    return !s.bought[row].name;
}
int shelfOf(State& s, int height, int step) {
    if (height < s.low) s.low = (uint8_t)height;
    if (height > s.high) s.high = (uint8_t)height;
    const int turn = s.turn++;
    const int row = s.low == s.high ? turn % kRows : (height - s.low) * kRows / (s.high - s.low + 1);
    if (from(s, row, step))   // no shelf stays empty for want of hits of its height
        for (int r = 0; r < kRows; ++r)
            if (empty(s, r)) return r;
    return row;
}
void hear(State& s, const WorldIn& in) {
    for (int i = 0; i < in.nHeard; ++i) {
        const WorldHit& h = in.heard[i];
        if (!h.vel || (s.named && !h.value)) continue;
        const uint8_t name = h.value ? h.value : 1;
        s.since = 0;
        s.played = s.named;
        const Tick at = in.tick - (in.ago ? in.ago[i] : 0) + kStep / 2;
        const int step = (int)(at / kStep % kBarSteps);
        const int row = !s.named ? shelfOf(s, name, step) : h.channel < kRows ? h.channel : kRows - 1;
        s.yours[row] = (uint16_t)(s.yours[row] | 1 << step);
        Thing& e = s.eye[row];
        const bool fresh = !from(s, row, step);
        if (e.name && (fresh != !from(s, row, e.step()) ? !fresh : h.vel * 5 < e.vel * 4)) continue;
        e = Thing{name, (uint8_t)(h.vel & 127), (uint8_t)(step >> 3), (uint8_t)(step & 7), 0};
    }
}
void forget(State& s, uint8_t oldest) {
    for (int r = 0; r < kRows; ++r) {
        for (Thing& t : s.on[r])
            if (!alive(t.name, oldest)) t.name = 0;
        if (!alive(s.eye[r].name, oldest)) s.eye[r].name = 0;
        if (!alive(s.bought[r].name, oldest)) s.bought[r].name = 0;
    }
}
// an empty shelf comes first, and `all` false: is all it buys for
void buy(State& s, int most, bool all) {
    for (; most > 0; --most) {
        int best = -1, had = 0;
        for (int k = 0; k < kRows; ++k) {
            const int r = s.named ? k : (k + s.turn) % kRows;   // of equals, another shelf's each bar
            const int want = s.eye[r].vel + (!s.named && empty(s, r) ? 128 : 0);
            if (s.eye[r].name && want > had && (all || want > 127)) best = r, had = want;
        }
        if (best < 0) return;
        s.bought[best] = s.eye[best];
        s.bought[best].kind = s.kinds[best]++ & 31;
        s.eye[best].name = 0;
    }
}
void shelve(State& s, int r) {
    Thing* const on = s.on[r];
    int gone = 0;   // the oldest, else a gap, else the one at its place
    for (int i = kOnRow - 1; i >= 0; --i)
        if (!on[i].name) gone = i;
    for (int i = 0; i < kOnRow; ++i)
        if (on[i].name && on[i].step() == s.bought[r].step()) gone = i;
    for (int i = gone; i + 1 < kOnRow; ++i) on[i] = on[i + 1], s.owes[r][i] = s.owes[r][i + 1];
    on[kOnRow - 1] = s.bought[r];
    s.owes[r][kOnRow - 1] = kOne;
    s.bought[r].name = 0;
}
bool anything(const State& s) {
    for (const auto& r : s.on)
        for (const Thing& t : r)
            if (t.name) return true;
    return false;
}
void newBar(State& s, const WorldIn& in) {
    const int rate = kPercent[stopAt(kRate, in.knobs[kRate])], term = kTerms[stopAt(kTerm, in.knobs[kTerm])];
    const bool fresh = s.called;
    if (fresh || !anything(s)) s.age = 0;
    else if (!s.played) s.age = older(s.age);
    s.called = term && !s.played && s.age >= term;
    if (!s.named && term) {   // in step with the song, so that the silence is the end of its phrase
        s.age = (uint8_t)(in.tick / kTicksPerBar % (Tick)term);
        s.called = s.age == term - 1 && anything(s);
    }
    // HEARS may have turned: low and high are learnt again
    if (s.called || (!term && in.tick / kTicksPerBar % kLearns == 0)) s.low = kQuiet, s.high = 0;
    for (int r = 0; r < kRows; ++r)
        for (uint16_t& d : s.owes[r]) {
            uint32_t n = fresh ? kOne : s.played ? d / 2 : d + (d * (uint32_t)(rate * kShare[r]) + 12800) / 25600;
            const uint32_t top = (uint32_t)kMost[r] * kOne;
            d = (uint16_t)(n < kOne ? kOne : n > top ? top : n);
        }
    s.played = 0;
    s.fresh = 0;
    for (int r = 0; r < kRows; ++r) {
        s.yours[r] = 0;
        if (!s.bought[r].name) continue;
        shelve(s, r);
        s.fresh = (uint8_t)((s.fresh | 1 << r) & 7);
    }
}

void say(const State& s, const WorldIn& in, int r, int i, bool home, int step, int channel, WorldOut& out) {
    if (out.n >= out.cap) return;
    const Thing& t = s.on[r][i];
    // a repeat is softer than the first, and less so as the term runs out
    const int term = kTerms[stopAt(kTerm, in.knobs[kTerm])], near = !term ? 8 : s.age < term ? 8 * s.age / term : 8;
    const int v = s.called ? 127 : home ? t.vel : t.vel * (18 + near) / 32;
    const bool odd = (step ^ t.step()) & 1;
    out.hits[out.n++] = WorldHit{(uint8_t)channel, (uint8_t)(v < 1 ? 1 : v), t.name,
                                 (uint8_t)(home                       ? r != 0
                                               : !odd                 ? 1
                                               : strikes(s, r, i) > 6 ? 3
                                                                      : 2)};
}

void step(State& s, const WorldIn& in, WorldOut& out) {
    const int p = (int)(in.tick / kStep % kBarSteps), shelves = stopAt(kShelves, in.knobs[kShelves]) + 1;
    int allRow = -1, allI = 0;
    bool allHome = false;
    for (int r = 0; r < kRows; ++r) {
        const int from = kOnRow - room(shelves, r);
        int one = -1;
        bool home = false;
        for (int k = 0; k < kOnRow; ++k) {
            const int i = (k + p) % kOnRow;   // they take turns
            if (i < from || !s.on[r][i].name) continue;
            const int q = (p - s.on[r][i].step()) & (kBarSteps - 1);
            if (s.called ? p != 0 : !falls(strikes(s, r, i), q)) continue;
            if (!home || !q) one = i, home = home || !q || s.called;
        }
        if (one < 0) continue;
        if (s.named && s.since < kPolite && !(r == 0 && p % (kBarSteps / 2) == 0)) continue;   // your turn
        // MISCHIEF: another thing of the shelf speaks in its place
        if ((core::rnd(in.seed, (uint8_t)r, in.tick, kPurposeSwap) & 127) < in.mischief && !s.called) {
            int other = one;
            do other = (other + 1) % kOnRow;
            while (other < from || !s.on[r][other].name);
            if (other != one) one = other, out.mischiefFired = 1;
        }
        say(s, in, r, one, home, p, r, out);
        s.rung[r] = 0;
        s.which[r] = (uint8_t)one;
        if (allRow < 0 || (home && !allHome)) allRow = r, allI = one, allHome = home;
    }
    if (allRow >= 0) say(s, in, allRow, allI, allHome, p, kAll, out);
}

void reset(void* p, uint32_t, const uint8_t*) {
    State& s = *static_cast<State*>(p);
    memset(&s, 0, sizeof s);
    for (auto& r : s.owes)
        for (uint16_t& d : r) d = kOne;
    s.since = kQuiet;
    memset(s.rung, kQuiet, sizeof s.rung);
    s.low = kQuiet;
}

void tick(void* st, const WorldIn& in, WorldOut& out) {
    State& s = *static_cast<State*>(st);
    const bool line = in.tick % kStep == 0;
    if (s.named != (in.oldest != 0)) {   // another kind of lane: a name is no height
        reset(st, 0, nullptr);
        s.named = in.oldest != 0;
    }
    if (line) {
        s.since = older(s.since);
        for (uint8_t& r : s.rung) r = older(r);
    }
    if (s.named) forget(s, in.oldest);
    if (in.tick % kTicksPerBar == 0) newBar(s, in);
    if (in.nHeard && in.heard) hear(s, in);
    if (line) {
        const int term = kTerms[stopAt(kTerm, in.knobs[kTerm])];
        if (in.tick / kStep % kBarSteps == kDecide)
            buy(s, stopAt(kBuys, in.knobs[kBuys]), s.named || !term || s.age * kBuysFor < term);
        step(s, in, out);
    }
    // OWED: the highest shelf's dearest; CALLED: how much of the term is gone; YOU: rises as you play
    uint32_t most = 0;
    for (int r = 0; r < kRows; ++r)
        for (int i = 0; i < kOnRow; ++i)
            if (s.on[r][i].name && s.owes[r][i] > most) most = s.owes[r][i];
    const int term = kTerms[stopAt(kTerm, in.knobs[kTerm])];
    out.readings[0] = (uint16_t)(most * 65535u / (kMost[kRows - 1] * kOne));
    out.readings[1] = (uint16_t)(!term ? 0 : s.age >= term ? 65535 : s.age * 65535 / term);
    out.readings[2] = (uint16_t)(s.since >= kBarSteps ? 0 : (kBarSteps - s.since) * 65535 / kBarSteps);
}

}   // namespace

int room(int shelves, int row) { return (shelves + kRows - 1 - row) / kRows; }
int stopAt(int knob, uint8_t value) { return value * kStops[knob] >> 7; }
int stopsOf(int knob) { return kStops[knob]; }
int percent(int stop) { return kPercent[stop]; }
int termBars(int stop) { return kTerms[stop]; }
int strikes(const State& s, int row, int i) { return s.owes[row][i] / kOne; }
bool falls(int n, int q) { return kSpread[n] >> q & 1; }

DBOY_COLD KnobStop stop(const uint8_t* knobs, int knob) {
    static constexpr const char* kTermWord[] = {"2 BARS", "4 BARS", "8 BARS", "16 BARS", "NEVER"};
    const int i = stopAt(knob, knobs[knob]);
    if (knob == kTerm) return {(uint8_t)i, (int16_t)termBars(i), kTermWord[i]};
    if (knob == kBuys) return {(uint8_t)i, (int16_t)i, i ? nullptr : "NOTHING"};
    return {(uint8_t)i, (int16_t)(knob == kRate ? percent(i) : i + 1)};
}
DBOY_COLD const char* why(const uint8_t* knobs, uint8_t channel, uint8_t) {
    static constexpr const char* kShut[] = {nullptr, "EMPTY: SHELVES 2", "EMPTY: SHELVES 3"};
    if (channel < kChannels && !stopAt(kBuys, knobs[kBuys])) return "BUYS NOTHING NEW: BUYS 1";
    return channel < kRows && !room(stopAt(kShelves, knobs[kShelves]) + 1, channel) ? kShut[channel] : nullptr;
}

const WorldPreset kPreset[kPresets] = {
    {"Pocket money", {48, 72, 64, 78}},
    {"Short notice", {112, 120, 38, 121}},
    {"Long lease", {80, 24, 90, 121}},
    {"Flat fee", {80, 8, 115, 64}},
};

const WorldDesc kDesc = {
    core::unit::Pawnshop,
    "Pawnshop",
    {{"BUYS", 48}, {"RATE", 72}, {"TERM", 64}, {"SHELVES", 78}},
    kChannels,
    {"LOW SHELF", "MIDDLE SHELF", "TOP SHELF", "ALL SHELVES"},
    {"DEBT", "TERM", "YOU"},
    sizeof(State),
    reset,
    tick,
    face,
    kPreset,
    kPresets,
    Ear::Needs,
    kAll,
    stop,
    0,
    why,
    nullptr,
    nullptr,
    true,
};

}   // namespace pawnshop
}   // namespace worlds
