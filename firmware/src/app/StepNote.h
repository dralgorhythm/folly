#ifndef __APP_STEPNOTE_H
#define __APP_STEPNOTE_H

#include "app/Binding.h"
#include "app/Energy.h"
#include "app/Fmt.h"
#include "app/Harmony.h"
#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"

namespace app {

// What a synth step's note means on screen: semitones over ROOT, a scale degree from BASE on a KEY lane, a chord tone
// on a CHORD lane, which has no fixed pitch. Read through the lane's lens, as Sequencer::play reads it.

inline lens::Lane lensFor(const Project& pj, const Ground& g, int lane, const LaneNote& n) {
    lens::Lane l = laneLens(pj, g.lanes[lane], lane);
    l.home = n.home;
    return l;
}
// -1: the chord decides it.
int stepPitch(const Project& pj, const Ground& g, int lane, const LaneNote& n);

// On an IN KEY lane: the next note up or down that sounds different, or `note` at the end of its range. A note outside
// the scale plays as its neighbour, so that one is skipped.
inline int nextInScale(const Project& pj, int root, int note, int dir) {
    const int now = scaleNote(root + note, pj.key, pj.scale);
    for (int n = note + dir; n >= lim::kNote.lo && n <= lim::kNote.hi; n += dir)
        if (root + n != now && scaleNote(root + n, pj.key, pj.scale) == root + n) return n;
    return note;
}

// A KEY or CHORD step's degree: "III", "III +1" (an octave up), "DEG 4" in a scale of other than seven steps, "+3" with
// SCALE OFF, "3RD", "ROOT -1". False on a lane that counts in semitones. The degree it plays now: the scale may have
// changed size.
template <int N>
inline bool stepDegree(const Project& pj, const Ground& g, int lane, const LaneNote& note, Str<N>& out) {
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char* const kTones[] = {"ROOT", "3RD", "5TH"};
    const lens::Lane l = lensFor(pj, g, lane, note);
    const Follow f = gridOf(l.lens);
    if (f == Follow::Free) return false;
    const int notch = f == Follow::Key
        ? lens::stackedOn(lens::plays(note.sp.note, note.sp.marks, l, nullptr), pj.scale).degree
        : l.base + lens::notchOf(note.sp.note, note.sp.marks, f, l.home);
    const int steps = scaleSteps(pj.scale), n = f == Follow::Key ? steps : kTriad, oct = floorDiv(notch, n);
    if (f == Follow::Key && steps == 12) {
        out.sgn(notch);
        return true;
    }   // SCALE OFF
    if (f == Follow::Chord) out.add(kTones[mod(notch, n)]);
    else if (steps == 7) out.add(kNumerals[mod(notch, n)]);
    else out.add("DEG ").num(mod(notch, n) + 1);
    if (oct) out.ch(' ').sgn(oct);
    return true;
}

// The NOTE knob's words: `note` as counted, and what plays (`n`).
void noteWords(const Project& pj, const Ground& g, int lane, const LaneNote& n, int note, Cell& c);

// `chord`: a row of kChords; it plays only while the lane has no key to stay in.
// "MIN7", "m7b5", "5TH", "OFF"; on a CHORD lane "CHORD"
void stepChordName(const Project& pj, const Ground& g, int lane, const LaneNote& note, int chord, Str<16>& out);
// the next that sounds different, or `chord`
int nextStepChord(const Project& pj, const Ground& g, int lane, const LaneNote& at, int chord, int dir);

// A step's ENERGY levels: "ALL", "PEAK", "LIFT UP", "TO GROUND", "GROUND-LIFT".
template <int N>
inline void windowName(Str<N>& out, int lo, int hi) {
    if (lo == EN_BREAK && hi == EN_PEAK) out.add("ALL");
    else if (lo == hi) out.add(energyName(lo));
    else if (hi == EN_PEAK) out.add(energyName(lo)).add(" UP");
    else if (lo == EN_BREAK) out.add("TO ").add(energyName(hi));
    else out.add(energyName(lo)).ch('-').add(energyName(hi));
}

// For the PLAYS knob and the note field.
template <int N>
inline void condName(Str<N>& out, uint8_t cond) {
    static const char* const kBasic[] = {"ALWAYS", "FILL", "NOT FILL", "FIRST"};
    static_assert(sizeof(kBasic) / sizeof(kBasic[0]) == kCondBasic, "a word for each condition");
    if (cond < kCondAofB) out.add(kBasic[cond < kCondBasic ? cond : 0]);
    else out.num(condA(cond)).add(" OF ").num(condB(cond));
}

// A World may still play over it.
inline bool ownsSteps(const LaneHead& ln) { return ln.under <= SRC_EUCLID; }
// The same, and they are heard.
inline bool playsOwnSteps(const LaneHead& ln) { return ownsSteps(ln) && (!ln.over || ln.combine != COMB_WORLD); }

}   // namespace app

#endif
