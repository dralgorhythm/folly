// PRINT: the lane's last pass, as the hit ring kept it, becomes the lane's steps: the Ground's length ending with the step just read, each hit on its nearest step, the rest its timing offset (ticks, -12..+11). A Ground longer than a lane holds prints its first pass (PrintPlan::cut).
// Main loop only; plan and apply each under an AudioHold (the ring and the steps are the audio interrupt's).
#pragma once
#include <stdint.h>

#include "app/HitRing.h"
#include "app/Model.h"
#include "app/Thin.h"

namespace app {

// A kept hit as a step that plays it again. The caller must finish the note: it is a position where ringPosition says so, and a step's own note lacks its marks.
inline StepCore playedStep(const RingHit& h) {
    StepCore s{};
    if (ringPosition(h)) setPhraseNotch(s, h.note, ringAbove(h));
    else setStepNote(s, h.note);
    setStepOn(s, true);
    s.vel = ringVel(h);
    s.gate = h.gate;
    s.prob = 100;                                 // it played: chance is frozen
    s.micro = (int8_t)ringMicro(h);
    s.energy = packEnergy(0, cap::kRanks - 1, ringRoll(h));   // so are the Energy that let it through and its roll
    s.cond = COND_ALWAYS;
    return s;
}

struct PrintPlan {
    StepCore steps[cap::kMaxSteps];   // those past `len`, and the silent ones, are fresh and off
    uint8_t src[cap::kMaxSteps];      // the old step each takes its locks from, or kNoStep
    uint64_t positions = 0;           // a bit per step whose note is still a position: applyPrint spells it
    int len = 0;                      // the Ground's steps, at most cap::kMaxSteps
    int hits = 0;                     // 0: PRINT changes nothing
    int merged = 0;                   // hits that shared a step: the lane's own wins over a World's or a leader's, then the harder
    int cut = 0;                      // hits past the lane's length
    int window = 0;                   // the Ground's length, in steps
};

// `gate`: a fresh step's gate. `end`: the step the window ends with, still in the ring; kNow: the one just read.
constexpr int32_t kNow = -1;
void planPrint(const HitRing& ring, int ground, int lane, int groundSteps, int gate, PrintPlan& out, int32_t end = kNow);
// Writes the lane's steps, its head and its locks. `oldLocks`: the lane's locks before the print, sorted. Returns the locks that did not fit the Ground's pool.
int applyPrint(const Project& pj, Ground& g, int lane, const PrintPlan& p, const StepLock* oldLocks, int nOldLocks, const Ground* from = nullptr);   // the Ground the lane's old steps are in, when not g
// KEEP THAT: the same for a whole Ground. `out` is a copy of `was`, the Ground that played, and gets lane `lane` as it was heard. It answers PEAK no more: that is in the hits. Returns the locks that did not fit. Call keepBegins first, then keepLane on every lane.
void keepBegins(Ground& out);
int keepLane(const Project& pj, const Ground& was, Ground& out, int lane, PrintPlan& p);
// A phrase lane's PRINT: the phrase as lane `h` plays it (every hit, whatever Energy thins), not what the ring heard. HALF stretches each step over two; DOUBLE keeps a step's first hit and makes both a ratchet of two. No locks.
void planPhrasePrint(const Phrase& ph, const LaneHead& h, PrintPlan& out, const ThinCut& cut = ThinCut());   // what THIN rests is not printed
// The other way: lane `lane`'s own steps, with its Euclid rhythm, as a phrase; the caller names it. A lane whose every hit is the scale's plain chord becomes a CHORD phrase. Returns the hits; `lost`: the locks a phrase can't hold.
int stepsToPhrase(const Project& pj, const Ground& g, int lane, uint8_t role, bool sampler, Phrase& out, int& lost);

}  // namespace app
