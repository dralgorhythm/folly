#ifndef __APP_STEPNOTE_H
#define __APP_STEPNOTE_H

#include "app/Binding.h"   // energyName
#include "app/Energy.h"
#include "app/Fmt.h"
#include "app/Model.h"
#include "app/Theory.h"

namespace app {

// What a synth step's stored note means on screen (H04c, design 14.5): on a FREE lane semitones over ROOT, snapped to the project scale; on
// a KEY lane a scale degree counted from BASE ("III"); on a CHORD lane a tone of whatever chord sounds ("3RD"), so it has no fixed pitch.
// One home for the knob, the STEPS grid and the tracker.
inline Follow stepFollow(const LaneHead& ln) {
    const Follow f = (Follow)ln.pitch;
    return f == Follow::Key || f == Follow::Chord ? f : Follow::Free;
}

// The MIDI note the step plays, or -1 on a CHORD lane (it follows the chord).
inline int stepPitch(const Project& pj, const LaneHead& ln, int note) {
    switch (stepFollow(ln)) {
        case Follow::Key: return clampi(degreeNote(laneTonic(ln.root, pj.key), pj.scale, ln.base + note), 0, 127);
        case Follow::Chord: return -1;
        default: return clampi(scaleNote(ln.root + note, pj.key, pj.scale), 0, 127);
    }
}

// Where a picture puts it: its note, or on a CHORD lane its number over the lane's root
inline int drawnPitch(const Project& pj, const LaneHead& ln, int note) {
    const int own = stepPitch(pj, ln, note);
    return own < 0 ? clampi(ln.root + note, 0, 127) : own;
}

// The next note of the scale up or down (dir 1 or -1) that is not the one playing now, or `note` at the end of its range: a note outside the scale plays as its
// neighbour, so going to that neighbour would change nothing you can hear.
inline int nextInScale(const Project& pj, int root, int note, int dir) {
    const int now = scaleNote(root + note, pj.key, pj.scale);
    for (int n = note + dir; n >= lim::kNote.lo && n <= lim::kNote.hi; n += dir)
        if (root + n != now && scaleNote(root + n, pj.key, pj.scale) == root + n) return n;
    return note;
}

// A KEY or CHORD step's degree: "III", "III +1" (an octave up), "DEG 4" in a scale of other than seven steps, "3RD", "ROOT -1". False on
// a FREE lane (its number is the semitones).
template <int N>
inline bool stepDegree(const Project& pj, const LaneHead& ln, int note, Str<N>& out) {
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char* const kTones[] = {"ROOT", "3RD", "5TH"};
    const Follow f = stepFollow(ln);
    if (f == Follow::Free) return false;
    const int notch = ln.base + note, steps = scaleSteps(pj.scale), n = f == Follow::Key ? steps : kTriad, oct = floorDiv(notch, n);
    if (f == Follow::Chord) out.add(kTones[mod(notch, n)]);
    else if (steps == 7) out.add(kNumerals[mod(notch, n)]);   // count-ok: a seven-step scale has numerals
    else out.add("DEG ").num(mod(notch, n) + 1);
    if (oct) out.ch(' ').sgn(oct);
    return true;
}

// The levels a step plays at, in the ENERGY knob's words: "ALL", "PEAK", "LIFT UP", "TO GROUND", "GROUND-LIFT".
template <int N>
inline void windowName(Str<N>& out, int lo, int hi) {
    if (lo == EN_BREAK && hi == EN_PEAK) out.add("ALL");
    else if (lo == hi) out.add(energyName(lo));
    else if (hi == EN_PEAK) out.add(energyName(lo)).add(" UP");
    else if (lo == EN_BREAK) out.add("TO ").add(energyName(hi));
    else out.add(energyName(lo)).ch('-').add(energyName(hi));
}

// When a step plays (its condition), as the PLAYS knob and the note field say it.
template <int N>
inline void condName(Str<N>& out, uint8_t cond) {
    static const char* const kBasic[] = {"ALWAYS", "FILL", "NOT FILL", "FIRST"};
    static_assert(sizeof(kBasic) / sizeof(kBasic[0]) == kCondBasic, "a word for each condition");
    if (cond < kCondAofB) out.add(kBasic[cond < kCondBasic ? cond : 0]);
    else out.num(condA(cond)).add(" OF ").num(condB(cond));
}

// The lane plays steps of its own: not a world's hits alone, another lane's or a phrase's.
inline bool playsOwnSteps(const LaneHead& ln) {
    return ln.source == SRC_STEPS || ln.source == SRC_EUCLID || (ln.source == SRC_WORLD && ln.combine != COMB_WORLD);
}

}  // namespace app

#endif
