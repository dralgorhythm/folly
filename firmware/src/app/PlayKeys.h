#pragma once
// KEYS: the lane keys as a keyboard for the lane picked, on the pages that shape its sound (nine dots + the tuning fork; L ends it). Keys 1 to 8 are the
// song's scale from the key note to its octave, nine dots a semitone above them, 9 and 10 an octave down and up. The notes are semitones from the key
// note, whatever the lane's PITCH says, so the row is the same on every lane.
#include <stdint.h>

#include "app/Harmony.h"
#include "core/Capacity.h"

namespace app {

// The notes left on (the dot): they play by themselves until they are put out. One alone is struck every half bar, two or more take turns in eighths,
// in the order they were lit; each sounds until the next. Semitones from the key note, so a turn of ROOT or KEY takes them along. The panel has one
// and the sequencer has one, told by the same LiveHits.
struct Lit {
    static constexpr int kMost = 8;   // count-ok: a hand's worth, and as many as there are note keys
    static constexpr int kTurn = cap::kStepsPerBeat / 2;   // an eighth
    uint8_t n = 0, lane = 0;
    int8_t note[kMost] = {};
    int find(int v) const { for (int i = 0; i < n; ++i) if (note[i] == v) return i; return -1; }
    void add(int v) { note[n++] = (int8_t)v; }
    void drop(int i) { for (--n; i < n; ++i) note[i] = note[i + 1]; }
    int every() const { return n > 1 ? kTurn : cap::kStepsPerBar / 2; }   // steps from one strike to the next
};

struct PlayKeys {
    static constexpr int kNotes = 8, kDown = 8, kUp = 9;   // count-ok: the keys that are notes, then the two that move them
    static constexpr int kOctaves = 3;                     // either way
    bool on = false;
    bool latch = false;                 // the dot: a key lights its note, or puts it out
    Lit lit;
    bool sharp = false;                 // a note was played while nine dots is held: until it is let go, the other keys are themselves
    uint32_t plain = 0;                 // a bit a key that went down as itself, though nine dots was held
    bool came = false;                  // the press that began it opened SOURCE
    uint16_t down = 0;                  // the keys that sound
    int8_t lane[kNotes] = {};           // ... and whose note each is
    uint32_t playedAt[cap::kLanes] = {};   // when a key of the lane was last down: its own steps wait (Transport::rests) until a bar after it
    int8_t octave[cap::kLanes] = {};

    // Semitones from the key note, or -1: a scale with fewer notes leaves the keys before the octave empty. SCALE OFF: MAJOR's, as its chords are.
    static int step(int scale, int key) {
        const Scale& s = kScales[scale > 0 && scale < kScaleCount ? scale : kScaleMajor];
        return key == kNotes - 1 ? 12 : key < s.count ? s.deg[key] : -1;
    }
    // The key note a lane is played from: its ROOT's, an octave away for every octave BASE is
    __attribute__((noinline)) static int tonic(const LaneHead& h, uint8_t role, int key, int scale) {
        const Follow f = Harmony::followOf(h, role);
        return laneTonic(h.root, key) + (f == Follow::Free ? 0 : 12 * floorDiv(h.base, f == Follow::Chord ? kTriad : scaleSteps(scale)));
    }
};

}  // namespace app
