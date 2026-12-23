// The harmony core in app/Theory.h (design section 14): degrees, diatonic chords, names that agree with tonal.js (the fixture is
// generated from it by tools/gen_theory.mjs), chord tones and voice leading.
#include <string.h>
#include <string>

#include <string>

#include "Check.h"
#include "app/Theory.h"
#include "fixtures/theory_tonal.h"

using namespace app;

struct InKey { int key, scale; };   // (what a project is to a note's name)

static int scaleIndex(const char* name) {
    for (int i = 0; i < kScaleCount; ++i) if (!strcmp(kScales[i].name, name)) return i;
    return -1;
}
static int absi(int v) { return v < 0 ? -v : v; }

static void testTonalAgrees() {
    // every scale we ship is the one tonal means by its name (the tables in Theory.h are ours; this pins them)
    int named = 0;
    for (const TonalScale& t : kTonalScales) {
        const int s = scaleIndex(t.ours);
        ok(s > 0, t.ours);
        if (s <= 0) continue;
        ++named;
        bool same = kScales[s].count == t.count;
        for (int i = 0; same && i < t.count; ++i) same = kScales[s].deg[i] == t.semis[i];
        ok(same, t.ours);
    }
    ok(named == kScaleCount - 1, "every scale but OFF is in tonal's dictionary");

    // the chord on every degree of every seven-note scale, as a triad, seventh and ninth: tonal's name and numeral
    for (const TonalChord& t : kTonalChords) {
        const int s = scaleIndex(t.ours);
        int iv[kMaxChordNotes];
        const int n = diatonicChord(s, t.degree, t.notes, iv);
        const int type = chordType(iv, n);
        Str<16> sym, roman;
        if (type >= 0) sym.add(kChordTypes[type].symbol);
        romanName(roman, t.degree, type);
        char what[64];
        snprintf(what, sizeof what, "%s degree %d, %d notes: %s, tonal %s", t.ours, t.degree + 1, t.notes, sym.c_str(), t.symbol);
        ok(n == t.notes && type >= 0 && !strcmp(sym.c_str(), t.symbol), what);
        if (t.roman[0]) ok(!strcmp(roman.c_str(), t.roman), what);
    }

    // the table is sorted (chordType bisects it) and keyed by unique sets that hold their root
    bool sorted = true;
    for (int i = 0; i < kChordTypeCount; ++i) {
        if (!(kChordTypes[i].pcs & 1)) sorted = false;
        if (i && kChordTypes[i - 1].pcs >= kChordTypes[i].pcs) sorted = false;
    }
    ok(sorted, "kChordTypes: sorted, unique, root in every set");

    // the per-step chords the sequencer already plays have tonal's names
    static const struct { const char* ours; const char* symbol; } kNames[] = {
        {"MAJ", ""}, {"MIN", "m"}, {"SUS2", "sus2"}, {"SUS4", "sus4"}, {"DIM", "dim"}, {"AUG", "aug"},
        {"MAJ7", "maj7"}, {"MIN7", "m7"}, {"DOM7", "7"}, {"MIN9", "m9"}, {"5TH", "5"},
    };
    for (const auto& k : kNames)
        for (int c = 0; c < kChordCount; ++c) {
            if (strcmp(kChords[c].name, k.ours)) continue;
            int iv[kMaxChordNotes];
            for (int i = 0; i < kChords[c].count; ++i) iv[i] = kChords[c].iv[i];
            const int type = chordType(iv, kChords[c].count);
            ok(type >= 0 && !strcmp(kChordTypes[type].symbol, k.symbol), k.ours);
        }
}

static void testDegrees() {
    const int major = scaleIndex("MAJOR"), pent = scaleIndex("MIN PENT");
    ok(degreeNote(60, major, 0) == 60 && degreeNote(60, major, 4) == 67 && degreeNote(60, major, 7) == 72, "major: I, V, octave");
    ok(degreeNote(60, major, -1) == 59 && degreeNote(60, major, -7) == 48 && degreeNote(60, major, -8) == 47, "major: below the tonic");
    ok(degreeNote(57, pent, 5) == 69 && degreeNote(57, pent, -1) == 55, "pentatonic: five steps an octave");
    ok(degreeNote(60, 0, 13) == 73 && scaleSteps(0) == 12, "OFF counts semitones");
    // every degree of every scale rises, and is in the scale
    for (int s = 0; s < kScaleCount; ++s) {
        bool rising = true, inside = true;
        for (int d = -20; d < 20; ++d) {
            if (degreeNote(62, s, d + 1) <= degreeNote(62, s, d)) rising = false;
            if (s && !scaleHas(s, mod(degreeNote(62, s, d) - 62, 12))) inside = false;
        }
        ok(rising && inside, kScales[s].name);
    }
}

