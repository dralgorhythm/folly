#include "app/Print.h"

#include <string.h>

#include "app/Roles.h"
#include "app/Spelling.h"

#include <string.h>

namespace app {

static constexpr int kHalfStep = cap::kTicksPerStep / 2;   // a hit belongs to the nearest step: −12..+11 ticks round it (lim::kMicro)
static_assert(lim::kMicro.lo == -kHalfStep && lim::kMicro.hi == kHalfStep - 1, "the print offset is the step's timing offset (C1 §1.6)");

void planPrint(const HitRing& ring, int ground, int lane, int groundSteps, int gate, PrintPlan& out, int32_t end) {
    const int window = groundSteps > 0 ? groundSteps : 1;
    out.window = window;
    out.len = window < cap::kMaxSteps ? window : cap::kMaxSteps;
    out.hits = out.merged = out.cut = 0;
    out.positions = 0;
    for (int j = 0; j < cap::kMaxSteps; ++j) {
        freshStep(out.steps[j], gate);
        out.src[j] = kNoStep;
    }
    const int32_t last = ring.lastStep();   // the step just read, and its place in the Ground
    if (last < 0) return;
    if (end == kNow) end = last;
    const int endPos = ring.lastPos() - (int)(last - end);
    for (int32_t at = end - window + 1; at <= end; ++at) {   // (a hit queued ahead has not played)
        const int pos = ((endPos - (int)(end - at)) % window + window) % window;   // its place in the Ground
        ring.eachAt(lane, ring.source(lane, at), [&](const RingHit& h) {           // (a lane a card repeats: what it repeats there)
            if (pos >= out.len) { ++out.cut; return; }
            const uint8_t src = ringGround(h) == ground ? ringStep(h) : kNoStep;
            if (stepOn(out.steps[pos])) {   // two in one step: the lane's own before a World's or a leader's, then the harder one
                out.merged += ringMicro(h) != out.steps[pos].micro;   // (on the same tick they were one hit to the ear)
                const bool own = src != kNoStep, had = out.src[pos] != kNoStep;
                if (own != had ? had : ringVel(h) <= out.steps[pos].vel) return;
            } else ++out.hits;
            out.steps[pos] = playedStep(h);
            out.src[pos] = src;
            out.positions = (out.positions & ~(1ull << pos)) | (uint64_t)ringPosition(h) << pos;
        });
    }
}

// The old locks of lane step `src` (pool position `from`): where they start in the sorted snapshot, and how many.
static int locksOf(const StepLock* locks, int n, int from, int* first) {
    int lo = 0, hi = n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (locks[mid].pos < from) lo = mid + 1;
        else hi = mid;
    }
    *first = lo;
    int k = lo;
    while (k < n && locks[k].pos == from) ++k;
    return k - lo;
}

int applyPrint(const Project& pj, Ground& g, int lane, const PrintPlan& p, const StepLock* oldLocks, int nOldLocks, const Ground* from) {
    // The notes as steps store them (issue 1935, app/Spelling.h). A hit of one of the lane's own steps kept that step's note: its marks are the
    // old step's. Any other kept a position: it is written over the chord at its new step, on the lane's grid (a leader's: semitones over ROOT).
    const Ground& old = from ? *from : g;
    const LaneHead was = old.lanes[lane];
    uint8_t marks[cap::kMaxSteps];
    bool own = false;
    for (int j = 0; j < cap::kMaxSteps; ++j) {
        marks[j] = p.src[j] != kNoStep && !(p.positions >> j & 1) ? stepMarks(stepAt(old, lane, p.src[j])) : 0;
        own = own || (j < p.len && stepOn(p.steps[j]) && !(p.positions >> j & 1));
    }
    memcpy(&g.steps[stepPos(lane, 0)], p.steps, sizeof(p.steps));
    LaneHead& h = g.lanes[lane];
    if (own) h.home = was.home;   // (its own notes stay where they were written)
    else homeLane(pj, g, lane);
    const Follow grid = heardFrom(was) == SRC_FOLLOW ? Follow::Free : gridOf(lensOf(pj, h, lane));
    for (int j = 0; j < cap::kMaxSteps; ++j) {
        StepCore& s = stepAt(g, lane, j);
        if (!stepOn(s)) continue;
        if (p.positions >> j & 1) {
            const lens::Spelt sp = lens::atNotch(phraseNotch(s), grid, laneHome(h), tagAt(g, j));
            setStepNote(s, lens::held8(sp.note + phraseAbove(s)));   // (and the semitone a Phrase's note had beside it, as setStepNotch writes one)
            setStepMarks(s, sp.marks);
        } else if (lens::written(marks[j])) setStepMarks(s, lens::tagged(marks[j]) ? marks[j] : (uint8_t)(marks[j] | tagAt(g, j)));
        else setStepMarks(s, 0);   // (a rhythm's hit on a step no hand wrote: it is the resting position still)
    }
    setSource(h, SRC_STEPS);   // frozen to steps
    if (was.over) h.combine = COMB_WORLD;   // (what a World played is in the steps now: given back to it, the lane rests them, or it would sound twice)
    h.rests = 0;   // (what THIN rested was not heard, so it is not here)
    setStepRate(h, PR_NORMAL);   // (as they were heard)
    setRide(h, 0);   // (the order it rode is in the steps now)
    h.len = (uint8_t)p.len;
    h.lenAway = 0;
    h.euK = h.euR = 0;
    int want = 0, first = 0;
    for (int j = 0; j < p.len; ++j)
        if (p.src[j] != kNoStep) want += locksOf(oldLocks, nOldLocks, stepPos(lane, p.src[j]), &first);
    int room = want;
    StepLock* out = &g.locks[openLaneLocks(g, lane, &room)];
    int put = 0;
    for (int j = 0; j < p.len && put < room; ++j) {   // in step order, each step's locks in key order: the pool stays sorted
        if (p.src[j] == kNoStep) continue;
        for (int k = 0, n = locksOf(oldLocks, nOldLocks, stepPos(lane, p.src[j]), &first); k < n && put < room; ++k) {
            out[put] = oldLocks[first + k];
            out[put++].pos = (uint16_t)stepPos(lane, j);
        }
    }
    markLocks(g, lane);
    return want - put;
}

