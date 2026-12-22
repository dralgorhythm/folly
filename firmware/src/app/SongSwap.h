// A song changed on the bar (W35; the design: audits/set-1222/song-on-bar-design.md in the project files). The song chosen while another plays
// waits in a second Project (Transport::song.other, a Project of its own); on the bar line the two change places, so what plays goes on and UNDO is the same change
// again. Stopped, a song loads as it always did (CardStore::takePeek).
//
// Two halves, and every byte of a Project is in exactly one of them or is the device's own (app/ProjectParts.h holds the order):
//   - first(): what a step can read in the new song's first bar. The audio interrupt's, on the bar line: tempo, swing, key, scale and master,
//     the ten sounds, the effects, the Ground it starts on, and the slice maps, loop fits and phrases either song uses.
//   - rest(): the other Grounds, the song row, the knob moves, the hand, the minted cards, the name. The main loop's, straight after, a piece
//     under a hold of its own: nothing reads them until a Ground is queued, a row runs or a key is pressed, and the landing leaves none of
//     those on.
// A song with a row plays it from the line (`row`): then the row and as many of its changes as either song has are first()'s too (1.4 KB at
// most), and rest() takes what is left of that list (bytes past its count, which nothing reads, still change places: an exchange is whole).
// The knob moves (10 KB) stay the main loop's: the sequencer moves no song knob until `settled` says they are in, then takes them up where
// the song is (Sequencer::rowStep). Measured on the emulator: with them on the line the worst landing was 82,000 instructions of a block's 180,000.
// An exchange, not a copy: a copy would need a third Project to keep the old song in.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/Model.h"
#include "app/ProjectParts.h"
#include "core/Cold.h"