static void testChords() {
    const int minor = scaleIndex("MINOR");
    int iv[kMaxChordNotes];
    ok(diatonicChord(minor, 3, kTriad, iv) == 3 && iv[0] == 0 && iv[1] == 3 && iv[2] == 7, "minor iv is minor");
    ok(diatonicChord(minor, 6, kSeventh, iv) == 4 && iv[1] == 4 && iv[3] == 10, "minor VII7 is dominant");
    ok(diatonicChord(minor, 0, kNinth, iv) == 5 && iv[4] == 14, "the ninth sits above the octave");
    // STACK at NINTH: no minor chord keeps a semitone against its root, in any scale; NINTH b9 is the scale's own stack
    ok(stackedChord(minor, 4, STACK_NINTH, iv) == 5 && iv[4] == 17 && std::string(kChordTypes[chordType(iv, 5)].symbol) == "m7add11", "minor Vm7 takes the eleventh");
    ok(stackedChord(minor, 1, STACK_NINTH, iv) == 5 && iv[4] == 12 && std::string(kChordTypes[chordType(iv, 5)].symbol) == "m7b5", "minor IIm7b5 takes its root again");
    ok(stackedChord(minor, 4, STACK_FLAT_NINTH, iv) == 5 && iv[4] == 13, "NINTH b9 keeps it");
    for (int s = 0; s < kScaleCount; ++s)
        for (int d = 0; d < scaleSteps(s); ++d)
            for (int k = 0; k < kStacks; ++k) {
                int in[kMaxChordNotes] = {}, own[kMaxChordNotes] = {};
                const int n = stackedChord(s, d, k, in);
                ok(n == diatonicChord(s, d, stackNotes(k), own), "as many notes as the scale's");
                const bool clash = n == 5 && own[1] == 3 && own[4] == 13;
                if (k == STACK_NINTH && clash) ok(in[4] != 13 && in[4] > in[3], "a flat ninth on a minor chord goes, and the chord still rises");
                else ok(!memcmp(in, own, sizeof in), "every other chord is the scale's own");
                for (int i = 0; i < n && scaleSteps(s) != 12; ++i) ok(scaleHas(s, mod(degreeNote(0, s, d) + in[i], 12)), "and every note is in the key");
            }
    ok(diatonicChord(minor, 7, kTriad, iv) == 3 && iv[1] == 3, "degree 7 is degree 0 again");
    ok(diatonicChord(minor, 0, 99, iv) == kMaxChordNotes && diatonicChord(minor, 0, 0, iv) == kTriad, "notes clamped");
    int off[kMaxChordNotes] = {}, maj[kMaxChordNotes] = {};
    diatonicChord(0, 1, kSeventh, off);
    diatonicChord(scaleIndex("MAJOR"), 1, kSeventh, maj);
    ok(!memcmp(off, maj, sizeof off), "OFF's chords are MAJOR's");

    Str<16> nm;
    diatonicChord(minor, 4, kTriad, iv);
    chordName(nm, 57 + 7, chordType(iv, 3), InKey{9, minor});
    ok(!strcmp(nm.c_str(), "Em"), "A minor's v is Em");
    nm.clear();
    chordName(nm, 60, -1, InKey{9, minor});
    ok(!strcmp(nm.c_str(), "C?"), "no name prints ?");
    const int sixth[3] = {0, 4, 9};
    nm.clear();
    chordName(nm, 57, sixth, 3, InKey{9, minor});
    ok(!strcmp(nm.c_str(), "F#m/A"), "a chord with no name of its own is named over its bass");
    // a key is spelled with its own signature
    const auto notesOf = [](int key, const char* scale) {   // the seven notes of the key, from its root
        std::string out;
        const int sc = scaleIndex(scale);
        for (int i = 0; i < kScales[sc].count; ++i) out += std::string(i ? " " : "") + spelt(key + kScales[sc].deg[i], key, sc);
        return out;
    };
    const auto spells = [&](int key, const char* scale, const char* want) { const std::string got = notesOf(key, scale); const std::string line = std::string(scale) + ": " + got; ok(got == want, line.c_str()); };
    spells(10, "MINOR", "Bb C Db Eb F Gb Ab");
    spells(3, "MAJOR", "Eb F G Ab Bb C D");
    spells(3, "MINOR", "Eb F Gb Ab Bb B Db");   // (its sixth is written Cb: no key cap says that)
    spells(9, "MINOR", "A B C D E F G");
    spells(4, "MAJOR", "E F# G# A B C# D#");
    spells(1, "MINOR", "C# D# E F# G# A B");
    spells(6, "MAJOR", "F# G# A# B C# D# F");
    spells(7, "DORIAN", "G A Bb C D E F");
    spells(2, "HARM MIN", "D E F G A Bb C#");   // the raised seventh is a sharp
    ok(!strcmp(spelt(10, 10, 0), "Bb"), "SCALE OFF is spelled as MAJOR, as its chords are");
    ok(!strcmp(spelt(61, 0, 0), "C#"), "C has sharps");
    const int tri0[3] = {0, 4, 7};
    nm.clear();
    chordName(nm, 61, chordType(tri0, 3), InKey{10, minor});
    ok(!strcmp(nm.c_str(), "Db"), "B flat minor's III is Db");
    int nameless = 0;
    for (int s = 0; s < kScaleCount; ++s)
        for (int d = 0; d < scaleSteps(s); ++d) {
            nm.clear();
            const int n = diatonicChord(s, d, kTriad, iv);
            chordName(nm, 60, iv, n, InKey{9, minor});
            nameless += strchr(nm.c_str(), '?') != nullptr;
        }
    ok(nameless == 0, "every triad HARMONY can show has a name");

    const int tri[3] = {0, 4, 7};
    ok(chordTone(tri, 3, 0) == 0 && chordTone(tri, 3, 2) == 7 && chordTone(tri, 3, 3) == 12 && chordTone(tri, 3, -1) == -5,
       "chord tones wrap by octaves");
    const int inv[3] = {4, 7, 12};   // an inversion names the same chord
    ok(chordType(inv, 3) == chordType(tri, 3), "first inversion is still major");
    // every type in the table round-trips through chordType
    bool all = true;
    for (int t = 0; t < kChordTypeCount; ++t) {
        int v[12], n = 0;
        for (int i = 0; i < 12; ++i) if (kChordTypes[t].pcs & (1 << i)) v[n++] = i;
        if (chordType(v, n) != t) all = false;
    }
    ok(all, "every chord type is found by its notes");
}

