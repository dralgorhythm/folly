// PRINT (design L14, T5; issue #169): retroactive capture. The lane's last pass, as the hit ring kept it, becomes the lane's steps: the window is
// the Ground's length ending with the step just read, each hit lands on its nearest step with the rest as the step's timing offset (ticks, −12..+11),
// chance and Energy are frozen to what played, and the lane becomes a step lane. It replaces the lane's steps (T5 (a)) and is one undo.
// A Ground longer than a lane holds (cap::kMaxSteps) prints its first pass and says so (PrintPlan::cut). Main loop only; plan and apply each under an
// AudioHold (the ring and the steps are the audio interrupt's), both bounded and short: one pass over the ring, one splice of the lock pool.
#pragma once
#include <stdint.h>

#include "app/HitRing.h"
#include "app/Model.h"
#include "app/Thin.h"

namespace app {

// A kept hit as a step that plays it again, on its nearest step. Its note is the ring's still: a position where ringPosition says so (as a Phrase's
// step holds one, the semitone beside it too: app/Model.h phraseNotch), and of a step's own note the marks are missing (applyPrint and the
// sequencer's replay put both right, each from what it has).
inline StepCore playedStep(const RingHit& h) {
    StepCore s{};
    if (ringPosition(h)) setPhraseNotch(s, h.note, ringAbove(h));
    else setStepNote(s, h.note);
    setStepOn(s, true);
    s.vel = ringVel(h);
    s.gate = h.gate;
    s.prob = 100;                                 // it played: chance is frozen
    s.micro = (int8_t)ringMicro(h);
    s.energy = packEnergy(0, cap::kRanks - 1, ringRoll(h));   // ... and so are the Energy that let it through and the roll it had
    s.cond = COND_ALWAYS;
    return s;
}

struct PrintPlan {
    StepCore steps[cap::kMaxSteps];   // the lane's new steps (those past `len`, and the silent ones, are fresh and off)
    uint8_t src[cap::kMaxSteps];      // the old step each printed step takes its locks from, or kNoStep (a world hit, or one from another Ground)
    uint64_t positions = 0;           // a bit per printed step whose note is a position still (ringPosition): applyPrint spells it
    int len = 0;                      // the lane's new length: the Ground's steps, at most cap::kMaxSteps
    int hits = 0;                     // hits printed. 0: nothing played in the window, and PRINT changes nothing
    int merged = 0;                   // hits that shared a step with another, some ticks apart: a step holds one, the lane's own before a World's or a leader's, then the harder
    int cut = 0;                      // hits past the lane's length (a Ground longer than a lane)
    int window = 0;                   // the window in steps (the Ground's length)
};

// What printing lane `lane` of Ground `ground` (its length `groundSteps` steps) from `ring` writes. `gate`: a fresh step's gate.
// `end`: the step it ends with, one the ring has not passed by more than it keeps; kNow: the one just read.
constexpr int32_t kNow = -1;
void planPrint(const HitRing& ring, int ground, int lane, int groundSteps, int gate, PrintPlan& out, int32_t end = kNow);
// Writes the plan: the lane's steps, its head (source STEPS, the new length) and its locks, each printed step taking the locks its source step had.
// `oldLocks`: the lane's locks before the print, sorted (the undo's snapshot). Returns the locks that did not fit the Ground's pool.
int applyPrint(const Project& pj, Ground& g, int lane, const PrintPlan& p, const StepLock* oldLocks, int nOldLocks, const Ground* from = nullptr);   // `from`: the Ground the lane's old steps are in, when not g
// KEEP THAT (issue 1482): the same for a whole Ground. `out` is a copy of `was`, the Ground that played, and gets lane `lane` as it was heard: the hits of `p`
// (planPrint's, whatever made them: steps, a rhythm, a World, a phrase, a leader), each with the locks its own step gave it, or the chord its phrase did.
// It answers PEAK no more: what PEAK did to it is in the hits. Returns the locks that did not fit. Call it on every lane once keepBegins has let go of the old locks.
void keepBegins(Ground& out);
int keepLane(const Project& pj, const Ground& was, Ground& out, int lane, PrintPlan& p);
// A phrase lane's PRINT (F03, design 15): the phrase as lane `h` plays it (ROTATE, RATE, LENGTH; every hit, whatever Energy thins), not the hits
// the ring heard. HALF stretches each step over two (gate and offset doubled); DOUBLE keeps a step's first hit and makes both a ratchet of two.
// No locks (a phrase holds none): every src is kNoStep.
void planPhrasePrint(const Phrase& ph, const LaneHead& h, PrintPlan& out, const ThinCut& cut = ThinCut());   // `cut`: what THIN rests is not heard, so it is not printed
// The other way: lane `lane`'s own steps, its Euclid rhythm in them, as a phrase (its steps, length and kind; the caller names it). `role`: its sound's. A lane
// whose every hit is the scale's plain chord is a CHORD phrase. Each note is the position its step sits on, as the lane counts (app/Spelling.h stepNotch): a
// phrase's steps are positions. Returns the hits; `lost`, the locks a phrase can't hold.
int stepsToPhrase(const Project& pj, const Ground& g, int lane, uint8_t role, bool sampler, Phrase& out, int& lost);

}  // namespace app
