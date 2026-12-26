#ifndef __APP_SPELLING_H
#define __APP_SPELLING_H

#include <stdint.h>

#include "app/Lens.h"
#include "app/Model.h"
#include "app/Roles.h"

// A step's note in its lane (issue 1935): which lens the lane reads it through, where the lane's notes were written, and the two ways a note is
// written. By what was heard (spellStep), or by position (setStepNotch): a degree of the scale on a lane that follows the key, a tone of the
// chord at its step on a lane that follows the chord, semitones over ROOT on any other. Whoever counts in positions (a knob, a Starter's table,
// a picture) reads one back with stepNotch. app/Lens.h has the maths; app/Model.h's stepNote is the stored number and nothing more.
namespace app {

inline bool laneIsSampler(const Project& pj, int lane) { return pj.sounds[lane].engine == core::unit::Sampler; }

// The lens a lane's notes are read through: its PITCH. AUTO is by the role of the sound on it, and a role that follows nothing (a drum's, none)
// is IN KEY, as such a lane has always played. A sampler lane has no key to be fitted to: IN KEY and TO CHORD are OWN NOTES there.
inline Follow lensOf(const LaneHead& h, uint8_t role, bool sampler) {
    Follow f = (Follow)h.pitch;
    if (f == Follow::Auto) { f = roleDesc(role).autoFollow; if (f == Follow::Free) f = Follow::InKey; }
    if ((int)f >= kFollows || f == Follow::Auto) f = Follow::Free;
    return sampler && (f == Follow::InKey || f == Follow::ToChord) ? Follow::Free : f;
}
inline Follow lensOf(const Project& pj, const LaneHead& h, int lane) { return lensOf(h, pj.sounds[lane].role, laneIsSampler(pj, lane)); }

inline uint8_t laneHome(const LaneHead& h) { return h.home; }
inline lens::Lane laneLens(const Project& pj, const LaneHead& h, int lane) {
    return {lensOf(pj, h, lane), laneHome(h), h.base, pj.scale, pj.sounds[lane].role == (uint8_t)Role::Bass};
}

// The chord a Ground's progression has at `step`, as a note written there is marked
inline uint8_t tagAt(const Ground& g, int step) {
    const Progression& p = g.prog;
    const int slot = chordSpot(p, (uint32_t)(step < 0 ? 0 : step)).slot;
    return lens::tagOf(p.slots[slot].degree <= lim::kChordDegree.hi ? p.slots[slot].degree : 0, (p.slots[slot].flags & kSlotBorrow) != 0, lens::shapeOf(p.own[slot].stack ? p.own[slot].stack - 1 : -1));
}

inline bool laneHasNotes(const Ground& g, int lane, int but = -1) {
    const bool rhythm = g.lanes[lane].source == SRC_EUCLID;   // (a rhythm plays steps that are not on: every one written is a note of the lane's)
    for (int i = 0; i < cap::kMaxSteps; ++i) {
        const StepCore& s = stepAt(g, lane, i);
        if (i != but && (stepOn(s) || (rhythm && lens::tagged(stepMarks(s))))) return true;
    }
    return false;
}
// A lane's notes are written from where it is now: its ROOT over the key, and the scale. For a lane with no note on it (a note written on
// another home would be read from this one).
inline void homeLane(const Project& pj, Ground& g, int lane) {
    LaneHead& h = g.lanes[lane];
    h.home = lens::homeOf(h.root, pj.key, pj.scale < kScaleCount ? pj.scale : 0, laneIsSampler(pj, lane));
}

// The position step `s` of `lane` sits on, as the lane counts (BASE is the lens's, never a position's)
inline int stepNotch(const Project& pj, const Ground& g, int lane, const StepCore& s) {
    const LaneHead& h = g.lanes[lane];
    return lens::notchOf(stepNote(s), stepMarks(s), gridOf(lensOf(pj, h, lane)), laneHome(h));
}
// Step i of `lane` is written at position `notch`, over the chord the Ground's progression has there. The first note of an empty lane homes it.
inline void setStepNotch(const Project& pj, Ground& g, int lane, int i, int notch) {
    if (!laneHasNotes(g, lane, i)) homeLane(pj, g, lane);
    const LaneHead& h = g.lanes[lane];
    const lens::Spelt sp = lens::atNotch(notch, gridOf(lensOf(pj, h, lane)), laneHome(h), tagAt(g, i));
    StepCore& s = stepAt(g, lane, i);
    setStepNote(s, sp.note);
    setStepMarks(s, sp.marks);
}
// A step turned on by hand. One never written takes the lane's resting position (0: its ROOT, the degree or the chord's root BASE names); one
// written before keeps its note.
inline void placeStep(const Project& pj, Ground& g, int lane, int i) {
    StepCore& s = stepAt(g, lane, i);
    if (!lens::tagged(stepMarks(s))) setStepNotch(pj, g, lane, i, 0);
    setStepOn(s, true);
}
// A step key's press: on to off, off to on (placeStep). Over a rhythm, where the on bit silences a hit, the step it frees has its note the same way.
inline void flipStep(const Project& pj, Ground& g, int lane, int i) {
    StepCore& s = stepAt(g, lane, i);
    if (stepOn(s)) setStepOn(s, false);
    else placeStep(pj, g, lane, i);
}
// A lane whose hits a rhythm makes plays steps no hand turned on: each one never written takes the lane's resting position, as placeStep gives it.
// For whoever makes a lane a rhythm, or clears a step of one.
inline void restStep(const Project& pj, Ground& g, int lane, int i) {
    if (!lens::tagged(stepMarks(stepAt(g, lane, i)))) setStepNotch(pj, g, lane, i, 0);
}
inline void restLane(const Project& pj, Ground& g, int lane) {   // its steps as far as its LENGTH (whoever makes it longer calls again)
    for (int i = 0, n = g.lanes[lane].len < cap::kMaxSteps ? g.lanes[lane].len : cap::kMaxSteps; i < n; ++i) restStep(pj, g, lane, i);
}
// A Phrase's step holds a position and no marks (app/Model.h Phrase): whichever lane plays it counts it, in degrees, chord tones or semitones.
// These name that, where a file reads or lays both a phrase's steps and a lane's.
inline int phraseNotch(const StepCore& s) { return stepNote(s); }
inline void setPhraseNotch(StepCore& s, int notch) { setStepNote(s, notch); setStepMarks(s, 0); }
// The chord a Ground's progression has at `step`, worked out as the sequencer deals one (Harmony::dealTones), less what only a run knows: WANDER,
// a tapped chord, a held bass. `iv`: kMaxChordNotes.
inline lens::Chord chordAtStep(const Project& pj, const Ground& g, int step, int* iv) {
    const Progression& p = g.prog;
    const int slot = chordSpot(p, (uint32_t)(step < 0 ? 0 : step)).slot, degree = p.slots[slot].degree <= lim::kChordDegree.hi ? p.slots[slot].degree : 0;
    const int scale = (p.slots[slot].flags & kSlotBorrow) ? parallelScale(pj.scale) : pj.scale, kind = p.own[slot].stack ? p.own[slot].stack - 1 : -1;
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
    return c;
}

// Step i of `lane` is written as it was heard: MIDI note `pitch` (a sampler lane: as lens::pitch gives one), over chord `c` (null: the one the
// progression has at its step).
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
// What step `s` of `lane` plays under chord `c` (null: the one the progression has at step i): lens::pitch, for a page
inline int stepSounds(const Project& pj, const Ground& g, int lane, int i, const StepCore& s, const lens::Chord* c) {
    const LaneHead& h = g.lanes[lane];
    int iv[kMaxChordNotes];
    const lens::Chord here = c ? *c : chordAtStep(pj, g, i, iv);
    return lens::pitch(stepNote(s), stepMarks(s), laneLens(pj, h, lane), h.root, pj.key, laneIsSampler(pj, lane), &here);
}

}  // namespace app

#endif