static void testVoiceLeading() {
    int out[kMaxChordNotes];
    const int cmaj[3] = {0, 4, 7};
    ok(voiceLead(nullptr, 0, 48, cmaj, 3, 0, 127, out) == 3 && out[0] == 48 && out[2] == 55, "no previous chord: root position");

    // C (48 52 55) to F: the nearest inversion is C F A (48 53 57)
    const int c[3] = {48, 52, 55};
    voiceLead(c, 3, 53, cmaj, 3, 0, 127, out);
    ok(out[0] == 48 && out[1] == 53 && out[2] == 57, "C to F: C F A");
    // to G: B D G (47 50 55), the top note held
    voiceLead(c, 3, 55, cmaj, 3, 0, 127, out);
    ok(out[0] == 47 && out[1] == 50 && out[2] == 55, "C to G: B D G");

    // every move between triads of every seven-note scale, from every voicing of the first: a major or minor top line moves by at
    // most 2 semitones (their widest gap is a fourth); a diminished or augmented chord's at most 3
    int worst = 0, worstWide = 0;
    for (int s = 1; s < kScaleCount; ++s) {
        if (kScales[s].count != 7) continue;
        for (int a = 0; a < 7; ++a)
            for (int b = 0; b < 7; ++b)
                for (int i = 0; i < 3; ++i) {
                    int ia[kMaxChordNotes], ib[kMaxChordNotes], pa[kMaxChordNotes];
                    diatonicChord(s, a, kTriad, ia);
                    diatonicChord(s, b, kTriad, ib);
                    for (int k = 0; k < 3; ++k) pa[k] = degreeNote(60, s, a) + ia[k];
                    invertUp(pa, 3, i);
                    sortUp(pa, 3);
                    voiceLead(pa, 3, degreeNote(48, s, b), ib, 3, 0, 127, out);
                    const int move = absi(out[2] - pa[2]);
                    const int ty = chordType(ib, 3);
                    const bool plain = ty >= 0 && (!strcmp(kChordTypes[ty].symbol, "") || !strcmp(kChordTypes[ty].symbol, "m"));
                    if (plain && move > worst) worst = move;
                    if (move > worstWide) worstWide = move;
                }
    }
    ok(worst <= 2, "major/minor top line moves at most 2");
    ok(worstWide <= 3, "any triad's top line moves at most 3");

    // a looping I V vi IV, voiced 64 times round with sevenths, stays inside its window and is the same every lap
    const int major = scaleIndex("MAJOR");
    const int prog[4] = {0, 4, 5, 3};
    int prev[kMaxChordNotes], np = 0, lap1[4][kMaxChordNotes] = {}, lo = 52, hi = 76;
    bool inside = true, repeats = true;
    for (int lap = 0; lap < 64; ++lap)
        for (int k = 0; k < 4; ++k) {
            int iv[kMaxChordNotes];
            const int n = diatonicChord(major, prog[k], kSeventh, iv);
            voiceLead(prev, np, degreeNote(60, major, prog[k]), iv, n, lo, hi, out);
            for (int i = 0; i < n; ++i) {
                if (out[i] < lo || out[i] > hi) inside = false;
                prev[i] = out[i];
            }
            np = n;
            if (lap == 1) memcpy(lap1[k], out, sizeof out);
            if (lap > 1 && memcmp(lap1[k], out, sizeof out)) repeats = false;
        }
    ok(inside, "I V vi IV stays in its window");
    ok(repeats, "and repeats lap for lap");

    // a window no voicing fits is ignored, not obeyed into silence
    ok(voiceLead(c, 3, 53, cmaj, 3, 60, 61, out) == 3 && out[2] == 57, "an impossible window is ignored");

    // whatever the chord, the choice is the comment's over voiceLead: nothing it may take is nearer (it adds the moves up only where two tie)
    const auto cost = [](const int* prev, int np, const int* v, int n, int lo, int hi) {
        int sum = 0;
        for (int i = 0; i < n; ++i) {
            int d = absi(v[i] - prev[0]);
            for (int j = 1; j < np; ++j) d = absi(v[i] - prev[j]) < d ? absi(v[i] - prev[j]) : d;
            sum += d;
        }
        const int out = v[0] < lo || v[n - 1] > hi, top = absi(v[n - 1] - prev[np - 1]);
        return ((out * 1000L + top) * 1000L + sum) * 1000L + v[n - 1];
    };
    uint32_t r = 1;
    const auto roll = [&](int m) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (int)(r % (uint32_t)m); };
    int farther = 0;
    for (int t = 0; t < 20000; ++t) {
        int before[kMaxChordNotes], iv[kMaxChordNotes] = {}, got[kMaxChordNotes];
        const int nb = 1 + roll(kMaxChordNotes), n = 1 + roll(kMaxChordNotes), root = 30 + roll(50), low = 30 + roll(40), high = low + 19;
        for (int i = 0; i < nb; ++i) before[i] = 40 + roll(40);
        for (int i = 1; i < n; ++i) iv[i] = iv[i - 1] + 1 + roll(5);
        sortUp(before, nb);
        voiceLead(before, nb, root, iv, n, low, high, got);
        const long mine = cost(before, nb, got, n, low, high);
        for (int inv = 0; inv < n; ++inv) {
            int u[kMaxChordNotes];
            for (int i = 0; i < n; ++i) u[i] = root + iv[i];
            invertUp(u, n, inv);
            sortUp(u, n);
            const int near = 12 * floorDiv(before[nb - 1] - u[n - 1] + 5, 12);
            for (int oct = -1; oct <= 1; ++oct) {
                int v[kMaxChordNotes];
                for (int i = 0; i < n; ++i) v[i] = u[i] + near + 12 * oct;
                farther += cost(before, nb, v, n, low, high) < mine;
            }
        }
    }
    ok(farther == 0, "no voicing it may take is nearer than the one it takes");
}

