#ifndef __APP_STEPNOTE_H
#define __APP_STEPNOTE_H

#include "app/Binding.h"   // energyName
#include "app/Energy.h"
#include "app/Fmt.h"
#include "app/Harmony.h"
#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"

namespace app {

// What a synth step's note means on screen (H04c, design 14.5): on a lane of its own notes semitones over ROOT, fitted to the project scale where
// its PITCH is IN KEY and exact on OWN NOTES; on a KEY lane a scale degree counted from BASE ("III"); on a CHORD lane a tone of whatever chord
// sounds ("3RD"), so it has no fixed pitch. AUTO is what it means for the lane's sound. One home for the knob and the page, and one maths with
// the sound: the note (app/Spelling.h LaneNote: a step's own, or a position) is read through the lane's lens, as Sequencer::play reads it.

inline lens::Lane lensFor(const Project& pj, const Ground& g, int lane, const LaneNote& n) {
    lens::Lane l = laneLens(pj, g.lanes[lane], lane);
    l.home = n.home;
    return l;
}
// The MIDI note the step plays, or -1 on a lane whose note is the chord's to say (FOLLOWS CHORD, and TO CHORD unless the note is kept).
int stepPitch(const Project& pj, const Ground& g, int lane, const LaneNote& n);

// On an IN KEY lane: the next note of the scale up or down (dir 1 or -1) that is not the one playing now, or `note` at the end of its range: a note outside the
// scale plays as its neighbour, so going to that neighbour would change nothing you can hear. (OWN NOTES plays every semitone: its knob steps by one.)
inline int nextInScale(const Project& pj, int root, int note, int dir) {
    const int now = scaleNote(root + note, pj.key, pj.scale);
    for (int n = note + dir; n >= lim::kNote.lo && n <= lim::kNote.hi; n += dir)
        if (root + n != now && scaleNote(root + n, pj.key, pj.scale) == root + n) return n;
    return note;
}

// A KEY or CHORD step's degree: "III", "III +1" (an octave up), "DEG 4" in a scale of other than seven steps, "+3" with SCALE OFF, "3RD", "ROOT -1". False on
// a lane that counts in semitones (its number is those). A KEY lane's is the degree it plays on now (the scale may have another size than the one
// it was written in: lens::inKey).
template <int N>
inline bool stepDegree(const Project& pj, const Ground& g, int lane, const LaneNote& note, Str<N>& out) {
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char* const kTones[] = {"ROOT", "3RD", "5TH"};
    const lens::Lane l = lensFor(pj, g, lane, note);
    const Follow f = gridOf(l.lens);
    if (f == Follow::Free) return false;
    const int notch = f == Follow::Key ? lens::stackedOn(lens::plays(note.sp.note, note.sp.marks, l, nullptr), pj.scale).degree : l.base + lens::notchOf(note.sp.note, note.sp.marks, f, l.home);
    const int steps = scaleSteps(pj.scale), n = f == Follow::Key ? steps : kTriad, oct = floorDiv(notch, n);
    if (f == Follow::Key && steps == 12) { out.sgn(notch); return true; }   // count-ok: SCALE OFF, its degrees are semitones
    if (f == Follow::Chord) out.add(kTones[mod(notch, n)]);
    else if (steps == 7) out.add(kNumerals[mod(notch, n)]);   // count-ok: a seven-step scale has numerals
    else out.add("DEG ").num(mod(notch, n) + 1);
    if (oct) out.ch(' ').sgn(oct);
    return true;
}

// The note a knob on step `st` is about at position `v`: the step's own as it is stored (one REC wrote may sit over its position), or the one a turn there would write
inline LaneNote noteAt(const Project& pj, const Ground& g, int lane, const StepCore& st, int v) {
    return lens::written(stepMarks(st)) && stepNotch(pj, g, lane, st) == v ? ownNote(g, lane, st) : knobNote(pj, g, lane, v);
}

// The NOTE knob's words, on STEP: a following lane's degree or chord tone, a FREE one's semitones (`note`), and what plays (`n`)
void noteWords(const Project& pj, const Ground& g, int lane, const LaneNote& n, int note, Cell& c);

// A chord step of a synth lane (StepNote.cpp). `chord` is what is stored, a row of kChords; what plays is that chord only while the lane has no key to stay in.
void stepChordName(const Project& pj, const Ground& g, int lane, const LaneNote& note, int chord, Str<16>& out);   // what kind it is: "MIN7", "m7b5", "5TH", "OFF"; on a CHORD lane "CHORD"
int nextStepChord(const Project& pj, const Ground& g, int lane, const LaneNote& at, int chord, int dir);   // the next one up or down that sounds different, or `chord`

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
