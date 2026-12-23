#include "app/LaneNotes.h"

#include "app/Harmony.h"
#include "app/StepNote.h"

namespace app {

void LaneNotes::chordOf(int bar) {
    if (bar == bar_) return;
    bar_ = bar;
    const Progression& p = g_.prog;
    const int rate = p.rate > 0 ? p.rate : 1, turn = floorDiv(bar, rate);
    const ChordSlot& s = p.slots[p.advance == ADV_WORLD ? 0 : mod(turn, clampi(p.length, 1, cap::kChordSlots))];
    const bool heard = place_.degree >= 0 && (p.advance == ADV_WORLD || turn == floorDiv(place_.bar, rate));
    const bool borrow = heard ? place_.flags & kChordBorrow : s.flags & kSlotBorrow;
    const int scale = borrow ? parallelScale(pj_.scale) : pj_.scale, degree = heard ? place_.degree : s.degree;
    root_ = chordRoot(0, scale, degree);
    diatonicChord(scale, degree, kMaxChordNotes, iv_);
}

int LaneNotes::at(Follow f, int songStep, int note, int chord, int inv, int spread, int* out) {
    const int tonic = laneTonic(ln_.root, pj_.key), notch = ln_.base + note;
    int tones[kMaxChordNotes];
    if (f == Follow::Chord) {
        chordOf(floorDiv(songStep, cap::kStepsPerBar));
        if (!chord) { out[0] = tonic + root_ + chordTone(iv_, kTriad, notch); return 1; }
        const int n = stackNotes(g_.prog.stack), low = tonic + 12 * floorDiv(notch, n);   // count-ok: an octave
        if (ledBar_ != bar_ || ledNotch_ != notch) {
            int v[kMaxChordNotes];
            for (int k = 0; k < kMaxChordNotes; ++k) tones[k] = iv_[k];
            if (g_.prog.stack == STACK_NINTH) easeNinth(tones);
            nLed_ = voiceLead(led_, nLed_, low + root_, tones, n, low, low + 19, v);   // (19: Harmony::chordVoicing's window)
            for (int k = 0; k < nLed_; ++k) led_[k] = v[k];
            ledBar_ = bar_;
            ledNotch_ = notch;
        }
        for (int k = 0; k < nLed_; ++k) out[k] = led_[k];
        spreadVoicing(out, nLed_, g_.prog.spread);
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
    const int n = f == Follow::Free ? chordNotes(ln.root + note, chord, inv, spread, out) : LaneNotes(pj, g, ln, home).at(f, 0, note, chord, inv, spread, out);
    for (int k = 0; k < n; ++k) out[k] = clampi(f == Follow::Free ? scaleNote(out[k], pj.key, pj.scale) : out[k], 0, 127);
    return n;
}

}  // namespace app