static void testFollow() {
    // A minor, tonic A3; the chord moves i -> VI (F major). Each lane follows its own way.
    const int minor = scaleIndex("MINOR");
    ok(followNote(Follow::Free, 7, 57, minor, 5, kTriad) == 64, "FREE ignores the chord");
    ok(followNote(Follow::Auto, 7, 57, minor, 5, kTriad) == 64 && stray(60, Follow::Auto, 9, minor, 0, 1) == 60, "an unresolved AUTO plays as FREE");
    ok(followNote(Follow::Key, 2, 57, minor, 0, kTriad) == 60 && followNote(Follow::Key, 2, 57, minor, 5, kTriad) == 60,
       "KEY stays on its degree whatever the chord");
    ok(followNote(Follow::Chord, 0, 57, minor, 0, kTriad) == 57 && followNote(Follow::Chord, 0, 57, minor, 5, kTriad) == 65,
       "CHORD's 0 is the root: A, then F");
    ok(followNote(Follow::Chord, 1, 57, minor, 5, kTriad) == 69 && followNote(Follow::Chord, 3, 57, minor, 5, kTriad) == 77,
       "CHORD counts chord tones, wrapping up an octave");
    ok(chordRoot(57, 0, 1) == 59 && chordRoot(57, 0, 6) == 68 && chordRoot(57, minor, 1) == degreeNote(57, minor, 1),
       "SCALE OFF: the II of A is on B, as MAJOR's, not a semitone up");
}

