#include "app/LaneNotes.h"

#include "app/Harmony.h"
#include "app/Roles.h"
#include "app/StepNote.h"

namespace app {

// The pitch class a bass has under the written chord of `slot`: its own BASS note, or (HOLD) the one the chords before it leave
int LaneNotes::bassOf(int slot, int scale) const {
    const Progression& p = g_.prog;
    const int len = progLength(p);
    for (int back = 0; back < len; ++back) {
        const int i = mod(slot - back, len);
        if (p.own[i].bass == kBassHold && back + 1 < len) continue;
        const int sc = p.slots[i].flags & kSlotBorrow ? parallelScale(pj_.scale) : scale;
        int iv[kMaxChordNotes];
        const int n = p.own[i].stack ? kindChord(sc, p.slots[i].degree, p.own[i].stack - 1, iv) : (diatonicChord(sc, p.slots[i].degree, kMaxChordNotes, iv), stackNotes(p.stack));
        const int k = p.own[i].bass == kBassHold ? 0 : p.own[i].bass;
        return mod(chordRoot(0, sc, p.slots[i].degree) + iv[k < n ? k : n - 1], 12);
    }
    return 0;
}

void LaneNotes::chordOf(int step) {
    const Progression& p = g_.prog;
    const bool world = p.advance == ADV_WORLD;
    const int total = progSteps(p), bar = floorDiv(step, cap::kStepsPerBar);
    const ChordSpot spot = world ? ChordSpot{0, 0, 0} : chordSpot(p, (uint32_t)mod(step, total));
    const int start = world ? 0 : step - spot.into;
    if (bar == bar_ && start == start_) return;
    bar_ = bar;
    start_ = start;
    const ChordSlot& s = p.slots[spot.slot];
    const ChordOwn& o = p.own[spot.slot];
    const bool heard = place_.degree >= 0 && (world || start == place_.now - chordSpot(p, (uint32_t)mod(place_.now, total)).into);
    const bool borrow = heard ? place_.flags & kChordBorrow : s.flags & kSlotBorrow;
    const int scale = borrow ? parallelScale(pj_.scale) : pj_.scale, degree = heard ? place_.degree : s.degree;
    root_ = chordRoot(0, scale, degree);
    if (o.stack) n_ = kindChord(scale, degree, o.stack - 1, iv_);
    else { diatonicChord(scale, degree, kMaxChordNotes, iv_); n_ = 0; }
    tri_ = n_ && n_ < kTriad ? n_ : kTriad;
    inv_ = ownInv(o);
    spread_ = ownSpread(o);
    oct_ = ownOctave(o);
    const int notes = n_ ? n_ : stackNotes(p.stack);
    bass_ = o.bass == kBassHold ? bassBy(root_, bassOf(spot.slot, pj_.scale)) : o.bass ? bassBy(root_, root_ + iv_[o.bass < notes ? o.bass : notes - 1]) : root_;
}

int LaneNotes::at(Follow f, int songStep, int note, int chord, int inv, int spread, int* out) {
    const int tonic = laneTonic(ln_.root, pj_.key), notch = ln_.base + note;
    int tones[kMaxChordNotes];
    if (f == Follow::Chord) {
        chordOf(songStep);
        if (!chord) {
            const int lane = (int)(&ln_ - g_.lanes);   // (a bass plays the chord's BASS note where it would play the root: Harmony::laneNote)
            const bool bass = bass_ != root_ && lane >= 0 && lane < cap::kLanes && pj_.sounds[lane].role == (uint8_t)Role::Bass && mod(notch, tri_) == 0;
            out[0] = bass ? tonic + bass_ + 12 * floorDiv(notch, tri_) : tonic + root_ + chordTone(iv_, tri_, notch);   // count-ok: an octave
            return 1;
        }
        const int n = n_ ? n_ : stackNotes(g_.prog.stack), low = tonic + 12 * floorDiv(notch, n);   // count-ok: an octave
        if (ledBar_ != bar_ || ledStart_ != start_ || ledNotch_ != notch) {
            int v[kMaxChordNotes];
            for (int k = 0; k < kMaxChordNotes; ++k) tones[k] = iv_[k];
            if (!n_ && g_.prog.stack == STACK_NINTH) easeNinth(tones);
            if (inv_) nLed_ = voiceChord(low + root_, tones, n, inv_ - 1 < n ? inv_ - 1 : n - 1, 0, v);
            else nLed_ = voiceLead(led_, nLed_, low + root_, tones, n, low, low + 19, v);   // (19: Harmony::chordVoicing's window)
            for (int k = 0; k < nLed_; ++k) led_[k] = v[k];
            ledBar_ = bar_;
            ledStart_ = start_;
            ledNotch_ = notch;
        }
        for (int k = 0; k < nLed_; ++k) out[k] = led_[k];
        spreadVoicing(out, nLed_, spread_ ? spread_ - 1 : g_.prog.spread);
        if (oct_) for (int k = 0; k < nLed_; ++k) out[k] += 12 * oct_;   // count-ok: an octave
        return nLed_;
    }
    const int low = degreeNote(tonic, pj_.scale, notch), n = kChords[chord].count;
    if (n < kTriad) return chordNotes(low, chord, inv, spread, out);
    diatonicChord(pj_.scale, notch, n, tones);
    if (n == kNinth && !g_.flatNinths) easeNinth(tones);
    return voiceChord(low, tones, n, inv, spread, out);
}

int drawnNotes(const Project& pj, const Ground& g, int lane, int note, int chord, int inv, int spread, int* out) {
    const LaneHead& ln = g.lanes[lane];
    const Follow f = Harmony::followOf(ln, pj.sounds[lane].role);
    const ChordPlace home;
    const bool fits = lensOf(pj, ln, lane) == Follow::InKey;   // IN KEY: each note to the nearest of the scale, as the sequencer sends it (OWN NOTES: as written)
    const int n = f == Follow::Free ? chordNotes(ln.root + note, chord, inv, spread, out) : LaneNotes(pj, g, ln, home).at(f, 0, note, chord, inv, spread, out);
    for (int k = 0; k < n; ++k) out[k] = clampi(fits ? scaleNote(out[k], pj.key, pj.scale) : out[k], 0, 127);
    return n;
}

}  // namespace app
