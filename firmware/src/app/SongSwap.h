// A song changed on the bar (W35; the design: audits/set-1222/song-on-bar-design.md in the project files). The song chosen while another plays
// waits in a second Project (Transport::song.other, a Project of its own); on the bar line the two change places, so what plays goes on and UNDO is the same change
// again. Stopped, a song loads as it always did (CardStore::takePeek).
//
// Two halves, and every byte of a Project is in exactly one of them or is the device's own (app/ProjectParts.h holds the order):
//   - first(): what a step can read in the new song's first bar. The audio interrupt's, on the bar line: tempo, swing, key, scale and master,
//     the ten sounds, the effects, what is filled in of the Ground it starts on, and the slice maps, loop fits and phrases a step can ask for (SongNeed).
//   - rest(): the rest of that Ground, the other Grounds, the song row, the knob moves, the hand, the minted cards, the name. The main loop's, straight after, a piece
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
// What of the coming song the bar line itself brings where the song may hold far more: the steps and locks its first Ground has, the phrases that
// plays, and the slice maps and loop fits either song uses. Looked up by the main loop before it posts the change (songswap::needs), as looking on
// the line takes a tenth of its time; what is left comes with the main loop's pieces. As it stands: all there is.
struct SongNeed {
    uint32_t loops = ~0u;
    uint16_t phrases = 0xFFFF, slices = 0xFFFF;   // count-ok: every bit (and one each, as in `loops`)
    uint16_t locks = cap::kGroundLocks;
    uint8_t len[cap::kLanes];   // steps of each lane
    SongNeed() { for (uint8_t& n : len) n = cap::kMaxSteps; }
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
    SongNeed need;                  // what the bar line brings of its phrases (main loop, before `posted`; both halves go by it)
    // The songs of a set play equally loud (matches), in quarter dB (Project::loud)
    volatile bool back = false;     // UNDO or REDO brings back the song that left: at the level it had (main loop)
    volatile int8_t match = 0;      // what the song that plays is turned up by; 0 after a load while stopped: as it was saved
    volatile int8_t matchWas = 0;   // ... and the one that left
    volatile uint8_t loud = 0;      // how loud the song that plays is without that, measured (audio interrupt); 0: not yet, or only with lanes held back
    volatile uint8_t fresh = 0;     // songs loaded while stopped: another one is measured from there (main loop)
    uint8_t set = 0;                // the level every song is turned to: its first song's, kept until one is loaded while stopped; 0: not known yet
    static constexpr int kMostUp = 36, kMostDown = 48;   // 9 dB up at most: the limiter takes the peaks; 12 down
    // Project::loud of each, on the line. One not known: nothing to match, the turn stays as it is. Not matched to what the song that leaves was
    // just heard at: that is ENERGY and mutes too, a set thins out before each change, and every such difference would add to the last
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

// `n` bytes change places, a word at a time where both are aligned alike (every part of a Project is): four memory accesses a word. (Through a
// buffer on the stack and three memcpy it was six, and 2.2 instructions a byte on the emulator.)
inline void exchange(void* a, void* b, size_t n) {
    auto* x = static_cast<uint8_t*>(a);
    auto* y = static_cast<uint8_t*>(b);
    constexpr size_t kWord = sizeof(uint32_t);
    if ((((uintptr_t)x ^ (uintptr_t)y) & (kWord - 1)) == 0) {   // (the same place in two projects: both reach a word's start together)
        for (; n && ((uintptr_t)x & (kWord - 1)); ++x, ++y, --n) { const uint8_t t = *x; *x = *y; *y = t; }
        const auto word = [](uint8_t* c, uint8_t* d) {
            uint32_t p, q;
            memcpy(&p, c, kWord);
            memcpy(&q, d, kWord);
            memcpy(c, &q, kWord);
            memcpy(d, &p, kWord);
        };
        for (; n >= 4 * kWord; x += 4 * kWord, y += 4 * kWord, n -= 4 * kWord) {   // (four a turn: the loop's own work was three instructions in seven)
            word(x, y);
            word(x + kWord, y + kWord);
            word(x + 2 * kWord, y + 2 * kWord);
            word(x + 3 * kWord, y + 3 * kWord);
        }
        for (; n >= kWord; x += kWord, y += kWord, n -= kWord) word(x, y);
    }
    for (; n; ++x, ++y, --n) { const uint8_t t = *x; *x = *y; *y = t; }
}
template <typename T>
inline void exchange(T& a, T& b) { exchange(&a, &b, sizeof(T)); }

// (The fields' order, and what to decide for a new one: app/ProjectParts.h.)
constexpr size_t kHeadFrom = offsetof(Project, bpm), kHeadTo = offsetof(Project, hand);   // bpm, swing, key, scale, master, TEMP's two
constexpr size_t kTailFrom = offsetof(Project, rowKits), kTailTo = offsetof(Project, kit);   // the row's kit names and its counts

// Where a song that comes in starts: on its first slot's Ground, or, with no row, on its first Ground, which loops.
struct SongStart { uint8_t ground; bool row; };
inline SongStart startOf(const Project& next) {
    const uint8_t g = next.row[0].ground;
    return next.rowLen && g < kGrounds ? SongStart{g, true} : SongStart{0, false};
}

// What the line brings of `next`, which comes in on its Ground `ground`. The phrases: its lanes', and those of `now` with the same number at another
// place (a player's own are numbered from the start in every song: the old one left there would be found first), or `all` either song has, for a
// row that lands a card on that line, which can give a lane another. The main loop's, before it posts the change.
DBOY_COLD __attribute__((noinline)) inline SongNeed needs(const Project& now, const Project& next, int ground, bool all = false) {
    constexpr int kSpare = 8;   // locks a hand may add before the main loop has brought the rest
    SongNeed need;
    need.phrases = need.slices = 0;
    need.loops = 0;
    const auto bring = [&](int at) { if (at >= 0) need.phrases |= (uint16_t)(1u << at); };
    const Ground& g = next.grounds[ground];
    for (int l = 0; l < cap::kLanes; ++l) {
        need.len[l] = g.lanes[l].len < cap::kMaxSteps ? g.lanes[l].len : cap::kMaxSteps;
        bring(findPhrase(next, g.lanes[l].phrase));
        bring(findPhrase(now, g.lanes[l].phrase));
    }
    if (g.nLocks + kSpare < cap::kGroundLocks) need.locks = (uint16_t)(g.nLocks + kSpare);
    for (const Project* p : {&now, &next}) {
        for (int i = 0; all && i < cap::kProjectPhrases; ++i) if (p->phrases[i].id) bring(i);
        for (int i = 0; i < kSliceMaps; ++i) need.slices |= (uint16_t)((p->slices[i].sample >= 0) << i);
        for (int i = 0; i < kLoopFits; ++i) need.loops |= (uint32_t)(p->loops[i].sample >= 0) << i;
    }
    return need;
}

inline size_t usedRowEvents(const Project& a, const Project& b) { const size_t n = a.nRowEvents > b.nRowEvents ? a.nRowEvents : b.nRowEvents; return (n < cap::kRowEvents ? n : cap::kRowEvents) * sizeof(RowEvent); }
// The parts of the interrupt's half, in order: where each is in the project, and how many of what size. The first three only when the song
// that comes plays its row; `grounds` is the one Ground it starts on, but for its steps and locks (groundSteps); the last three, one by one, only those SongNeed names.
constexpr size_t kStepsAt = offsetof(Ground, steps), kLocksTo = offsetof(Ground, locks) + sizeof(Ground::locks);
struct FirstPart { uint32_t at; uint16_t bytes, count; };
enum FirstRow : uint8_t { FP_ROW, FP_EVENTS, FP_TAIL, FP_HEAD, FP_SOUNDS, FP_FX, FP_GROUND, FP_MARKS, FP_KIT, FP_CLOCK, FP_LOUD, FP_SLICES, FP_LOOPS, FP_PHRASES, FP_COUNT };
inline constexpr FirstPart kFirstParts[] = {
    {offsetof(Project, row), sizeof(Project::row), 1},
    {offsetof(Project, rowEvents), sizeof(Project::rowEvents), 1},
    {kTailFrom, kTailTo - kTailFrom, 1},
    {kHeadFrom, kHeadTo - kHeadFrom, 1},
    {offsetof(Project, sounds), sizeof(Project::sounds), 1},
    {offsetof(Project, fx), sizeof(Project::fx), 1},
    {offsetof(Project, grounds), kStepsAt, 1},
    {offsetof(Project, grounds) + kLocksTo, sizeof(Ground) - kLocksTo, 1},
    {offsetof(Project, kit), sizeof(Project::kit), 1},
    {offsetof(Project, clock), sizeof(Project::clock), 1},
    {offsetof(Project, loud), sizeof(Project::loud), 1},
    {offsetof(Project, slices), sizeof(SliceMap), kSliceMaps},
    {offsetof(Project, loops), sizeof(LoopFit), kLoopFits},
    {offsetof(Project, phrases), sizeof(Phrase), cap::kProjectPhrases},
};
static_assert(sizeof kFirstParts / sizeof kFirstParts[0] == FP_COUNT, "a row each");
static_assert(sizeof(SliceMap) % 4 == 0 && sizeof(LoopFit) % 4 == 0 && sizeof(Phrase) % 4 == 0, "a list's own lie word by word");
constexpr size_t kStepsTo = kStepsAt + sizeof(Ground::steps), kGap = offsetof(Ground, locks) - kStepsTo;   // (a byte the compiler left between the two)
// A Ground's steps and locks: those the line needs (`line`), or the others
DBOY_COLD __attribute__((noinline)) inline size_t groundSteps(Ground& a, Ground& b, const SongNeed& need, bool line) {
    size_t n = 0;
    const auto part = [&](auto* x, auto* y, int count, int all) {
        const int from = line ? 0 : count, some = line ? count : all - count;
        exchange(x + from, y + from, some * sizeof *x);
        n += some * sizeof *x;
    };
    for (int l = 0; l < cap::kLanes; ++l) part(&a.steps[stepPos(l, 0)], &b.steps[stepPos(l, 0)], need.len[l], cap::kMaxSteps);
    part(a.locks, b.locks, need.locks, cap::kGroundLocks);
    if (!line) exchange((uint8_t*)&a + kStepsTo, (uint8_t*)&b + kStepsTo, kGap);
    return n;
}
// The slice maps, loop fits and phrases: those the line needs, or the others
DBOY_COLD __attribute__((noinline)) inline size_t lists(Project& a, Project& b, const SongNeed& need, bool line) {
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
// The audio interrupt's half (or the main loop's with the audio held). Returns the bytes that changed places, for the cost's test.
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

// The main loop's half, in pieces: piece `i` of kRestPieces. No piece is longer than a Ground.
constexpr int kRestPieces = cap::kGrounds - 1 + 6;
constexpr size_t kPiece = sizeof(Ground);
inline void rest(Project& a, Project& b, int i, int ground = 0, bool row = false, const SongNeed& need = {}) {   // `ground`, `row`, `need`: as first() was given
    if (i-- == 0) { lists(a, b, need, false); return; }   // (first: what a later Ground plays is in before anything can ask for it)
    if (i-- == 0) { groundSteps(a.grounds[ground], b.grounds[ground], need, false); return; }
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
              sizeof(Project::name) + sizeof(Project::hand) + sizeof(Project::minted) <= 2 * kPiece && sizeof(Project::phrases) + sizeof(Project::slices) + sizeof(Project::loops) <= 2 * kPiece, "a hold is as long as a Ground or two, never as the song");

}  // namespace songswap
}  // namespace app
