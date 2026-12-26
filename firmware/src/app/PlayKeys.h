#pragma once
// KEYS: the lane keys as a keyboard for the lane picked, on the pages that shape its sound (nine dots + the tuning fork; L ends it). Keys 1 to 8 are the
// song's scale from the key note to its octave, nine dots a semitone above them, 9 and 10 an octave down and up. The notes are semitones from the key
// note, whatever the lane's PITCH says, so the row is the same on every lane.
#include <stdint.h>

#include "app/Harmony.h"
#include "core/Capacity.h"

namespace app {

struct PlayKeys {
    static constexpr int kNotes = 8, kDown = 8, kUp = 9;   // count-ok: the keys that are notes, then the two that move them
    static constexpr int kOctaves = 3;                     // either way
    bool on = false;
    bool sharp = false;                 // a note was played while nine dots is held: until it is let go, the other keys are themselves
    bool came = false;                  // the press that began it opened SOURCE
    int8_t rests = -1;                  // the lane whose own steps wait while it is played, -1 none
    uint32_t restAt = 0;                // when a key of it was last down
    int8_t octave[cap::kLanes] = {};

    // Semitones from the key note, or -1: a scale with fewer notes leaves the keys before the octave empty. SCALE OFF: MAJOR's, as its chords are.
    static int step(int scale, int key) {
        const Scale& s = kScales[scale > 0 && scale < kScaleCount ? scale : kScaleMajor];
        return key == kNotes - 1 ? 12 : key < s.count ? s.deg[key] : -1;
    }
    // The key note a lane is played from: its ROOT's, an octave away for every octave BASE is
    static int tonic(const LaneHead& h, uint8_t role, int key, int scale) {
        const Follow f = Harmony::followOf(h, role);
        return laneTonic(h.root, key) + (f == Follow::Free ? 0 : 12 * floorDiv(h.base, f == Follow::Chord ? kTriad : scaleSteps(scale)));
    }
};

}  // namespace app
