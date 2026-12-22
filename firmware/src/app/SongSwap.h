// A song changed on the bar (W35; the design: audits/set-1222/song-on-bar-design.md in the project files). The song chosen while another plays
// waits in a second Project (the card's scratch); on the bar line the two change places, so what plays goes on and UNDO is the same change
// again. Stopped, a song loads as it always did (CardStore::takePeek).
//
// Two halves, and every byte of a Project is in exactly one of them or is runtime (the asserts below):
//   - first(): what a step can read in the new song's first bar. The audio interrupt's, on the bar line: tempo, swing, key, scale and master,
//     the ten sounds, the effects, the Ground it starts on, and the slice maps, loop fits and phrases either song uses.
//   - rest(): the other Grounds, the song row, the knob moves, the hand, the minted cards, the name. The main loop's, straight after, a piece
//     under a hold of its own: nothing reads them until a Ground is queued, a row runs or a key is pressed, and the landing leaves none of
//     those on.
// An exchange, not a copy: a copy would need a third Project to keep the old song in.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/Model.h"
#include "core/Cold.h"

namespace app {

// What the main loop and the sequencer tell each other (Transport::song). One change waits at a time.
struct SongSwapLog {
    volatile uint8_t posted = 0;    // changes posted (main loop); a landing's `v`
    volatile uint8_t landed = 0;    // changes landed (sequencer): the first half is done
    uint8_t settled = 0;            // landings the main loop has finished
    Project* other = nullptr;       // the song that waits, then the one that left. Null: this build keeps none (songs change stopped)
    volatile uint8_t ground = 0;    // the Ground the song that waits starts on (main loop): its first, or the one UNDO left it on
    volatile uint8_t left = 0;      // the Ground the song that left was on (sequencer, before `landed`)
    bool waits() const { return posted != landed; }
};

namespace songswap {

// `n` bytes change places. (A small buffer on the stack: the interrupt's is short.)
constexpr size_t kExchangeChunk = 128;
inline void exchange(void* a, void* b, size_t n) {
    uint8_t t[kExchangeChunk];
    auto* x = static_cast<uint8_t*>(a);
    auto* y = static_cast<uint8_t*>(b);
    while (n) {
        const size_t m = n < sizeof t ? n : sizeof t;
        memcpy(t, x, m);
        memcpy(x, y, m);
        memcpy(y, t, m);
        x += m, y += m, n -= m;
    }
}
template <typename T>
inline void exchange(T& a, T& b) { exchange(&a, &b, sizeof(T)); }

// The fields in the order they lie, so one added later is put in a half here before this compiles.
#define DBOY_NEXT(a, b) static_assert(offsetof(Project, b) >= offsetof(Project, a) + sizeof(Project::a), #a " then " #b)
DBOY_NEXT(name, bpm); DBOY_NEXT(tempLand, hand); DBOY_NEXT(hand, idle); DBOY_NEXT(idle, ampHeld); DBOY_NEXT(ampHeld, sounds);
DBOY_NEXT(sounds, fx); DBOY_NEXT(fx, grounds); DBOY_NEXT(grounds, slices); DBOY_NEXT(slices, loops); DBOY_NEXT(loops, phrases);
DBOY_NEXT(phrases, moves); DBOY_NEXT(moves, row); DBOY_NEXT(row, rowEvents); DBOY_NEXT(rowEvents, nRowEvents);
DBOY_NEXT(nRowEvents, rowLen); DBOY_NEXT(rowLen, rowLoop); DBOY_NEXT(rowLoop, kit); DBOY_NEXT(kit, clock); DBOY_NEXT(clock, mints);
DBOY_NEXT(mints, minted);
#undef DBOY_NEXT
static_assert(offsetof(Project, name) == 0 && offsetof(Project, minted) + sizeof(Project::minted) + alignof(Project) > sizeof(Project), "and nothing before or after them but padding");

constexpr size_t kHeadFrom = offsetof(Project, bpm), kHeadTo = offsetof(Project, hand);   // bpm, swing, key, scale, master, TEMP's two
constexpr size_t kTailFrom = offsetof(Project, nRowEvents), kTailTo = offsetof(Project, kit);   // the row's counts

// The audio interrupt's half (or the main loop's with the audio held). Returns the bytes that changed places, for the cost's test.
DBOY_COLD inline size_t first(Project& a, Project& b, int ground = 0) {
    size_t n = kHeadTo - kHeadFrom;
    exchange((uint8_t*)&a + kHeadFrom, (uint8_t*)&b + kHeadFrom, n);
    exchange(a.sounds, b.sounds);
    exchange(a.fx, b.fx);
    exchange(a.grounds[ground], b.grounds[ground]);
    exchange(a.kit, b.kit);
    exchange(a.clock, b.clock);
    n += sizeof a.sounds + sizeof a.fx + sizeof a.grounds[0] + sizeof a.kit + sizeof a.clock;
    for (int i = 0; i < kSliceMaps; ++i)
        if (a.slices[i].sample >= 0 || b.slices[i].sample >= 0) exchange(a.slices[i], b.slices[i]), n += sizeof a.slices[i];
    for (int i = 0; i < kLoopFits; ++i)
        if (a.loops[i].sample >= 0 || b.loops[i].sample >= 0) exchange(a.loops[i], b.loops[i]), n += sizeof a.loops[i];
    for (int i = 0; i < cap::kProjectPhrases; ++i)
        if (a.phrases[i].id || b.phrases[i].id) exchange(a.phrases[i], b.phrases[i]), n += sizeof a.phrases[i];
    return n;
}

// The main loop's half, in pieces: piece `i` of kRestPieces. No piece is longer than a Ground.
constexpr int kRestPieces = cap::kGrounds - 1 + 4;
constexpr size_t kPiece = sizeof(Ground);
inline void rest(Project& a, Project& b, int i, int ground = 0) {   // `ground`: the one first() took
    if (i < cap::kGrounds - 1) { const int g = i < ground ? i : i + 1; exchange(a.grounds[g], b.grounds[g]); return; }
    switch (i - (cap::kGrounds - 1)) {
        case 0:
            exchange(a.name, b.name);
            exchange(a.hand, b.hand);
            exchange(a.mints, b.mints);
            exchange(a.minted, b.minted);
            break;
        case 1: exchange(&a.moves, &b.moves, sizeof a.moves / 2); break;
        case 2: exchange((uint8_t*)&a.moves + sizeof a.moves / 2, (uint8_t*)&b.moves + sizeof a.moves / 2, sizeof a.moves - sizeof a.moves / 2); break;
        default:
            exchange(a.row, b.row);
            exchange(a.rowEvents, b.rowEvents);
            exchange((uint8_t*)&a + kTailFrom, (uint8_t*)&b + kTailFrom, kTailTo - kTailFrom);
            break;
    }
}
static_assert(sizeof(Project::moves) / 2 + 1 <= 2 * kPiece && sizeof(Project::row) + sizeof(Project::rowEvents) <= 2 * kPiece &&
              sizeof(Project::name) + sizeof(Project::hand) + sizeof(Project::minted) <= 2 * kPiece, "a hold is as long as a Ground or two, never as the song");

}  // namespace songswap
}  // namespace app
