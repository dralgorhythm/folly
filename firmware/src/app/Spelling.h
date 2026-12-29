#ifndef __APP_SPELLING_H
#define __APP_SPELLING_H

#include <stdint.h>

#include "app/Lens.h"
#include "app/Model.h"
#include "app/Roles.h"

// A step's note in its lane: which lens reads it, where the lane's notes were written, and the two ways to write one:
// by what was heard (spellStep), or by position (setStepNotch). app/Lens.h has the maths.
namespace app {

inline bool laneIsSampler(const Project& pj, int lane) { return pj.sounds[lane].engine == core::unit::Sampler; }

// AUTO goes by the sound's role; a role that follows nothing is IN KEY. A sampler lane has no key: IN KEY and TO CHORD
// are OWN NOTES there.
inline Follow lensOf(const LaneHead& h, uint8_t role, bool sampler) {
    Follow f = (Follow)h.pitch;
    if (f == Follow::Auto) {
        f = roleDesc(role).autoFollow;
        if (f == Follow::Free) f = Follow::InKey;
    }
    if ((int)f >= kFollows || f == Follow::Auto) f = Follow::Free;
    return sampler && (f == Follow::InKey || f == Follow::ToChord) ? Follow::Free : f;
}
inline Follow lensOf(const Project& pj, const LaneHead& h, int lane) {
    return lensOf(h, pj.sounds[lane].role, laneIsSampler(pj, lane));
}

// MOVE takes a tune along and leaves the drums, which AUTO keeps in the key too
inline bool movesAlong(Follow lens, uint8_t role) {
    if (lens == Follow::Key || lens == Follow::Chord) return true;
    const RoleGroup g = roleDesc(role).group;
    return lens != Follow::Free && g != RoleGroup::Floor && g != RoleGroup::Motion;
}

inline uint8_t laneHome(const LaneHead& h) { return h.home; }
inline lens::Lane laneLens(const Project& pj, const LaneHead& h, int lane) {
    return {lensOf(pj, h, lane), laneHome(h), h.base, pj.scale, pj.sounds[lane].role == (uint8_t)Role::Bass};
}

// the chord the progression has at `step`
inline uint8_t tagAt(const Ground& g, int step) {
    const Progression& p = g.prog;
    const int slot = chordSpot(p, (uint32_t)(step < 0 ? 0 : step)).slot;
    return lens::tagOf(p.slots[slot].degree <= lim::kChordDegree.hi ? p.slots[slot].degree : 0,
                       (p.slots[slot].flags & kSlotBorrow) != 0,
                       lens::shapeOf(p.own[slot].stack ? p.own[slot].stack - 1 : -1));
}

// Whether a lane holds a note a hand wrote, on or off. While it does its home must not change, or every written step is
// read from the wrong place.
__attribute__((noinline)) inline bool laneHasNotes(const Ground& g, int lane, int but = -1) {
    for (int i = 0; i < cap::kMaxSteps; ++i)
        if (i != but && lens::written(stepMarks(stepAt(g, lane, i)))) return true;
    return false;
}
// Only for a lane that holds no note.
inline uint8_t homeNow(const Project& pj, const Ground& g, int lane) {
    return lens::homeOf(g.lanes[lane].root, pj.key, pj.scale < kScaleCount ? pj.scale : 0, laneIsSampler(pj, lane));
}
// Where a note written now is counted from: the lane's home, or homeNow while it holds no note
__attribute__((noinline)) inline uint8_t noteHome(const Project& pj, const Ground& g, int lane) {
    return laneHasNotes(g, lane) ? g.lanes[lane].home : homeNow(pj, g, lane);
}
inline void homeLane(const Project& pj, Ground& g, int lane) { g.lanes[lane].home = homeNow(pj, g, lane); }

// as the lane counts, without BASE
inline int stepNotch(const Project& pj, const Ground& g, int lane, const StepCore& s) {
    const LaneHead& h = g.lanes[lane];
    return lens::notchOf(stepNote(s), stepMarks(s), gridOf(lensOf(pj, h, lane)), laneHome(h));
}
// With the semitone it is over or under that position, as a Phrase's step holds. On a lane that counts chord tones only
// a `single` note (no chord, no arpeggio) outside the home scale has one. Others go to the tone at or under them: a
// passing note of the scale would leave the scale under the next chord.
struct NotchBeside {
    int notch, above;
};
inline NotchBeside stepBeside(const Project& pj, const Ground& g, int lane, const StepCore& s, bool single = true) {
    const LaneHead& h = g.lanes[lane];
    const Follow grid = gridOf(lensOf(pj, h, lane));
    const uint8_t marks = stepMarks(s), home = laneHome(h);
    const int notch = stepNotch(pj, g, lane, s), note = stepNote(s);
    if (grid == Follow::Free || !lens::written(marks)) return {notch, 0};
    if (grid == Follow::Chord) {
        const int hs = lens::homeScale(home);
        // no home scale: MAJOR, as for its chords
        if (!single || scaleHas(hs ? hs : kScaleMajor, mod(note + lens::homeOver(home), 12))) return {notch, 0};
    }
    // stepNotch is at or under the note: the next may be nearer
    for (int n = notch; n <= notch + 1; ++n) {
        const int d = note - lens::atNotch(n, grid, home, marks).note;
        if (d >= -1 && d <= 1) return {n, d};
    }
    return {notch, 0};
}
// Writes step i at position `notch`, over the progression's chord there. The first note of an empty lane sets its home.
// `above`: semitones over that position, kept by a lane that follows.
inline void setStepNotch(const Project& pj, Ground& g, int lane, int i, int notch, int above = 0) {
    if (!laneHasNotes(g, lane, i)) homeLane(pj, g, lane);
    const LaneHead& h = g.lanes[lane];
    const lens::Spelt sp = lens::atNotch(notch, gridOf(lensOf(pj, h, lane)), laneHome(h), tagAt(g, i));
    StepCore& s = stepAt(g, lane, i);
    setStepNote(s, lens::held8(sp.note + above));
    setStepMarks(s, sp.marks);
}
// For a note meant outside the key on a lane that fits its notes (IN KEY, TO CHORD): no lens moves it.
inline void keepStep(Ground& g, int lane, int i) {
    StepCore& s = stepAt(g, lane, i);
    setStepMarks(s, (uint8_t)(stepMarks(s) | lens::kKept));
}
// Turns a step on by hand. Never written, it gets the lane's resting position; else it keeps its note.
inline void placeStep(const Project& pj, Ground& g, int lane, int i) {
    StepCore& s = stepAt(g, lane, i);
    if (!lens::written(stepMarks(s))) setStepNotch(pj, g, lane, i, 0);
    setStepOn(s, true);
}
// A step key's press. On a rhythm the hits it dealt become the lane's steps first.
inline void flipStep(const Project& pj, Ground& g, int lane, int i) {
    if (g.lanes[lane].under == SRC_EUCLID) laneToSteps(g, lane);
    StepCore& s = stepAt(g, lane, i);
    if (stepOn(s)) setStepOn(s, false);
    else placeStep(pj, g, lane, i);
}
// As the sequencer deals it (Harmony::dealTones) but for what only a run knows: WANDER, a tapped chord, a held bass.
// `iv`: kMaxChordNotes.
inline lens::Chord chordAtStep(const Project& pj, const Ground& g, int step, int* iv) {
    const Progression& p = g.prog;
    const int slot = chordSpot(p, (uint32_t)(step < 0 ? 0 : step)).slot,
              degree = p.slots[slot].degree <= lim::kChordDegree.hi ? p.slots[slot].degree : 0;
    const int scale = (p.slots[slot].flags & kSlotBorrow) ? parallelScale(pj.scale) : pj.scale,
              kind = p.own[slot].stack ? p.own[slot].stack - 1 : -1;
    int n = 0;
    if (kind >= 0) n = kindChord(scale, degree, kind, iv);
    else diatonicChord(scale, degree, kMaxChordNotes, iv);
    lens::Chord c;
    c.root = chordRoot(0, scale, degree);
    c.iv = iv;
    c.tri = kind >= 0 && n < kTriad ? n : kTriad;
    const int notes = n ? n : stackNotes(p.stack), b = p.own[slot].bass;
    c.bass = b && b != kBassHold ? bassBy(c.root, c.root + iv[b < notes ? b : notes - 1]) : c.root;
    c.tag = tagAt(g, step);
    c.all = notes;
    return c;
}

// Writes step i as it was heard: `pitch` as lens::pitch gives it, over chord `c` (null: the progression's at that
// step).
inline void spellStep(const Project& pj, Ground& g, int lane, int i, int pitch, const lens::Chord* c) {
    if (!laneHasNotes(g, lane, i)) homeLane(pj, g, lane);
    const LaneHead& h = g.lanes[lane];
    int iv[kMaxChordNotes];
    const lens::Chord here = c ? *c : chordAtStep(pj, g, i, iv);
    const lens::Spelt sp = lens::spell(pitch, laneLens(pj, h, lane), h.root, pj.key, laneIsSampler(pj, lane), &here);
    StepCore& s = stepAt(g, lane, i);
    setStepNote(s, sp.note);
    setStepMarks(s, sp.marks);
}
// Takes a note the sequencer has spelt (Sequencer::keepHit), counted from `home`. stillHolds: whether it still has it.
inline void keepNote(Ground& g, int lane, int i, lens::Spelt sp, uint8_t home) {
    if (!laneHasNotes(g, lane)) g.lanes[lane].home = home;
    StepCore& s = stepAt(g, lane, i);
    setStepNote(s, sp.note);
    setStepMarks(s, sp.marks);
    setStepOn(s, true);
}
inline bool stillHolds(const StepCore& s, lens::Spelt sp) { return stepNote(s) == sp.note && stepMarks(s) == sp.marks; }
// What step `s` plays under chord `c` (null: the progression's at step i), for a page
inline int stepSounds(const Project& pj, const Ground& g, int lane, int i, const StepCore& s, const lens::Chord* c) {
    const LaneHead& h = g.lanes[lane];
    int iv[kMaxChordNotes];
    const lens::Chord here = c ? *c : chordAtStep(pj, g, i, iv);
    return lens::pitch(stepNote(s), stepMarks(s), laneLens(pj, h, lane), h.root, pj.key, laneIsSampler(pj, lane),
                       &here);
}

struct LaneNote {
    lens::Spelt sp;
    uint8_t home;
};
inline LaneNote ownNote(const Ground& g, int lane, const StepCore& s) {
    return {{(int8_t)stepNote(s), stepMarks(s)}, g.lanes[lane].home};
}
// For a page: a position with no step behind it. `own`: a knob shows it or is about to write it, so it counts from the
// lane's home. Else it was heard (a World's hit, a Phrase's step) and counts from where the lane is now, as
// Sequencer::play does. noinline: one copy.
__attribute__((noinline)) inline LaneNote positionNote(const Project& pj, const Ground& g, int lane, int notch,
                                                       bool own) {
    const uint8_t home = own ? noteHome(pj, g, lane) : homeNow(pj, g, lane);
    return {lens::atNotch(notch, gridOf(lensOf(pj, g.lanes[lane], lane)), home, tagAt(g, 0)), home};
}
inline LaneNote heardNote(const Project& pj, const Ground& g, int lane, int notch) {
    return positionNote(pj, g, lane, notch, false);
}
inline LaneNote knobNote(const Project& pj, const Ground& g, int lane, int notch) {
    return positionNote(pj, g, lane, notch, true);
}

}   // namespace app

#endif
