// A song changed on the bar: the chosen song waits in a second Project (Transport::song.other) and the two change
// places on the line; UNDO is the same exchange. Every byte of a Project is in exactly one half, or is the device's own
// (app/ProjectParts.h holds the order): first(), the audio interrupt's, on the bar line: what a step can read in the
// new song's first bar, with the row and its changes if it plays one (`row`). rest(), the main loop's, straight after,
// in pieces, each under AudioHold: nothing reads it until a Ground is queued, a row runs or a key is pressed. The knob
// moves (10 KB) stay the main loop's: on the line they cost up to 82,000 instructions of a block's 180,000. The
// sequencer must move no song knob until `settled` (Sequencer::rowStep).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/Model.h"
#include "app/ProjectParts.h"
#include "core/Cold.h"

namespace app {

// What the bar line itself brings of the coming song. The main loop must look it up before it posts the change
// (songswap::needs). The defaults bring everything.
struct SongNeed {
    uint32_t loops = ~0u;
    uint16_t phrases = 0xFFFF, slices = 0xFFFF;   // a bit each
    uint16_t locks = cap::kGroundLocks;
    uint8_t later[cap::kLanes] = {};   // steps of each lane past its length: left for rest()
};
static_assert(cap::kProjectPhrases <= 16 && kSliceMaps <= 16 && kLoopFits <= 32, "SongNeed has a bit for each");
struct SongSwapLog {
    volatile uint8_t posted = 0;   // main loop; a landing's `v`
    volatile uint8_t landed = 0;   // sequencer: the first half is done
    // main loop: landings finished, all of the song is in; the sequencer reads it for the knob moves
    volatile uint8_t settled = 0;
    // the song that waits, then the one that left. Null: songs change only while stopped
    Project* other = nullptr;
    volatile uint8_t ground = 0;   // main loop: the Ground the waiting song starts on
    volatile uint8_t left = 0;   // sequencer, before `landed`: the Ground the song that left was on
    volatile uint8_t row = 0;   // main loop: the waiting song plays its row from the first slot, on `ground`
    SongNeed need;   // main loop, before `posted`; both halves go by it
    // A set's songs play equally loud. In quarter dB, as Project::loud.
    volatile bool back = false;   // main loop: UNDO or REDO brings the song that left, at the level it had
    volatile int8_t match = 0;   // the playing song's turn; 0 after a load while stopped
    volatile int8_t matchWas = 0;   // the same, of the one that left
    volatile uint8_t loud = 0;   // audio interrupt: the playing song's measured loudness; 0: not yet
    volatile uint8_t fresh = 0;   // main loop: songs loaded while stopped, each measured afresh
    uint8_t set = 0;   // the level every song is turned to: the first song's; 0: not known yet
    static constexpr int kMostUp = 36, kMostDown = 48;   // 9 dB up, where the limiter takes the peaks; 12 down
    // Project::loud of each, called on the line. 0: not known, the turn stays. On purpose not matched to what was just
    // heard: ENERGY and mutes are in that, and the differences would add up over a set.
    void matches(uint8_t left, uint8_t comes) {
        if (!set) set = left ? left : loud;
        const int by = set && comes ? comes - set : match;
        const int to = by > kMostUp ? kMostUp : by < -kMostDown ? -kMostDown : by;
        const int8_t was = match;
        match = back ? matchWas : (int8_t)to;
        matchWas = was;
        loud = 0;
    }
    bool waits() const { return posted != landed; }
};

namespace songswap {

// n bytes change places, a word at a time where both are aligned: four memory accesses a word, against six through a
// buffer.
inline void exchange(void* a, void* b, size_t n) {
    auto* x = static_cast<uint8_t*>(a);
    auto* y = static_cast<uint8_t*>(b);
    // a call a word made a landing cost four times as much
    const auto swap = [&](auto p) __attribute__((always_inline)) {
        auto q = p;
        memcpy(&p, x, sizeof p);
        memcpy(&q, y, sizeof q);
        memcpy(x, &q, sizeof q);
        memcpy(y, &p, sizeof p);
        x += sizeof p, y += sizeof p, n -= sizeof p;
    };
    constexpr size_t kWord = sizeof(uint32_t);
    while (n) {
        if (n < kWord || (((uintptr_t)x | (uintptr_t)y) & (kWord - 1))) {
            swap(uint8_t{});
            continue;
        }
        // unrolled: the loop's own work was three instructions in seven
        for (; n >= 4 * kWord; swap(uint32_t{})) {
            swap(uint32_t{});
            swap(uint32_t{});
            swap(uint32_t{});
        }
        if (n >= kWord) swap(uint32_t{});
    }
}
template <typename T>
inline void exchange(T& a, T& b) {
    exchange(&a, &b, sizeof(T));
}

constexpr size_t kHeadFrom = offsetof(Project, bpm), kHeadTo = offsetof(Project, hand);
constexpr size_t kTailFrom = offsetof(Project, rowKits), kTailTo = offsetof(Project, kit);

// With no row: its first Ground, which loops.
struct SongStart {
    uint8_t ground;
    bool row;
};
inline SongStart startOf(const Project& next) {
    const uint8_t g = next.row[0].ground;
    return next.rowLen && g < kGrounds ? SongStart{g, true} : SongStart{0, false};
}

// Main loop, before it posts the change: what the line brings of `next`, coming in on Ground `ground`. Its lanes'
// phrases and `now`'s of the same number elsewhere, which would be found first; `all`: either song's, for a row that
// lands a card on that line.
DBOY_COLD __attribute__((noinline)) inline SongNeed needs(const Project& now, const Project& next, int ground,
                                                          bool all = false) {
    constexpr int kSpare = 8;   // locks a hand may add before rest() has run
    SongNeed need;
    need.phrases = need.slices = 0;
    need.loops = 0;
    const auto bring = [&](int at) {
        if (at >= 0) need.phrases |= (uint16_t)(1u << at);
    };
    const Ground& g = next.grounds[ground];
    for (int l = 0; l < cap::kLanes; ++l) {
        if (g.lanes[l].len < cap::kMaxSteps) need.later[l] = (uint8_t)(cap::kMaxSteps - g.lanes[l].len);
        bring(findPhrase(next, g.lanes[l].phrase));
        bring(findPhrase(now, g.lanes[l].phrase));
    }
    if (g.nLocks + kSpare < cap::kGroundLocks) need.locks = (uint16_t)(g.nLocks + kSpare);
    for (const Project* p : {&now, &next}) {
        for (int i = 0; all && i < cap::kProjectPhrases; ++i)
            if (p->phrases[i].id) bring(i);
        for (int i = 0; i < kSliceMaps; ++i) need.slices |= (uint16_t)((p->slices[i].sample >= 0) << i);
        for (int i = 0; i < kLoopFits; ++i) need.loops |= (uint32_t)(p->loops[i].sample >= 0) << i;
    }
    return need;
}

inline size_t usedRowEvents(const Project& a, const Project& b) {
    const size_t n = a.nRowEvents > b.nRowEvents ? a.nRowEvents : b.nRowEvents;
    return (n < cap::kRowEvents ? n : cap::kRowEvents) * sizeof(RowEvent);
}
// The interrupt's half, in order. The first three only for a row; `grounds` is the one it starts on, without its steps
// and locks (groundSteps); of the last three only what SongNeed names.
constexpr size_t kStepsAt = offsetof(Ground, steps), kLocksTo = offsetof(Ground, locks) + sizeof(Ground::locks);
struct FirstPart {
    uint32_t at;
    uint16_t bytes, count;
};
enum FirstRow : uint8_t {
    FP_ROW,
    FP_EVENTS,
    FP_TAIL,
    FP_HEAD,
    FP_SOUNDS,
    FP_FX,
    FP_MOVERS,
    FP_GROUND,
    FP_MARKS,
    FP_KIT,
    FP_LOUD,
    FP_SLICES,
    FP_LOOPS,
    FP_PHRASES,
    FP_COUNT
};
inline constexpr FirstPart kFirstParts[] = {
    {offsetof(Project, row), sizeof(Project::row), 1},
    {offsetof(Project, rowEvents), sizeof(Project::rowEvents), 1},
    {kTailFrom, kTailTo - kTailFrom, 1},
    {kHeadFrom, kHeadTo - kHeadFrom, 1},
    {offsetof(Project, sounds), sizeof(Project::sounds), 1},
    {offsetof(Project, fx), sizeof(Project::fx), 1},
    {offsetof(Project, mixMovers), sizeof(Project::mixMovers), 1},
    {offsetof(Project, grounds), kStepsAt, 1},
    {offsetof(Project, grounds) + kLocksTo, sizeof(Ground) - kLocksTo, 1},
    {offsetof(Project, kit), sizeof(Project::kit), 1},
    {offsetof(Project, loud), sizeof(Project::loud), 1},
    {offsetof(Project, slices), sizeof(SliceMap), kSliceMaps},
    {offsetof(Project, loops), sizeof(LoopFit), kLoopFits},
    {offsetof(Project, phrases), sizeof(Phrase), cap::kProjectPhrases},
};
static_assert(sizeof kFirstParts / sizeof kFirstParts[0] == FP_COUNT, "a row each");
static_assert(sizeof(SliceMap) % 4 == 0 && sizeof(LoopFit) % 4 == 0 && sizeof(Phrase) % 4 == 0,
              "a list's own lie word by word");
// a padding byte
constexpr size_t kStepsTo = kStepsAt + sizeof(Ground::steps), kGap = offsetof(Ground, locks) - kStepsTo;
// Those the line needs (`line`), or the others.
DBOY_COLD __attribute__((noinline, noclone)) inline size_t groundSteps(Ground& a, Ground& b, const SongNeed& need,
                                                                       bool line) {
    size_t n = 0;
    const auto part = [&](auto* x, auto* y, int count, int all) {
        const int from = line ? 0 : count, some = line ? count : all - count;
        exchange(x + from, y + from, some * sizeof *x);
        n += some * sizeof *x;
    };
    for (int l = 0; l < cap::kLanes; ++l)
        part(&a.steps[stepPos(l, 0)], &b.steps[stepPos(l, 0)], cap::kMaxSteps - need.later[l], cap::kMaxSteps);
    part(a.locks, b.locks, need.locks, cap::kGroundLocks);
    if (!line) exchange((uint8_t*)&a + kStepsTo, (uint8_t*)&b + kStepsTo, kGap);
    return n;
}
// The slice maps, loop fits and phrases: those the line needs, or the others.
DBOY_COLD __attribute__((noinline, noclone)) inline size_t lists(Project& a, Project& b, const SongNeed& need,
                                                                 bool line) {
    const uint32_t which[] = {need.slices, need.loops, need.phrases};
    size_t n = 0;
    for (int k = FP_SLICES; k < FP_COUNT; ++k) {
        const FirstPart& part = kFirstParts[k];
        for (int i = 0; i < part.count; ++i) {
            if ((which[k - FP_SLICES] >> i & 1) != (line ? 1u : 0u)) continue;
            const size_t at = part.at + (size_t)i * part.bytes;
            exchange((uint8_t*)&a + at, (uint8_t*)&b + at, part.bytes);
            n += part.bytes;
        }
    }
    return n;
}
// The audio interrupt's half, or the main loop's under AudioHold. Returns the bytes moved.
DBOY_COLD inline size_t first(Project& a, Project& b, int ground = 0, bool row = false, const SongNeed& need = {}) {
    size_t n = groundSteps(a.grounds[ground], b.grounds[ground], need, true);
    for (int k = row ? FP_ROW : FP_HEAD; k < FP_SLICES; ++k) {
        const size_t at = kFirstParts[k].at + (k == FP_GROUND || k == FP_MARKS ? (size_t)ground * sizeof(Ground) : 0);
        const size_t some = k == FP_EVENTS ? usedRowEvents(a, b) : kFirstParts[k].bytes;
        exchange((uint8_t*)&a + at, (uint8_t*)&b + at, some);
        n += some;
    }
    return n + lists(a, b, need, true);
}

// The main loop's half: piece `i` of kRestPieces, none longer than a Ground, each under AudioHold.
constexpr int kRestPieces = cap::kGrounds - 1 + 6;
constexpr size_t kPiece = sizeof(Ground);
// as first() was given
inline void rest(Project& a, Project& b, int i, int ground = 0, bool row = false, const SongNeed& need = {}) {
    // must be first: a later Ground's phrases are in before anything can ask for it
    if (i-- == 0) {
        lists(a, b, need, false);
        return;
    }
    if (i-- == 0) {
        groundSteps(a.grounds[ground], b.grounds[ground], need, false);
        return;
    }
    if (i < cap::kGrounds - 1) {
        const int g = i < ground ? i : i + 1;
        exchange(a.grounds[g], b.grounds[g]);
        return;
    }
    const int piece = i - (cap::kGrounds - 1);
    if (row && piece > 2) {
        const size_t ev = usedRowEvents(a, b);
        exchange((uint8_t*)a.rowEvents + ev, (uint8_t*)b.rowEvents + ev, sizeof a.rowEvents - ev);
        return;
    }
    switch (piece) {
        case 0:
            exchange(a.name, b.name);
            exchange(a.hand, b.hand);
            exchange(a.mints, b.mints);
            exchange(a.minted, b.minted);
            break;
        case 1: exchange(&a.moves, &b.moves, sizeof a.moves / 2); break;
        case 2:
            exchange((uint8_t*)&a.moves + sizeof a.moves / 2, (uint8_t*)&b.moves + sizeof a.moves / 2,
                     sizeof a.moves - sizeof a.moves / 2);
            break;
        default:
            exchange(a.row, b.row);
            exchange(a.rowEvents, b.rowEvents);
            exchange((uint8_t*)&a + kTailFrom, (uint8_t*)&b + kTailFrom, kTailTo - kTailFrom);
            break;
    }
}
static_assert(sizeof(Project::moves) / 2 + 1 <= 2 * kPiece &&
                  sizeof(Project::row) + sizeof(Project::rowEvents) <= 2 * kPiece &&
                  sizeof(Project::name) + sizeof(Project::hand) + sizeof(Project::minted) <= 2 * kPiece &&
                  sizeof(Project::phrases) + sizeof(Project::slices) + sizeof(Project::loops) <= 2 * kPiece,
              "a hold is as long as a Ground or two, never as the song");

}   // namespace songswap
}   // namespace app