void keepBegins(Ground& out) {
    for (int l = 0; l < cap::kLanes; ++l) clearLaneLocks(out, l);
}

int keepLane(const Project& pj, const Ground& was, Ground& out, int lane, PrintPlan& p) {
    const LaneHead& h = was.lanes[lane];
    const Phrase* const ph = heardFrom(h) == SRC_PHRASE ? phraseAt(pj, h.phrase) : nullptr;
    for (int j = 0; ph && j < p.len; ++j) p.src[j] = kNoStep;   // (a phrase holds no locks: the lane's own steps are not heard)
    int lost = applyPrint(pj, out, lane, p, was.locks, was.nLocks, &was);
    out.lanes[lane].energy = ER_OFF;
    for (int j = 0; ph && ph->kind == (uint8_t)Role::Chord && j < p.len; ++j)   // (a chord phrase's hits are chords: a chord lock each)
        if (stepOn(p.steps[j]) && !setLock(out, stepPos(lane, j), (uint8_t)(kLockStep + LS_CHORD), 1)) ++lost;
    return lost;
}

void planPhrasePrint(const Phrase& ph, const LaneHead& h, PrintPlan& out, const ThinCut& cut) {
    out.len = h.len ? h.len : 1;
    out.window = out.len;
    out.hits = out.merged = out.cut = 0;
    out.positions = 0;
    for (int j = 0; j < cap::kMaxSteps; ++j) {
        freshStep(out.steps[j], h.gate);
        out.src[j] = kNoStep;
    }
    if (!ph.len) return;
    const auto heard = [&](int k, int i, int half) {
        StepCore c = ph.steps[(h.rotate + k) % ph.len];
        if (cut.rests(phraseScore(c, i, half))) setStepOn(c, false);
        return c;
    };
    for (int i = 0; i < out.len; ++i) {
        if (phraseRate(h) == PR_HALF && (i & 1)) continue;
        const int k = phraseRate(h) == PR_HALF ? i / 2 : phraseRate(h) == PR_DOUBLE ? 2 * i : i;
        const StepCore a = heard(k, i, 0);
        StepCore s = a;
        if (phraseRate(h) == PR_DOUBLE) {
            const StepCore b = heard(k + 1, i, 1);
            if (!stepOn(a)) s = b;
            if (stepOn(a) && stepOn(b) && ratchet(a) == 1) s.energy = packEnergy(energyLo(a), energyHi(a), 2);
            s.micro = (int8_t)(s.micro / 2);
        } else if (phraseRate(h) == PR_HALF) {
            s.gate = gateOf(gateLen(s.gate) * 2);
            s.micro = (int8_t)clampi(s.micro * 2, lim::kMicro.lo, lim::kMicro.hi);
        }
        if (!stepOn(s)) continue;
        out.steps[i] = s;
        out.positions |= 1ull << i;   // (a phrase's notes are positions)
        ++out.hits;
    }
}

int stepsToPhrase(const Project& pj, const Ground& g, int lane, uint8_t role, bool sampler, Phrase& out, int& lost) {
    memset(&out, 0, sizeof(out));
    out.len = g.lanes[lane].len;
    int hits = 0, chords = 0;
    lost = 0;
    for (int i = 0; i < out.len; ++i) {
        StepCore& s = out.steps[i];
        s = stepAt(g, lane, i);
        int first = 0;
        const int n = findLocks(g, stepPos(lane, i), &first);
        bool single = !g.lanes[lane].arp.mode;   // (a chord or an arpeggio is the harmony at its position: no semitone beside it)
        for (int k = first; k < first + n; ++k) single = single && !(g.locks[k].key == kLockStep + LS_CHORD && g.locks[k].value);
        const NotchBeside at = stepBeside(pj, g, lane, s, single);   // (a phrase's note is a position, as the lane counted it, and the semitone it was beside it)
        setPhraseNotch(s, clampi(at.notch, lim::kNote.lo, lim::kNote.hi), at.above);
        const bool on = stepPlays(g, lane, i, false);
        setStepOn(s, on);
        if (!on) continue;
        ++hits;
        lost += n;
        for (int k = first; k < first + n; ++k) chords += g.locks[k].key == kLockStep + LS_CHORD && g.locks[k].value == 1;   // (what PRINT writes for a chord phrase)
    }
    Role kind = roleDesc(role).phraseKind;
    if (chords && chords == hits) { kind = Role::Chord; lost -= chords; }
    else if (kind == Role::Chord) kind = Role::Arp;   // (single notes: a CHORD phrase would play each as a chord)
    else if (kind == Role::None) kind = sampler ? Role::Perc : Role::Lead;
    out.kind = (uint8_t)kind;
    return hits;
}

}  // namespace app
