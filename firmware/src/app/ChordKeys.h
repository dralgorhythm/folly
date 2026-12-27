// A keyboard on MIDI IN sets the band's chord (M15; design 14.5, 14.6). The keys held are read as one of the key's chords: one finger is the chord
// built on that note, more are the chord they fit best (a seventh, a ninth or an inversion is still its chord), from the parallel scale (BORROW)
// when that fits better. Notes on the channel CHORDS ON names (app/Wires.h) do it, and with HARMONY held every channel's (Instrument::chordNote).
//
// Playing, a chord sounds from the next bar line, as a tapped one does (Harmony::tap), and holding the keys keeps it bar after bar; let go,
// the progression goes on. Stopped, each chord is written at HARMONY's slot cursor. Pure logic, main loop: Ui::chordKeys acts on what poll says.
#pragma once
#include <stdint.h>

#include "app/Theory.h"
#include "core/Capacity.h"
#include "core/Cold.h"

namespace app {

struct FoundChord {
    int8_t degree = -1;   // 0..6 (lim::kChordDegree); -1: no chord of this key
    bool borrow = false;  // from the parallel scale
    bool ok() const { return degree >= 0; }
};

struct NoteSet {   // a bit per MIDI note
    static constexpr int kNotes = 128, kWords = kNotes / 32;   // count-ok: MIDI's notes
    uint32_t w[kWords] = {};
    void set(int n) { w[(n >> 5) & (kWords - 1)] |= 1u << (n & 31); }
    bool has(int n) const { return w[n >> 5] >> (n & 31) & 1; }
    bool any() const { return (w[0] | w[1] | w[2] | w[3]) != 0; }
};

// The chord `keys` spell in `key` and `scale`. A scale of fewer than seven notes has that many chords.
DBOY_COLD inline FoundChord chordOf(const NoteSet& keys, int key, int scale) {
    FoundChord best;
    uint32_t held = 0;   // pitch classes over the key's tonic
    int bass = -1;
    for (int n = 0; n < NoteSet::kNotes; ++n)
        if (keys.has(n)) {
            const int pc = mod(n - key, 12);
            if (bass < 0) bass = pc;
            held |= 1u << pc;
        }
    if (!held) return best;
    const bool one = (held & (held - 1)) == 0;
    const int home = scaleSteps(scale) == 12 ? kScaleMajor : scale;   // (OFF plays MAJOR's chords: diatonicChord)
    int top = 0;
    for (int b = 0; b < 2; ++b) {   // count-ok: the key's own chords, then the parallel's
        const int sc = b ? parallelScale(scale) : home;
        if (b && sc == scale) break;
        for (int d = 0; d < scaleSteps(sc); ++d) {
            const int root = degreeNote(0, sc, d);
            if (one && root != bass) continue;   // one finger names the root
            int iv[kMaxChordNotes];
            diatonicChord(sc, d, kMaxChordNotes, iv);
            uint32_t triad = 0, ninth = 0;
            for (int i = 0; i < kMaxChordNotes; ++i) (i < kTriad ? triad : ninth) |= 1u << mod(root + iv[i], 12);
            const int in = __builtin_popcount(held & triad), over = __builtin_popcount(held & ninth & ~triad), out = __builtin_popcount(held & ~(triad | ninth));
            if (!one && in < 2) continue;   // count-ok: two tones of its triad, or it is not that chord
            const int score = 8 * in - 2 * over - 6 * out + (root == bass ? 4 : 0) + ((held >> root) & 1 ? 2 : 0) + (b ? 0 : 1);
            if (!best.ok() || score > top) { top = score; best.degree = (int8_t)d; best.borrow = b != 0; }
        }
    }
    return best;
}

class ChordKeys {
   public:
    // Fingers don't land together: a chord is read this long after its last key.
    static constexpr uint32_t kSettleMs = 30;
    enum class Say : uint8_t { None, Play, Hold, Write };   // Play: a new chord; Hold: the same, for one more bar; Write: stopped

    // A key struck (the control queue's note-on), after this pass's poll
    void strike(int note, uint32_t now) {
        if (!open_) { chord_ = seen_; open_ = true; }
        chord_.set(note);
        at_ = now;
        due_ = true;
    }
    // Once a pass, before the queue is read. `down`: the keys held now. `step`: steps since PLAY.
    Say poll(const NoteSet& down, uint32_t now, bool playing, int step) {
        bool lifted = false, kept = false;
        for (int i = 0; i < NoteSet::kWords; ++i) {
            lifted = lifted || (seen_.w[i] & ~down.w[i]);
            kept = kept || (chord_.w[i] & down.w[i]);
        }
        seen_ = down;
        const int bar = step < 0 ? 0 : step / cap::kStepsPerBar;
        Say s = Say::None;
        if (due_ && !playing) {   // (written when a finger lifts: a slow roll is one chord, not three)
            if (lifted || !down.any()) { due_ = false; s = Say::Write; }
        } else if (due_) {
            if (now - at_ >= kSettleMs) { due_ = false; bar_ = bar; s = Say::Play; }
        } else if (playing && kept && bar != bar_ && step % cap::kStepsPerBar >= cap::kStepsPerBar - cap::kStepsPerBeat) {
            bar_ = bar;   // (asked in the bar's last beat, so a chord let go before it does not run on)
            s = Say::Hold;
        }
        if (lifted) open_ = false;   // the next key starts a new chord, on what is still held
        return s;
    }
    const NoteSet& chord() const { return chord_; }

   private:
    NoteSet seen_, chord_;   // the keys as last looked at, and the ones of the chord being played
    bool open_ = false, due_ = false;
    uint32_t at_ = 0;
    int bar_ = -1;
};

}  // namespace app