static void testStray() {
    const int minor = scaleIndex("MINOR"), pent = scaleIndex("MIN PENT");
    // A minor: from C (a chord tone of i), a CHORD lane strays to the scale neighbours B and D; a KEY lane to B and C#
    ok(stray(60, Follow::Chord, 9, minor, 0, 1) == 62 && stray(60, Follow::Chord, 9, minor, 0, -1) == 59, "CHORD strays by scale step");
    ok(stray(60, Follow::Key, 9, minor, 0, 1) == 61 && stray(60, Follow::Key, 9, minor, 0, -1) == 59, "KEY strays by semitone");
    ok(stray(60, Follow::Free, 9, minor, 0, 1) == 60 && stray(60, Follow::Chord, 9, minor, 0, 0) == 60, "FREE, or no direction: no stray");
    ok(stray(61, Follow::Chord, 9, minor, 0, 1) == 62, "off the scale: the next scale note that way");
    ok(stray(60, Follow::Chord, 9, pent, 0, 1) == 62 && stray(62, Follow::Chord, 9, pent, 0, 1) == 64, "pentatonic steps");
    ok(stray(60, Follow::Chord, 9, 0, 0, -1) == 59, "OFF: a semitone");
    // a CHORD stray always lands in key
    bool inKey = true;
    for (int s = 1; s < kScaleCount; ++s)
        for (int m = 40; m < 90; ++m)
            for (int d = -1; d <= 1; d += 2) if (!scaleHas(s, mod(stray(m, Follow::Chord, 2, s, 0, d) - 2, 12))) inKey = false;
    ok(inKey, "a CHORD lane's stray stays in key");
}

static void testBorrow() {
    ok(!strcmp(kScales[kScaleMajor].name, "MAJOR") && !strcmp(kScales[kScaleMinor].name, "MINOR"), "the parallel rows are MAJOR and MINOR");
    ok(parallelScale(scaleIndex("MAJOR")) == kScaleMinor && parallelScale(scaleIndex("MIXOLYD")) == kScaleMinor &&
       parallelScale(scaleIndex("LYDIAN")) == kScaleMinor, "major-third scales borrow from MINOR");
    ok(parallelScale(scaleIndex("MINOR")) == kScaleMajor && parallelScale(scaleIndex("DORIAN")) == kScaleMajor &&
       parallelScale(scaleIndex("HARM MIN")) == kScaleMajor, "minor-third scales borrow from MAJOR");
    ok(parallelScale(0) == 0 && parallelScale(scaleIndex("MIN PENT")) == scaleIndex("MIN PENT") && parallelScale(scaleIndex("BLUES")) == scaleIndex("BLUES"),
       "OFF, pentatonics and BLUES borrow nothing");
    // C major's borrowed iv is Fm, its borrowed bVI is Ab (A minor's VI on C's tonic)
    int iv[kMaxChordNotes];
    diatonicChord(parallelScale(scaleIndex("MAJOR")), 3, kTriad, iv);
    ok(iv[1] == 3, "borrowed iv in major is minor");
    ok(degreeNote(60, parallelScale(scaleIndex("MAJOR")), 5) == 68, "borrowed VI sits on Ab");
}

int main() {
    testBorrow();
    testStray();
    testFollow();
    testTonalAgrees();
    testDegrees();
    testChords();
    testVoiceLeading();
    return done();
}
