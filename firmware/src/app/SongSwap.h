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
// Which of the song's phrases the bar line itself brings (a bit each): those its first Ground plays. The rest follow in the main loop's
// first piece. All of them unless the main loop has looked (songswap::needs).
struct SongNeed {
    uint16_t phrases = 0xFFFF;   // count-ok: every bit
};
static_assert(cap::kProjectPhrases <= 16, "SongNeed has a bit for each");   // count-ok: the bits of SongNeed
// What first() brings of the song that waits, copied out of SDRAM before the line (songswap::stage): the board's fast memory holds it, so
// the bar line reads and writes one song there and not two. The old song's bytes are in it after the landing, until songswap::unstage.
struct SongUses {   // the parts of a song that have something in them (a bit each)
    uint16_t phrases = 0, slices = 0;
    uint32_t loops = 0;
    uint8_t events = 0;   // changes in its row
};
struct SongStage {
    static constexpr size_t kBytes = offsetof(Project, hand) - offsetof(Project, bpm) + offsetof(Project, kit) - offsetof(Project, rowKits) + sizeof(Project::row) +
        sizeof(Project::rowEvents) + sizeof(Project::sounds) + sizeof(Project::fx) + sizeof(Ground) + sizeof(Project::kit) + sizeof(Project::clock) + sizeof(Project::loud) +
        sizeof(Project::slices) + sizeof(Project::loops) + sizeof(Project::phrases);
    static constexpr size_t kPad = 12;   // what lying as far from a word's start as in the project adds (the test measures it)
    SongUses uses;
    alignas(uint32_t) uint8_t bytes[kBytes + kPad];
};
struct SongSwapLog {
    volatile uint8_t posted = 0;    // changes posted (main loop); a landing's `v`
    volatile uint8_t landed = 0;    // changes landed (sequencer): the first half is done
    volatile uint8_t settled = 0;   // landings the main loop has finished: all of the song is in (the sequencer reads it for the knob moves)
    Project* other = nullptr;       // the song that waits, then the one that left. Null: this build keeps none (songs change stopped)
    SongStage* stage = nullptr;     // where the song that waits is made ready. Null: the line changes the two projects' places themselves
    bool staged = false;            // it is (main loop, before `posted`; cleared when the old song is out of it)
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

// The phrases Ground `ground` of `next` plays the moment it lands: its lanes', and those of `now` with the same number at another place (a
// player's own are numbered from the start in every song: the old one left there would be found first). The main loop's, before it posts the
// change. (A song whose row lands a card on that line, which can give a lane another phrase there, brings all: Ui::songNeeds.)
DBOY_COLD __attribute__((noinline)) inline SongNeed needs(const Project& now, const Project& next, int ground) {
    SongNeed need{0};
    const auto bring = [&](int at) { if (at >= 0) need.phrases |= (uint16_t)(1u << at); };
    for (const LaneHead& h : next.grounds[ground].lanes) {
        bring(findPhrase(next, h.phrase));
        bring(findPhrase(now, h.phrase));
    }
    return need;
}

inline size_t usedRowEvents(const Project& a, const Project& b) { const size_t n = a.nRowEvents > b.nRowEvents ? a.nRowEvents : b.nRowEvents; return (n < cap::kRowEvents ? n : cap::kRowEvents) * sizeof(RowEvent); }
static_assert(kSliceMaps <= 16 && kLoopFits <= 32, "SongUses has a bit for each");   // count-ok: the bits of SongUses
DBOY_COLD inline SongUses uses(const Project& p) {
    SongUses u;
    for (int i = 0; i < cap::kProjectPhrases; ++i) u.phrases |= (uint16_t)((p.phrases[i].id != 0) << i);
    for (int i = 0; i < kSliceMaps; ++i) u.slices |= (uint16_t)((p.slices[i].sample >= 0) << i);
    for (int i = 0; i < kLoopFits; ++i) u.loops |= (uint32_t)(p.loops[i].sample >= 0) << i;
    u.events = (uint8_t)(p.nRowEvents < cap::kRowEvents ? p.nRowEvents : cap::kRowEvents);
    return u;
}
// The parts of the interrupt's half, in order: where each is in the project, and how many of what size. The first three only when the song
// that comes plays its row; `grounds` is the one Ground it starts on; the last three, one by one, only those either song uses.
struct FirstPart { uint32_t at; uint16_t bytes, count; };
enum FirstRow : uint8_t { FP_ROW, FP_EVENTS, FP_TAIL, FP_HEAD, FP_SOUNDS, FP_FX, FP_GROUND, FP_KIT, FP_CLOCK, FP_LOUD, FP_SLICES, FP_LOOPS, FP_PHRASES, FP_COUNT };
constexpr FirstPart kFirstParts[] = {
    {offsetof(Project, row), sizeof(Project::row), 1},
    {offsetof(Project, rowEvents), sizeof(Project::rowEvents), 1},
    {kTailFrom, kTailTo - kTailFrom, 1},
    {kHeadFrom, kHeadTo - kHeadFrom, 1},
    {offsetof(Project, sounds), sizeof(Project::sounds), 1},
    {offsetof(Project, fx), sizeof(Project::fx), 1},
    {offsetof(Project, grounds), sizeof(Ground), 1},
    {offsetof(Project, kit), sizeof(Project::kit), 1},
    {offsetof(Project, clock), sizeof(Project::clock), 1},
    {offsetof(Project, loud), sizeof(Project::loud), 1},
    {offsetof(Project, slices), sizeof(SliceMap), kSliceMaps},
    {offsetof(Project, loops), sizeof(LoopFit), kLoopFits},
    {offsetof(Project, phrases), sizeof(Phrase), cap::kProjectPhrases},
};
static_assert(sizeof kFirstParts / sizeof kFirstParts[0] == FP_COUNT, "a row each");
static_assert(sizeof(SliceMap) % 4 == 0 && sizeof(LoopFit) % 4 == 0 && sizeof(Phrase) % 4 == 0, "a list's own lie word by word");
enum class Pass : uint8_t { Exchange, ToStage, FromStage };
// One walk for all who go over the parts, so what is staged and what the line brings can't drift. `stage`: they lie there one after another,
// each as far from a word's start as it is in the project (exchange() then takes words). Without one, `b` is a project too.
DBOY_COLD inline size_t firstPass(Pass pass, Project& a, uint8_t* b, bool stage, int ground, bool row, const SongUses& u) {
    size_t n = 0, to = 0;
    for (int k = row ? FP_ROW : FP_HEAD; k < FP_COUNT; ++k) {
        const FirstPart& part = kFirstParts[k];
        const uint32_t used = k == FP_SLICES ? u.slices : k == FP_LOOPS ? u.loops : k == FP_PHRASES ? u.phrases : 1u;
        size_t at = part.at + (k == FP_GROUND ? (size_t)ground * sizeof(Ground) : 0);
        for (int i = 0; i < part.count; ++i, at += part.bytes) {
            if (pass == Pass::Exchange && !(used >> i)) {   // (none of the rest is in use: every one of a list is as long as words)
                to += (size_t)(part.count - i) * part.bytes;
                break;
            }
            to += (at - to) & (sizeof(uint32_t) - 1);
            uint8_t *x = (uint8_t*)&a + at, *y = b + (stage ? to : at);
            to += part.bytes;
            if (pass == Pass::ToStage) memcpy(y, x, part.bytes);
            else if (pass == Pass::FromStage) memcpy(x, y, part.bytes);
            else if (used >> i & 1) {
                const size_t some = k == FP_EVENTS ? u.events * sizeof(RowEvent) : part.bytes;
                exchange(x, y, some);
                n += some;
            }
        }
    }
    return pass == Pass::Exchange ? n : to;
}
// The main loop's, before the change is posted: the coming song's half into the stage. And after the landing, before rest(): the old song's out
// of it. Return how much of the stage they use.
inline size_t stage(SongStage& s, Project& next, int ground, bool row) {
    s.uses = uses(next);
    return firstPass(Pass::ToStage, next, s.bytes, true, ground, row, s.uses);
}
inline void unstage(SongStage& s, Project& other, int ground, bool row) { firstPass(Pass::FromStage, other, s.bytes, true, ground, row, s.uses); }

// The audio interrupt's half (or the main loop's with the audio held), with the song that waits where it is or, `from` given, in the stage.
// Returns the bytes that changed places, for the cost's test.
DBOY_COLD inline size_t first(Project& a, Project& b, int ground = 0, bool row = false, SongNeed need = {}, SongStage* from = nullptr) {
    const SongUses was = uses(a);
    SongUses u = from ? from->uses : uses(b);
    u.phrases = (uint16_t)((u.phrases | was.phrases) & need.phrases);   // (those the line needs; rest() the others)
    u.slices |= was.slices;
    u.loops |= was.loops;
    if (was.events > u.events) u.events = was.events;   // (both halves measure the list by the longer of the two)
    return firstPass(Pass::Exchange, a, from ? from->bytes : (uint8_t*)&b, from != nullptr, ground, row, u);
}

// The main loop's half, in pieces: piece `i` of kRestPieces. No piece is longer than a Ground.
constexpr int kRestPieces = cap::kGrounds - 1 + 5;
constexpr size_t kPiece = sizeof(Ground);
inline void rest(Project& a, Project& b, int i, int ground = 0, bool row = false, SongNeed need = {}) {   // `ground`, `row`, `need`: as first() was given
    if (i-- == 0) {
        for (int k = 0; k < cap::kProjectPhrases; ++k)
            if ((a.phrases[k].id || b.phrases[k].id) && !(need.phrases >> k & 1)) exchange(a.phrases[k], b.phrases[k]);
        return;
    }   // (first: what a later Ground plays is in before anything can ask for it)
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
              sizeof(Project::name) + sizeof(Project::hand) + sizeof(Project::minted) <= 2 * kPiece && sizeof(Project::phrases) <= 2 * kPiece, "a hold is as long as a Ground or two, never as the song");

}  // namespace songswap
}  // namespace app
