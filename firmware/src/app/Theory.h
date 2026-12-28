#ifndef __APP_THEORY_H
#define __APP_THEORY_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/TheoryTables.h"

// Integer maths, no heap: the sequencer calls much of it in the audio interrupt.
namespace app {

inline constexpr const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

inline int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
inline int mod(int a, int b) {
    const int m = a % b;
    return m < 0 ? m + b : m;
}
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline int signOf(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

// A note's name as the key spells it. For the screen only: a file, a MIDI message and a Starter's key are numbers or
// kNoteNames. A minor key's raised seventh is a sharp in a flat key too (C# in D minor).
__attribute__((noinline)) inline const char* spelt(int m, int key, int scale) {
    // from the key up to the major key of its signature, per kScales (OFF's chords are MAJOR's)
    static constexpr uint8_t kMajor[] = {0, 0, 3, 10, 8, 7, 5, 1, 3, 3, 0, 3, 3};
    static constexpr char kFlats[] = "Db\0Eb\0Gb\0Ab\0Bb";
    const int pc = mod(m, 12), major = mod(key + kMajor[scale], 12);
    // F, Bb, Eb, Ab and Db have flats. Six of either: F# and B stay sharp, Eb minor flat.
    const bool flats =
        major == 6 ? key != 6 && key != 11 : (1 << major & (1 << 5 | 1 << 10 | 1 << 3 | 1 << 8 | 1 << 1)) != 0;
    return flats && kNoteNames[pc][1] && pc != mod(key + 11, 12) ? kFlats + (pc - 1) / 2 * 3 : kNoteNames[pc];
}
template <class P>
inline const char* spelt(int m, const P& in) {
    return spelt(m, in.key, in.scale);
}

// "C4" = MIDI 60.
template <int N, class P>
inline void noteName(Str<N>& out, int m, const P& in) {
    out.add(spelt(m, in)).num(floorDiv(m, 12) - 1);
}

struct Scale {
    const char* name;
    uint8_t count;
    uint8_t deg[7];
};
inline constexpr Scale kScales[] = {
    // inline: one copy in the image, not one per translation unit
    {"OFF", 0, {}},
    {"MAJOR", 7, {0, 2, 4, 5, 7, 9, 11}},
    {"MINOR", 7, {0, 2, 3, 5, 7, 8, 10}},
    {"DORIAN", 7, {0, 2, 3, 5, 7, 9, 10}},
    {"PHRYGIAN", 7, {0, 1, 3, 5, 7, 8, 10}},
    {"LYDIAN", 7, {0, 2, 4, 6, 7, 9, 11}},
    {"MIXOLYD", 7, {0, 2, 4, 5, 7, 9, 10}},
    {"LOCRIAN", 7, {0, 1, 3, 5, 6, 8, 10}},
    {"HARM MIN", 7, {0, 2, 3, 5, 7, 8, 11}},
    {"MEL MIN", 7, {0, 2, 3, 5, 7, 9, 11}},
    {"MAJ PENT", 5, {0, 2, 4, 7, 9}},
    {"MIN PENT", 5, {0, 3, 5, 7, 10}},
    {"BLUES", 6, {0, 3, 5, 6, 7, 10}},
};
constexpr int kScaleCount = sizeof(kScales) / sizeof(kScales[0]);

inline bool scaleHas(int scale, int degree) {
    const Scale& s = kScales[scale];
    for (int i = 0; i < s.count; ++i)
        if (s.deg[i] == degree) return true;
    return false;
}

inline int scaleNote(int m, int key, int scale) {
    if (scale <= 0 || scale >= kScaleCount) return m;
    const Scale& sc = kScales[scale];
    const int pc = mod(m - key, 12);
    int best = 99;
    auto absi = [](int v) { return v < 0 ? -v : v; };
    for (int i = 0; i < sc.count; ++i) {
        const int x = sc.deg[i];
        const int ds[3] = {x - pc, x - pc - 12, x - pc + 12};
        for (int d : ds)
            if (absi(d) < absi(best) || (absi(d) == absi(best) && d < best)) best = d;
    }
    return m + best;
}

struct Chord {
    const char* name;
    uint8_t count;
    uint8_t iv[5];
};
inline constexpr Chord kChords[] = {
    {"OFF", 1, {0}},
    {"MAJ", 3, {0, 4, 7}},
    {"MIN", 3, {0, 3, 7}},
    {"SUS2", 3, {0, 2, 7}},
    {"SUS4", 3, {0, 5, 7}},
    {"DIM", 3, {0, 3, 6}},
    {"AUG", 3, {0, 4, 8}},
    {"MAJ7", 4, {0, 4, 7, 11}},
    {"MIN7", 4, {0, 3, 7, 10}},
    {"DOM7", 4, {0, 4, 7, 10}},
    {"MIN9", 5, {0, 3, 7, 10, 14}},
    {"5TH", 2, {0, 7}},
    {"OCT", 2, {0, 12}},
};
constexpr int kChordCount = sizeof(kChords) / sizeof(kChords[0]);

inline constexpr const char* kArpModes[] = {"OFF", "UP", "DOWN", "UP/DN", "RAND"};
constexpr int kArpModeCount = 5;
static const uint8_t kArpRates[] = {1, 2, 3, 4, 6, 8};   // notes per step
constexpr int kArpRateCount = 6;

constexpr int kMaxChordNotes = 5;
constexpr int kMaxArpNotes = 8;

inline void sortUp(int* v, int n) {
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && v[j - 1] > v[j]; --j) {
            const int t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
}
// Each inversion lifts the lowest note an octave; `v` stays in rotated order, not sorted.
inline void invertUp(int* v, int n, int inv) {
    for (int i = 0; i < inv && n > 1; ++i) {
        const int lo = v[0];
        for (int j = 0; j + 1 < n; ++j) v[j] = v[j + 1];
        v[n - 1] = lo + 12;
    }
}

// `iv`: n semitones above the root, rising. Open voicing (`spread`) lifts every other note an octave.
inline int voiceChord(int root, const int* iv, int n, int inv, int spread, int* out) {
    int v[kMaxChordNotes];
    for (int i = 0; i < n; ++i) v[i] = iv[i];
    invertUp(v, n, inv);
    if (spread)
        for (int i = 0; i < n; ++i)
            if (i % 2) v[i] += 12;
    sortUp(v, n);
    for (int i = 0; i < n; ++i) out[i] = root + v[i];
    return n;
}
inline int chordNotes(int root, int chord, int inv, int spread, int* out) {
    const Chord& c = kChords[chord];
    int n = c.count;
    int v[kMaxChordNotes];
    for (int i = 0; i < n; ++i) v[i] = c.iv[i];
    invertUp(v, n, inv);
    if (spread)
        for (int i = 0; i < n; ++i)
            if (i % 2) v[i] += 12;
    sortUp(v, n);
    for (int i = 0; i < n; ++i) out[i] = root + v[i];
    return n;
}

// `count` notes of the arpeggio over `notes` across `oct` octaves. `rnd` returns [0, 1).
template <class Rnd>
__attribute__((always_inline)) inline void arpSeq(const int* notes, int n, int mode, int oct, int count, Rnd&& rnd,
                                                  int* out) {
    int pool[kMaxChordNotes * 4];
    int pn = 0;
    for (int o = 0; o < oct; ++o)
        for (int i = 0; i < n; ++i) pool[pn++] = notes[i] + 12 * o;
    int order[kMaxChordNotes * 8];
    int on = 0;
    if (mode == 2) {
        for (int i = pn - 1; i >= 0; --i) order[on++] = pool[i];
    } else if (mode == 3) {
        for (int i = 0; i < pn; ++i) order[on++] = pool[i];
        for (int i = pn - 2; i >= 1; --i) order[on++] = pool[i];
    } else {
        for (int i = 0; i < pn; ++i) order[on++] = pool[i];
    }
    if (on == 0) {
        for (int i = 0; i < pn; ++i) order[on++] = pool[i];
    }
    for (int i = 0; i < count; ++i) out[i] = mode == 4 ? pool[(int)(rnd() * pn)] : order[i % on];
}

// ---- A degree counts steps of the project scale from the tonic: 0 the tonic, 7 (in a seven-note scale) an octave up,
// -1 the step below it. OFF counts the 12 semitones.

inline int scaleSteps(int scale) {
    const int n = scale > 0 && scale < kScaleCount ? kScales[scale].count : 0;
    return n ? n : 12;
}

inline int degreeNote(int tonic, int scale, int degree) {
    const int n = scaleSteps(scale);
    const int s = mod(degree, n);
    return tonic + 12 * floorDiv(degree, n) + (n == 12 ? s : kScales[scale].deg[s]);
}

// With SCALE OFF the chords are MAJOR's (diatonicChord), so their roots are too.
inline int chordRoot(int tonic, int scale, int degree) {
    return degreeNote(tonic, scaleSteps(scale) == 12 ? 1 : scale, degree);
}

// The scale a borrowed chord comes from: a major third borrows from MINOR, a minor third from MAJOR. One with no clear
// parallel (OFF, the pentatonics, BLUES) is its own.
constexpr int kScaleMajor = 1, kScaleMinor = 2;   // kScales rows: stored by index, so they never move
inline int parallelScale(int scale) {
    if (scale <= 0 || scale >= kScaleCount || kScales[scale].count != kScales[kScaleMajor].count) return scale;
    return scaleHas(scale, 4) ? kScaleMinor : kScaleMajor;
}

constexpr int kTriad = 3, kSeventh = 4, kNinth = 5;

// The chord on `degree` of `scale`: every other scale step, `notes` of them (clamped to kTriad..kMaxChordNotes), as
// semitones above its root, rising (out[0] is 0). OFF's chords are MAJOR's.
inline int diatonicChord(int scale, int degree, int notes, int* out) {
    const int sc = scaleSteps(scale) == 12 ? 1 : scale;
    const int n = clampi(notes, kTriad, kMaxChordNotes);
    const int base = degreeNote(0, sc, degree);
    for (int k = 0; k < n; ++k) out[k] = degreeNote(0, sc, degree + 2 * k) - base;
    return n;
}

enum Stack : uint8_t { STACK_TRIAD, STACK_SEVENTH, STACK_NINTH, STACK_FLAT_NINTH };
constexpr int kStacks = 4;
inline int stackNotes(int stack) { return kTriad + (stack < STACK_NINTH ? stack : (int)STACK_NINTH); }

// The scale puts a flat ninth on a minor chord (the V and II of MINOR, the III and VII of MAJOR), a semitone against
// its root: the eleventh is played there, or over a flat fifth, which the eleventh rubs too, the root again. Over a
// major third it stays.
inline int easedNinth(const int* iv) { return iv[4] == 13 && iv[1] == 3 ? (iv[2] == 7 ? 17 : 12) : iv[4]; }
inline void easeNinth(int* iv) { iv[4] = easedNinth(iv); }
inline int stackedChord(int scale, int degree, int stack, int* out) {
    const int n = diatonicChord(scale, degree, stackNotes(stack), out);
    if (stack == STACK_NINTH) easeNinth(out);
    return n;
}

// A chord's own STACK. Stored + 1 (app/Model.h ChordOwn::stack), append-only. The sus chords, the sixth, the added
// ninth and the bare fifth are counted from the root, so their names are true on every degree.
enum ChordKind : uint8_t { CK_FIFTH, CK_SUS2, CK_SUS4, CK_TRIAD, CK_SEVENTH, CK_NINTH, CK_SIXTH, CK_ADD9 };
constexpr int kChordKinds = 8;
inline int kindChord(int scale, int degree, int kind, int* iv) {   // iv: kMaxChordNotes; returns its notes
    diatonicChord(scale, degree, kMaxChordNotes, iv);
    switch (kind) {
        case CK_FIFTH: iv[1] = 7; return 2;
        case CK_SUS2:
            iv[1] = 2;
            iv[2] = 7;
            return kTriad;
        case CK_SUS4:
            iv[1] = 5;
            iv[2] = 7;
            return kTriad;
        case CK_SEVENTH: return kSeventh;
        case CK_NINTH: easeNinth(iv); return kNinth;
        case CK_SIXTH: iv[kTriad] = 9; return kSeventh;
        case CK_ADD9: iv[kTriad] = 14; return kSeventh;
        default: return kTriad;
    }
}
// The pitch class `pc`, at the nearest place to the root
inline int bassBy(int root, int pc) {
    const int d = mod(pc - root, 12);
    return root + (d > 6 ? d - 12 : d);
}

// A chord tone counted from the root (0 root, 1 third, 2 fifth), past the top an octave up, below 0 an octave down.
inline int chordTone(const int* iv, int n, int index) { return iv[mod(index, n)] + 12 * floorDiv(index, n); }

// A lane's PITCH, the lens its stored notes are read through (app/Lens.h). Ids are stored (append-only): a new lens is
// a new id, a case in lens::pitch and a stop of the knob. AUTO must be resolved by lensOf (app/Spelling.h) first: one
// that reaches lens::pitch is read as OWN NOTES.
enum class Follow : uint8_t { Free = 0, Key = 1, Chord = 2, Auto = 3, InKey = 4, ToChord = 5 };
constexpr int kFollows = 6;   // a file's larger id loads as FREE
static_assert(kFollows == (int)Follow::ToChord + 1, "kFollows counts Follow: a new id moves it");
// What a lane counts positions in: degrees of the scale where it follows the key, tones of the chord where it follows
// the chord, else semitones over its ROOT.
constexpr Follow gridOf(Follow lens) { return lens == Follow::Key || lens == Follow::Chord ? lens : Follow::Free; }
// Not AUTO's reading of a sound: whoever set it meant this lane's ROOT and length of note too, whatever sound plays it.
constexpr bool saysOwnNotes(Follow pitch) {
    return pitch == Follow::Free || pitch == Follow::InKey || pitch == Follow::ToChord;
}

// The note a lane's stored `value` plays under the chord on `chordDegree` (a `stack` of thirds) of `scale` on `tonic`.
inline int followNote(Follow f, int value, int tonic, int scale, int chordDegree, int stack) {
    switch (f) {
        case Follow::Key: return degreeNote(tonic, scale, value);
        case Follow::Chord: {
            int iv[kMaxChordNotes];
            const int n = diatonicChord(scale, chordDegree, stack, iv);
            return chordRoot(tonic, scale, chordDegree) + chordTone(iv, n, value);
        }
        default: break;   // FREE, an unresolved AUTO, and the lenses that are no position's (gridOf)
    }
    return tonic + value;
}

// The project key (0..11) at or below the lane's root (a MIDI note): ROOT picks the octave, the key the pitch class.
inline int laneTonic(int root, int key) { return root - mod(root - key, 12); }

// The notch a world hit's value (0..127) plays: BASE, spread over `range` notches either side, low to high, in
// 2*range+1 equal bins.
inline int hitNotch(int value, int base, int range) {
    const int v = clampi(value, 0, 127), r = range > 0 ? range : 0;
    return base + ((v * (2 * r + 1)) >> 7) - r;
}

// WANDER: the chord a third below, which shares two of its three notes.
inline int wanderDegree(int degree) { return mod(degree - 2, 7); }

// SPREAD on a voiced chord (rising, n notes): 0 close; 1 open, every other note from the second up an octave; 2 wide,
// open with the bass an octave down.
inline void spreadVoicing(int* v, int n, int spread) {
    if (spread <= 0) return;
    for (int i = 1; i < n; i += 2) v[i] += 12;
    if (spread >= 2) v[0] -= 12;
    sortUp(v, n);
}

// STRAY: a CHORD lane goes to the next scale note (`direction` > 0 up, < 0 down), a KEY lane to the next semitone, out
// of key; a FREE lane does not stray. `chordDegree` is unused.
inline int stray(int note, Follow f, int key, int scale, int chordDegree, int direction) {
    (void)chordDegree;
    const int d = signOf(direction);
    if ((f != Follow::Key && f != Follow::Chord) || d == 0) return note;
    if (f == Follow::Key || scaleSteps(scale) == 12) return note + d;
    for (int m = note + d;; m += d)   // a scale holds a note in every octave, so this ends within 12 steps
        if (scaleHas(scale, mod(m - key, 12))) return m;
}

// Bit i = i semitones above its root.
inline uint16_t chordPcs(const int* iv, int n) {
    uint16_t m = 0;
    for (int i = 0; i < n; ++i) m |= (uint16_t)(1u << mod(iv[i], 12));
    return m;
}

// -1 when tonal has no name for them.
inline int chordType(const int* iv, int n) {
    const uint16_t m = chordPcs(iv, n);
    int lo = 0, hi = kChordTypeCount - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (kChordTypes[mid].pcs == m) return mid;
        if (kChordTypes[mid].pcs < m) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

// "Dm7": the root's name and tonal's symbol (a major triad is just "D"); "D?" when the type has no name.
template <int N, class P>
inline void chordName(Str<N>& out, int root, int type, const P& in) {
    out.add(spelt(root, in)).add(type >= 0 && type < kChordTypeCount ? kChordTypes[type].symbol : "?");
}

// One with no name of its own has the name it has over another bass ("F#m/A": the five-note scales' chords).
template <int N, class P>
inline void chordName(Str<N>& out, int root, const int* iv, int n, const P& in) {
    int type = chordType(iv, n);
    for (int k = 1; k < n && type < 0; ++k) {
        int over[kMaxChordNotes];
        for (int i = 0; i < n; ++i) over[i] = iv[i] - iv[k];
        const int t = chordType(over, n);
        if (t < 0) continue;
        chordName(out, root + iv[k], t, in);
        out.ch('/').add(spelt(root, in));
        return;
    }
    chordName(out, root, type, in);
}

// "IIm7". Counted on the scale's own degrees, so MINOR's third chord is "III", where tonal writes "bIII".
template <int N>
inline void romanName(Str<N>& out, int degree, int type) {
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    out.add(kNumerals[mod(degree, (int)(sizeof(kNumerals) / sizeof(kNumerals[0])))])
        .add(type >= 0 && type < kChordTypeCount ? kChordTypes[type].symbol : "");
}

// Voice leading: the chord `iv` on `root` voiced to move least from `prev` (np notes, rising), into `out` (rising);
// returns n. Least top-note move wins, then least total move, then the lower voicing. One that leaves [lo, hi] loses to
// any that fits, which keeps a looping progression from drifting; if none fits, the window is ignored. np 0: root
// position on `root`.
inline int voiceLead(const int* prev, int np, int root, const int* iv, int n, int lo, int hi, int* out) {
    n = clampi(n, 1, kMaxChordNotes);
    if (np <= 0) {
        for (int i = 0; i < n; ++i) out[i] = root + iv[i];
        sortUp(out, n);
        return n;
    }
    const auto absi = [](int v) { return v < 0 ? -v : v; };
    const int prevTop = prev[np - 1];
    int up[kMaxChordNotes];   // the inversion being tried
    for (int i = 0; i < n; ++i) up[i] = root + iv[i];
    // added up only where two voicings tie, in the block that starts a chord's notes
    const auto total = [&](const int* v, int shift) {
        int sum = 0;
        for (int i = 0; i < n; ++i) {
            const int at = v[i] + shift;
            int j = 0;
            while (j < np - 1 && prev[j] < at) ++j;   // prev rises: its nearest is this one or the one under it
            const int over = absi(prev[j] - at), under = j ? at - prev[j - 1] : over;
            sum += under < over ? under : over;
        }
        return sum;
    };
    int best[kMaxChordNotes];
    bool bestFits = false;
    int bestTop = -1, bestSum = -1, bestHigh = 0, bestShift = 0;
    for (int inv = 0; inv < n; ++inv) {
        if (inv) up[inv - 1] += 12;
        int low = up[0], high = up[0];
        for (int i = 1; i < n; ++i) {
            if (up[i] < low) low = up[i];
            if (up[i] > high) high = up[i];
        }
        // top note within a tritone of prev's (the lower on a tie)
        const int near = 12 * floorDiv(prevTop - high + 5, 12);
        // the nearest octave; and one either side when the window refuses it, or the next is as near
        const bool only = low + near >= lo && high + near <= hi && high + near - prevTop > -6;
        for (int shift = only ? near : near - 12; shift <= (only ? near : near + 12); shift += 12) {
            const bool fits = low + shift >= lo && high + shift <= hi, first = bestTop < 0;
            const int top = absi(high + shift - prevTop);
            bool better = first || (fits != bestFits ? fits : top < bestTop);
            int sum = -1;
            if (!first && fits == bestFits && top == bestTop) {
                if (bestSum < 0) bestSum = total(best, bestShift);
                sum = total(up, shift);
                better = sum != bestSum ? sum < bestSum : high + shift < bestHigh;
            }
            if (better) {
                for (int i = 0; i < n; ++i) best[i] = up[i];
                bestFits = fits;
                bestTop = top;
                bestSum = sum;
                bestHigh = high + shift;
                bestShift = shift;
            }
        }
    }
    for (int i = 0; i < n; ++i) out[i] = best[i] + bestShift;
    sortUp(out, n);
    return n;
}

// Euclid: hit i of n when (i * k) mod n < k, rotated right by r. E(3,8) = x..x..x.
inline bool euclidHit(int n, int k, int r, int i) {
    if (k <= 0 || n <= 0) return false;
    return (mod(i - r, n) * k) % n < k;
}

}   // namespace app

#endif
