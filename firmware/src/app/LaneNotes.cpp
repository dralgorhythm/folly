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
    tag_ = lens::tagOf(degree <= lim::kChordDegree.hi ? degree : 0, borrow, lens::shapeOf(o.stack ? o.stack - 1 : -1));
    if (o.stack) n_ = kindChord(scale, degree, o.stack - 1, iv_);
    else { diatonicChord(scale, degree, kMaxChordNotes, iv_); n_ = 0; }
    tri_ = n_ && n_ < kTriad ? n_ : kTriad;
    inv_ = ownInv(o);
    spread_ = ownSpread(o);
    oct_ = ownOctave(o);
    const int notes = n_ ? n_ : stackNotes(p.stack);
    bass_ = o.bass == kBassHold ? bassBy(root_, bassOf(spot.slot, pj_.scale)) : o.bass ? bassBy(root_, root_ + iv_[o.bass < notes ? o.bass : notes - 1]) : root_;
}

__attribute__((noinline)) int lensPitch(const lens::Lane& l, lens::Spelt sp, int root, int key, const lens::Chord* c) { return lens::pitch(sp.note, sp.marks, l, root, key, false, c); }

int LaneNotes::at(const lens::Lane& l, int songStep, lens::Spelt sp, int chord, int inv, int spread, int* out) {
    const Follow f = gridOf(l.lens);
    const int tonic = laneTonic(ln_.root, pj_.key);
    const bool reads = l.lens == Follow::Chord || l.lens == Follow::ToChord;   // (the other lenses ask for no chord)
    if (reads) chordOf(songStep);
    const lens::Chord c{root_, bass_, iv_, tri_, tag_, n_ ? n_ : stackNotes(g_.prog.stack)};
    int tones[kMaxChordNotes];
    if (!chord) {   // a single note: its pitch through the lens
        out[0] = lensPitch(l, sp, ln_.root, pj_.key, reads ? &c : nullptr);
        return 1;
    }
    if (f == Follow::Free) {   // a lane of its own notes: the chord from the note as written, each of its notes fitted as it is sent
        const int n = chordNotes(ln_.root + sp.note, chord, inv, spread, out);
        for (int k = 0; k < n && !(sp.marks & lens::kKept); ++k)
            out[k] = l.lens == Follow::InKey ? pj_.key + lens::pulled(out[k] - pj_.key, pj_.scale) : l.lens == Follow::ToChord ? pj_.key + lens::toChord(out[k] - pj_.key, c) : out[k];
        return n;
    }
    if (f == Follow::Chord) {
        const int notch = l.base + lens::notchOf(sp.note, sp.marks, f, l.home);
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
    // a chord on a lane that follows the key: its root goes where its single note goes, and it is stacked from there (lens::stackedOn)
    const lens::Stacked on = lens::stackedOn(lens::plays(sp.note, sp.marks, l, nullptr), pj_.scale);
    const int low = degreeNote(tonic, pj_.scale, on.degree), n = kChords[chord].count;
    int count;
    if (n < kTriad) count = chordNotes(low, chord, inv, spread, out);
    else {
        diatonicChord(pj_.scale, on.degree, n, tones);
        if (n == kNinth && !g_.flatNinths) easeNinth(tones);
        count = voiceChord(low, tones, n, inv, spread, out);
    }
    for (int k = 0; k < count; ++k) out[k] += on.above;
    return count;
}

int drawnNotes(const Project& pj, const Ground& g, int lane, const LaneNote& note, int chord, int inv, int spread, int* out) {
    const LaneHead& ln = g.lanes[lane];
    const ChordPlace first;
    lens::Lane l = laneLens(pj, ln, lane);
    l.home = note.home;
    const int n = LaneNotes(pj, g, ln, first).at(l, 0, note.sp, chord, inv, spread, out);
    for (int k = 0; k < n; ++k) out[k] = clampi(out[k], 0, 127);
    return n;
}

}  // namespace app