namespace app {

// What the main loop and the sequencer tell each other (Transport::song). One change waits at a time.
// Which of the song's slice maps, loop fits and phrases the bar line itself brings (a bit each): those its first Ground can play at once.
// The rest follow in the main loop's first piece. All of them unless the main loop has looked (songswap::needs).
struct SongNeed {
    uint16_t phrases = 0xFFFF, slices = 0xFFFF;   // count-ok: every bit
    uint32_t loops = 0xFFFFFFFF;                  // count-ok: every bit
};
static_assert(cap::kProjectPhrases <= 16 && kSliceMaps <= 16 && kLoopFits <= 32, "SongNeed has a bit for each");   // count-ok: the bits of SongNeed
struct SongSwapLog {
    volatile uint8_t posted = 0;    // changes posted (main loop); a landing's `v`
    volatile uint8_t landed = 0;    // changes landed (sequencer): the first half is done
    volatile uint8_t settled = 0;   // landings the main loop has finished: all of the song is in (the sequencer reads it for the knob moves)
    Project* other = nullptr;       // the song that waits, then the one that left. Null: this build keeps none (songs change stopped)
    volatile uint8_t ground = 0;    // the Ground the song that waits starts on (main loop): its first, or the one UNDO left it on
    volatile uint8_t left = 0;      // the Ground the song that left was on (sequencer, before `landed`)
    volatile uint8_t row = 0;       // the song that waits has a song row and plays it from its first slot (main loop): `ground` is that slot's
    SongNeed need;                  // what the bar line brings of its slices, loops and phrases (main loop, before `posted`; both halves go by it)
    bool waits() const { return posted != landed; }
};

namespace songswap {

// `n` bytes change places, a word at a time where both are aligned alike (every part of a Project is): four memory accesses a word. (Through a
// buffer on the stack and three memcpy it was six, and 2.2 instructions a byte on the emulator.)
inline void exchange(void* a, void* b, size_t n) {
    auto* x = static_cast<uint8_t*>(a);
    auto* y = static_cast<uint8_t*>(b);
    constexpr size_t kWord = sizeof(uint32_t);
    if ((((uintptr_t)x ^ (uintptr_t)y) & (kWord - 1)) == 0) {   // (the same place in two projects: both reach a word's start together)
        for (; n && ((uintptr_t)x & (kWord - 1)); ++x, ++y, --n) { const uint8_t t = *x; *x = *y; *y = t; }
        for (; n >= kWord; x += kWord, y += kWord, n -= kWord) {
            uint32_t p, q;
            memcpy(&p, x, kWord);
            memcpy(&q, y, kWord);
            memcpy(x, &q, kWord);
            memcpy(y, &p, kWord);
        }
    }
    for (; n; ++x, ++y, --n) { const uint8_t t = *x; *x = *y; *y = t; }
}
template <typename T>
inline void exchange(T& a, T& b) { exchange(&a, &b, sizeof(T)); }

// (The fields' order, and what to decide for a new one: app/ProjectParts.h.)
constexpr size_t kHeadFrom = offsetof(Project, bpm), kHeadTo = offsetof(Project, hand);   // bpm, swing, key, scale, master, TEMP's two
constexpr size_t kTailFrom = offsetof(Project, rowKits), kTailTo = offsetof(Project, kit);   // the row's kit names and its counts

// The slice maps, loop fits and phrases in use in either song: those `need` names (`needed`), or the others. Returns the bytes.
inline size_t samplesAndPhrases(Project& a, Project& b, const SongNeed& need, bool needed) {
    size_t n = 0;
    for (int i = 0; i < kSliceMaps; ++i)
        if ((a.slices[i].sample >= 0 || b.slices[i].sample >= 0) && (need.slices >> i & 1) == needed) exchange(a.slices[i], b.slices[i]), n += sizeof a.slices[i];
    for (int i = 0; i < kLoopFits; ++i)
        if ((a.loops[i].sample >= 0 || b.loops[i].sample >= 0) && (need.loops >> i & 1) == needed) exchange(a.loops[i], b.loops[i]), n += sizeof a.loops[i];
    for (int i = 0; i < cap::kProjectPhrases; ++i)
        if ((a.phrases[i].id || b.phrases[i].id) && (need.phrases >> i & 1) == needed) exchange(a.phrases[i], b.phrases[i]), n += sizeof a.phrases[i];
    return n;
}
// What Ground `ground` of `next` can play the moment it lands: its lanes' phrases, and the slices and loops of their samples and of the
// samples its steps lock. The main loop's, before it posts the change. (Not for a song that lands under a card, which can give a lane
// another sample or phrase on the same line, or with a kit: that one brings all, as SongNeed starts.)
inline SongNeed needs(const Project& next, int ground) {
    SongNeed need{0, 0, 0};
    const Ground& g = next.grounds[ground];
    const auto sample = [&](int s) {
        for (int i = 0; i < kSliceMaps; ++i) if (next.slices[i].sample == s) need.slices |= (uint16_t)(1u << i);
        for (int i = 0; i < kLoopFits; ++i) if (next.loops[i].sample == s) need.loops |= 1u << i;
    };
    for (int l = 0; l < cap::kLanes; ++l) {
        if (const int at = g.lanes[l].phrase ? findPhrase(next, g.lanes[l].phrase) : -1; at >= 0) need.phrases |= (uint16_t)(1u << at);
        if (!core::playsSample(next.sounds[l].engine)) continue;
        sample(next.sounds[l].params[0]);
        for (int k = 0; k < g.nLocks; ++k)
            if (g.locks[k].pos / cap::kMaxSteps == l && g.locks[k].key == lockKey(PG_SMP, 0)) sample(g.locks[k].value);
    }
    return need;
}

// The audio interrupt's half (or the main loop's with the audio held). Returns the bytes that changed places, for the cost's test.
inline size_t usedRowEvents(const Project& a, const Project& b) { const size_t n = a.nRowEvents > b.nRowEvents ? a.nRowEvents : b.nRowEvents; return (n < cap::kRowEvents ? n : cap::kRowEvents) * sizeof(RowEvent); }
DBOY_COLD inline size_t first(Project& a, Project& b, int ground = 0, bool row = false, SongNeed need = {}) {
    size_t n = kHeadTo - kHeadFrom;
    exchange((uint8_t*)&a + kHeadFrom, (uint8_t*)&b + kHeadFrom, n);
    if (row) {   // (before the counts change places: both halves measure the list by the longer of the two, which an exchange leaves as it was)
        const size_t ev = usedRowEvents(a, b);
        exchange(a.row, b.row);
        exchange(a.rowEvents, b.rowEvents, ev);
        exchange((uint8_t*)&a + kTailFrom, (uint8_t*)&b + kTailFrom, kTailTo - kTailFrom);
        n += sizeof a.row + ev + (kTailTo - kTailFrom);
    }
    exchange(a.sounds, b.sounds);
    exchange(a.fx, b.fx);
    exchange(a.grounds[ground], b.grounds[ground]);
    exchange(a.kit, b.kit);
    exchange(a.clock, b.clock);
    n += sizeof a.sounds + sizeof a.fx + sizeof a.grounds[0] + sizeof a.kit + sizeof a.clock;
    return n + samplesAndPhrases(a, b, need, true);
}

// The main loop's half, in pieces: piece `i` of kRestPieces. No piece is longer than a Ground.
constexpr int kRestPieces = cap::kGrounds - 1 + 5;
constexpr size_t kPiece = sizeof(Ground);
inline void rest(Project& a, Project& b, int i, int ground = 0, bool row = false, SongNeed need = {}) {   // `ground`, `row`, `need`: as first() was given
    if (i-- == 0) { samplesAndPhrases(a, b, need, false); return; }   // (first: what a later Ground plays is in before anything can ask for it)
    if (i < cap::kGrounds - 1) { const int g = i < ground ? i : i + 1; exchange(a.grounds[g], b.grounds[g]); return; }
    const int piece = i - (cap::kGrounds - 1);
    if (row && piece > 2) {   // (what first() left of the row's changes)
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
        case 2: exchange((uint8_t*)&a.moves + sizeof a.moves / 2, (uint8_t*)&b.moves + sizeof a.moves / 2, sizeof a.moves - sizeof a.moves / 2); break;
        default:
            exchange(a.row, b.row);
            exchange(a.rowEvents, b.rowEvents);
            exchange((uint8_t*)&a + kTailFrom, (uint8_t*)&b + kTailFrom, kTailTo - kTailFrom);
            break;
    }
}
static_assert(sizeof(Project::moves) / 2 + 1 <= 2 * kPiece && sizeof(Project::row) + sizeof(Project::rowEvents) <= 2 * kPiece &&
              sizeof(Project::name) + sizeof(Project::hand) + sizeof(Project::minted) <= 2 * kPiece &&
              sizeof(Project::slices) + sizeof(Project::loops) + sizeof(Project::phrases) <= 2 * kPiece, "a hold is as long as a Ground or two, never as the song");

}  // namespace songswap
}  // namespace app
