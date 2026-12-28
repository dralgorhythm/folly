// PRINT: the lane's last pass, as the hit ring kept it, becomes the lane's steps: the Ground's length ending with the
// step just read, each hit on its nearest step plus a timing offset. A Ground longer than a lane prints its first pass
// (PrintPlan::cut). Main loop only; plan and apply each under an AudioHold (the audio interrupt owns the ring and the
// steps).
#pragma once
#include <stdint.h>

#include "app/HitRing.h"
#include "app/Model.h"
#include "app/Thin.h"

namespace app {

// The caller must finish the note: it is a position if ringPosition says so, and a step's own note lacks its marks.
inline StepCore playedStep(const RingHit& h) {
    StepCore s{};
    if (ringPosition(h)) setPhraseNotch(s, h.note, ringAbove(h));
    else setStepNote(s, h.note);
    setStepOn(s, true);
    s.vel = ringVel(h);
    s.gate = h.gate;
    s.prob = 100;   // it played: chance is frozen
    s.micro = (int8_t)ringMicro(h);
    s.energy = packEnergy(0, cap::kRanks - 1, ringRoll(h));   // so are its Energy and its roll
    s.cond = COND_ALWAYS;
    return s;
}

struct PrintPlan {
    StepCore steps[cap::kMaxSteps];   // silent steps, and those past `len`, are off
    uint8_t src[cap::kMaxSteps];   // the old step it takes its locks from, or kNoStep
    uint64_t positions = 0;   // a bit per step whose note is still a position: applyPrint spells it
    int len = 0;
    int hits = 0;   // 0: PRINT changes nothing
    // hits that shared a step: the lane's own wins over a World's or a leader's, then the harder
    int merged = 0;
    int cut = 0;   // hits past the lane's length
    int window = 0;
};

// `gate`: a fresh step's. `end`: the window's last step, still in the ring; kNow: the one just read.
constexpr int32_t kNow = -1;
void planPrint(const HitRing& ring, int ground, int lane, int groundSteps, int gate, PrintPlan& out,
               int32_t end = kNow);
// `oldLocks`: the lane's locks before the print, sorted. `from`: the Ground with the lane's old steps, if not g.
// Returns the locks that did not fit the Ground's pool.
int applyPrint(const Project& pj, Ground& g, int lane, const PrintPlan& p, const StepLock* oldLocks, int nOldLocks,
               const Ground* from = nullptr);
// KEEP THAT: the same for a whole Ground. `out`, a copy of `was`, gets the lane as it was heard; its PEAK hits are
// plain steps there. Call keepBegins first, then keepLane on every lane; returns as applyPrint.
void keepBegins(Ground& out);
int keepLane(const Project& pj, const Ground& was, Ground& out, int lane, PrintPlan& p);
// A phrase lane's PRINT: the phrase as lane `h` plays it (every hit, whatever Energy thins, less what THIN rests), not
// what the ring heard. HALF stretches each step over two; DOUBLE keeps a step's first hit and makes both a ratchet of
// two. No locks.
void planPhrasePrint(const Phrase& ph, const LaneHead& h, PrintPlan& out, const ThinCut& cut = ThinCut());
// The other way: the lane's own steps, with its Euclid rhythm, as a phrase; the caller names it. A lane whose every hit
// is the scale's plain chord becomes a CHORD phrase. Returns the hits; `lost`: the locks a phrase can't hold.
int stepsToPhrase(const Project& pj, const Ground& g, int lane, uint8_t role, bool sampler, Phrase& out, int& lost);

}   // namespace app
