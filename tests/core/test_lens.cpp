// app/Lens.h: a step stores its pitch and the chord it was written over; the lane's PITCH is a lens. What is heard and
// spelt plays back as heard, whatever the key, scale, BASE and chord.
#include "Check.h"
#include "app/Lens.h"

using namespace app;

namespace {

struct Now {   // a chord as Harmony::dealTones works it out
    int iv[kMaxChordNotes];
    lens::Chord c;
};
void deal(Now& n, int scale, int degree, bool borrow, int kind /* a ChordKind, -1: the Ground's stack */,
          int bassTone = 0) {
    const int sc = borrow ? parallelScale(scale) : scale;
    int notes = 0;
    if (kind >= 0) notes = kindChord(sc, degree, kind, n.iv);
    else diatonicChord(sc, degree, kMaxChordNotes, n.iv);
    n.c.root = chordRoot(0, sc, degree);
    n.c.iv = n.iv;
    n.c.tri = kind >= 0 && notes < kTriad ? notes : kTriad;
    n.c.bass = bassTone ? bassBy(n.c.root, n.c.root + n.iv[bassTone]) : n.c.root;
    n.c.tag = lens::tagOf(degree, borrow, lens::shapeOf(kind));
    n.c.all = notes;   // 0: the Ground's STACK, a triad here unless the test says
}
lens::Lane lane(Follow f, int over, int hs, int now, int base = 0, bool bass = false) {
    return {f, (uint8_t)(over | hs << 4), (int8_t)base, (uint8_t)now, bass};
}
constexpr int kKinds[] = {-1, CK_FIFTH, CK_SUS2, CK_SUS4, CK_TRIAD, CK_SEVENTH, CK_NINTH, CK_SIXTH, CK_ADD9};

void testTables() {
    int wrong = 0, up = 0;
    for (int sc = 0; sc < kScaleCount; ++sc)
        for (int m = -30; m < 60; ++m) {
            wrong += lens::pulled(m, sc) != scaleNote(m, 0, sc);
            int above;
            const int d = lens::degreeOf(m, sc, above);
            wrong += degreeNote(0, sc, d) + above != m || above < 0 || degreeNote(0, sc, d + 1) <= m;
            const int next = m + lens::tab(sc).up[mod(m, 12)];
            up += next <= m || lens::pulled(next, sc) != next;
            for (int x = m + 1; x < next; ++x) up += lens::pulled(x, sc) == x;
        }
    ok(wrong == 0, "the pull is scaleNote's, and a note is its degree and what it has above it");
    int chords = 0;
    for (int sc = 0; sc < kScaleCount; ++sc)
        for (int degree = 0; degree < lens::kDegrees; ++degree) {
            int iv[kMaxChordNotes];
            diatonicChord(sc, degree, kTriad, iv);
            const lens::Source s = lens::source(lens::tagOf(degree, false, lens::Thirds), sc);
            chords += s.root != chordRoot(0, sc, degree) || s.iv[0] != iv[0] || s.iv[1] != iv[1] || s.iv[2] != iv[2];
        }
    ok(chords == 0, "a mark's chord is chordRoot's and diatonicChord's, in every scale");
    ok(up == 0, "up is the next note of the scale and none lies between");
}

void testItself() {
    long checked = 0, differ = 0, shortcut = 0;
    for (int sc = 0; sc < kScaleCount; ++sc)
        for (int degree = 0; degree < 7; ++degree)
            for (int borrow = 0; borrow < 2; ++borrow)
                for (int kind : kKinds) {
                    Now n;
                    deal(n, sc, degree, borrow, kind);
                    const lens::Source s = lens::source(n.c.tag, sc);
                    for (int y = -30; y < 54; ++y) {
                        ++checked;
                        // the long way
                        differ += lens::doJob(lens::jobOf(y, s.root, s.iv, s.tri, sc), 0, n.c.root, n.c.bass, n.c.iv,
                                              n.c.tri, sc, false) != y;
                        shortcut += lens::plays(y - 5, n.c.tag, lane(Follow::Chord, 5, sc, sc), &n.c) != y;
                        shortcut += lens::plays(y, n.c.tag, lane(Follow::Key, 0, sc, sc), nullptr) != y;
                    }
                }
    printf("  itself: %ld notes\n", checked);
    ok(differ == 0, "under the chord it was written over a note is itself, by the sums");
    ok(shortcut == 0, "... and by the short way, on FOLLOWS CHORD and FOLLOWS KEY");
}

// Written over one chord, a position plays the same position of another.
void testPositions() {
    long chord = 0, fifth = 0, key = 0, round = 0;
    for (int sc = 0; sc < kScaleCount; ++sc)
        for (int over = 0; over < 12; over += 5)
            for (int notch = -9; notch <= 12; ++notch) {
                const uint8_t home = (uint8_t)(over | sc << 4);
                // Every scale of its size.
                const lens::Spelt k = lens::atNotch(notch, Follow::Key, home, lens::tagOf(0, false, lens::Thirds));
                round += lens::notchOf(k.note, k.marks, Follow::Key, home) != notch;
                for (int now = 0; now < kScaleCount; ++now)
                    for (int base = -3; base <= 3; ++base)
                        if (scaleSteps(now) == scaleSteps(sc))
                            key += lens::plays(k.note, k.marks, lane(Follow::Key, over, sc, now, base), nullptr) !=
                                degreeNote(0, now, notch + base);
                for (int wd = 0; wd < 7; ++wd)
                    for (int wk : kKinds) {
                        Now w;
                        deal(w, sc, wd, wd == 3, wk);
                        const lens::Spelt c = lens::atNotch(notch, Follow::Chord, home, w.c.tag);
                        round += lens::notchOf(c.note, c.marks, Follow::Chord, home) != notch;
                        for (int d = 0; d < 7; ++d)
                            for (int kind : kKinds)
                                for (int base = -2; base <= 2; base += 2) {
                                    Now n;
                                    deal(n, sc, d, d == 5, kind);
                                    const int was = n.c.root + chordTone(n.c.iv, n.c.tri, notch + base);
                                    const int is =
                                        lens::plays(c.note, c.marks, lane(Follow::Chord, over, sc, sc, base), &n.c);
                                    if (w.c.tri == n.c.tri) chord += is != was;
                                    else fifth += is != was;
                                }
                    }
            }
    ok(round == 0, "a position written is the position read");
    ok(key == 0, "a degree plays the degree, in every scale of its size and on every BASE");
    ok(chord == 0, "a chord tone plays that tone of whatever chord sounds, on every BASE");
    printf("  to or from a bare fifth: %ld of the notes differ from the old count (a fifth stays the fifth now)\n",
           fifth);
}

void testBass() {
    Now w, n;
    const int minor = kScaleMinor;
    deal(w, minor, 0, false, -1);
    deal(n, minor, 3, false, -1, 1);   // iv over its third
    ok(n.c.bass != n.c.root, "the chord has a bass of its own");
    const lens::Spelt root = lens::atNotch(0, Follow::Chord, 0 | minor << 4, w.c.tag),
                      third = lens::atNotch(1, Follow::Chord, 0 | minor << 4, w.c.tag),
                      up = lens::atNotch(3, Follow::Chord, 0 | minor << 4, w.c.tag);
    ok(lens::plays(root.note, root.marks, lane(Follow::Chord, 0, minor, minor, 0, true), &n.c) == n.c.bass,
       "a bass plays the chord's BASS where it would play the root");
    ok(lens::plays(up.note, up.marks, lane(Follow::Chord, 0, minor, minor, 0, true), &n.c) == n.c.bass + 12,
       "... in every octave");
    ok(lens::plays(root.note, root.marks, lane(Follow::Chord, 0, minor, minor, 0, false), &n.c) == n.c.root,
       "another lane plays the root");
    ok(lens::plays(third.note, third.marks, lane(Follow::Chord, 0, minor, minor, 0, true), &n.c) == n.c.root + n.iv[1],
       "a bass's third is the third");
    // No short way round a bass of the chord's own.
    deal(n, minor, 0, false, -1, 2);
    ok(lens::plays(root.note, root.marks, lane(Follow::Chord, 0, minor, minor, 0, true), &n.c) == n.c.bass,
       "under its own chord too");
}

void testLenses() {
    const int major = kScaleMajor, minor = kScaleMinor, root = 60, key = 0;
    Now c, f;
    deal(c, major, 0, false, -1);   // C
    deal(f, major, 3, false, -1);   // F
    const auto through = [&](Follow lens, const lens::Spelt& s, const Now& n, int scale = kScaleMajor, int k = 0) {
        return lens::pitch(s.note, s.marks, lane(lens, 0, major, scale), root, k, false, &n.c);
    };
    const lens::Spelt fs = lens::spell(66, lane(Follow::Free, 0, major, major), root, key, false, &c.c);
    ok(fs.note == 6 && !(fs.marks & lens::kKept), "OWN NOTES stores what was played");
    ok(through(Follow::Free, fs, c) == 66 && through(Follow::Free, fs, f, minor, 3) == 66,
       "... and plays it, whatever the key and chord");
    ok(through(Follow::Key, fs, c) == 66, "FOLLOWS KEY at home: a note outside the key is itself");
    ok(through(Follow::InKey, fs, c) == 65, "IN KEY: the nearest note of the scale, the lower on a tie");
    ok(through(Follow::ToChord, fs, c) == 67, "TO CHORD: the nearest note of the chord");
    ok(through(Follow::Chord, fs, c) == 66, "FOLLOWS CHORD under its own chord: itself");
    // Under G with a seventh (its own, or the Ground's STACK) an F is the chord's; a triad sends it to G.
    const lens::Spelt fn = lens::Spelt{5, 0};
    Now g7, g, e9, e9own;
    deal(g7, major, 4, false, CK_SEVENTH);
    deal(g, major, 4, false, -1);
    ok(through(Follow::ToChord, fn, g7) == 65 && through(Follow::ToChord, fn, g) == 67,
       "TO CHORD: a note on the chord's seventh is not moved");
    g.c.all = kSeventh;   // 7TH
    ok(through(Follow::ToChord, fn, g) == 65, "... nor when the seventh is the Ground's");
    ok(through(Follow::Chord, lens::atNotch(3, Follow::Chord, 0 | major << 4, g7.c.tag), g7) == 67 + 12,
       "FOLLOWS CHORD still counts round three: the fourth tone is the root, an octave up");
    // E minor's ninth in C major rubs its root: a chord lane plays A there (Theory.h easeNinth), so an F goes to the E.
    deal(e9, major, 2, false, -1);
    e9.c.all = kNinth;
    deal(e9own, major, 2, false, CK_NINTH);
    ok(e9.iv[4] == 13 && through(Follow::ToChord, fn, e9) == 64 && through(Follow::ToChord, fn, e9own) == 64 &&
           through(Follow::ToChord, lens::Spelt{9, 0}, e9) == 69,
       "TO CHORD: a ninth chord's ninth is the one it is played with");
    ok(through(Follow::Chord, fs, f) == 72,
       "... under F: the same job, a semitone over the scale's note above the third");
    // E over C, the third
    const lens::Spelt e = lens::spell(64, lane(Follow::Free, 0, major, major), root, key, false, &c.c);
    ok(through(Follow::Chord, e, f) == 69, "a third is the third of the chord sounding");
    ok(through(Follow::Key, e, c, minor) == 63, "FOLLOWS KEY: a major third is the minor's when the scale is");
    ok(through(Follow::Key, e, c, major, 2) == 54,
       "FOLLOWS KEY: in D it is D's third, in the octave under the lane's ROOT as a degree was before");
    ok(through(Follow::InKey, e, c, major, 2) == 64 && through(Follow::InKey, fs, c, major, 2) == 66 &&
           through(Follow::InKey, lens::Spelt{5, 0}, c, major, 2) == 64,
       "IN KEY: in D it stays where it is, and an F fits to the E");
    lens::Spelt kept = e;
    kept.marks |= lens::kKept;
    ok(through(Follow::Key, kept, c, minor) == 64 && through(Follow::ToChord, kept, f) == 64 &&
           through(Follow::InKey, lens::Spelt{6, lens::kKept}, c) == 66,
       "a kept note is moved by no lens");
    // No hand wrote the step: a lane that follows plays its resting position, whatever the byte holds.
    Now five;
    deal(five, major, 4, false, -1);   // G
    ok(through(Follow::Chord, lens::Spelt{4, 0}, c) == 60 && through(Follow::Chord, lens::Spelt{4, 0}, f) == 65 &&
           through(Follow::Chord, lens::Spelt{0, 0}, five) == 67,
       "a step no hand wrote plays the root of the chord sounding: C, F and G under I, IV and V");
    ok(through(Follow::Key, lens::Spelt{4, 0}, c) == 60 && through(Follow::Key, lens::Spelt{0, 0}, c, major, 2) == 50,
       "... and the key note on FOLLOWS KEY, wherever KEY has gone");
    ok(lens::notchOf(4, 0, Follow::Key, 0 | major << 4) == 0 && lens::notchOf(4, 0, Follow::Chord, 0 | major << 4) == 0,
       "... on position 0");
    ok(through(Follow::Chord, lens::Spelt{4, lens::kKept}, f) == 64, "a kept note with no chord stays where it is");
    const lens::Spelt bare = lens::atNotch(2, Follow::Key, 0 | major << 4, 0),
                      heard = lens::spell(64, lane(Follow::Key, 0, major, major), root, key, false, nullptr);
    ok((bare.marks & lens::kKept) && (heard.marks & lens::kKept) && through(Follow::Key, heard, c, minor) == 64,
       "a note written while no chord is known is stored kept: it is never taken for a step no hand wrote");
    int rest = 0;
    for (int hs = 0; hs < kScaleCount; ++hs)
        for (int now = 0; now < kScaleCount; ++now)
            for (int over = 0; over < 12; over += 5)
                for (int base = -3; base <= 3; ++base) {
                    const lens::Lane k = lane(Follow::Key, over, hs, now, base),
                                     ch = lane(Follow::Chord, over, hs, now, base);
                    // a note written on position 0
                    const lens::Spelt zero = lens::atNotch(0, Follow::Key, k.home, c.c.tag);
                    rest += lens::plays(9, 0, k, nullptr) !=
                        (hs ? lens::plays(zero.note, zero.marks, k, nullptr) : degreeNote(0, now, base));
                    for (int degree = 0; degree < 7; ++degree) {
                        Now n;
                        deal(n, now, degree, false, -1);
                        rest += lens::plays(9, 0, ch, &n.c) != n.c.root + chordTone(n.iv, n.c.tri, base);
                    }
                }
    ok(rest == 0,
       "the resting position is where a note written on position 0 plays (a lane with no home scale: BASE's degree of the scale now), or that tone of the chord now");
    // A sampler lane: semitones over the sample's own pitch, or over its tonic when it follows.
    ok(lens::pitch(3, 0, lane(Follow::Free, 0, major, major), root, key, true, nullptr) == 3 &&
           lens::pitch(4, c.c.tag, lane(Follow::Chord, 0, major, major), root, key, true, &f.c) == 9,
       "a sampler lane's are semitones");
}

void testSpell() {
    long checked = 0, differ = 0, kept = 0, keptHome = 0, sized = 0, keptSized = 0;
    const Follow lenses[] = {Follow::Free, Follow::InKey, Follow::ToChord, Follow::Key, Follow::Chord};
    for (int hs = 0; hs < kScaleCount; ++hs)
        for (int now = 0; now < kScaleCount; ++now)
            for (int base = -2; base <= 2; ++base)
                for (int d = 0; d < 7; d += 2)
                    for (int kind = -1; kind <= (int)CK_SUS4; kind += kind < 0 ? 1 : 2)
                        for (int bassTone = 0; bassTone < 2; ++bassTone) {
                            Now n;
                            deal(n, now, d, d == 4, kind, kind == CK_FIFTH ? 0 : bassTone);
                            for (Follow f : lenses)
                                for (int p = 40; p < 84; ++p) {
                                    const int root = 57, key = 2 + d;
                                    const lens::Lane l = lane(f, 3, hs, now, base, bassTone != 0);
                                    const lens::Spelt s = lens::spell(p, l, root, key, false, &n.c);
                                    ++checked;
                                    differ += lens::pitch(s.note, s.marks, l, root, key, false, &n.c) != p;
                                    kept += (s.marks & lens::kKept) != 0;
                                    if ((f == Follow::Key || f == Follow::Chord) && scaleSteps(hs) == scaleSteps(now)) {
                                        ++sized;
                                        keptSized += (s.marks & lens::kKept) != 0;
                                    }
                                    if (f == Follow::Free ||
                                        (hs == now && !base && !bassTone && (f == Follow::Key || f == Follow::Chord)))
                                        keptHome += (s.marks & lens::kKept) != 0;
                                }
                        }
    printf("  spelt: %ld notes, %ld of them kept\n", checked, kept);
    ok(differ == 0, "what was heard plays back as it was heard");
    printf("  away from home, in a scale of one size with it: %ld of %ld kept\n", keptSized, sized);
    ok(keptSized * 4 < sized,
       "with BASE turned, or the scale changed for one of its size, three notes in four still follow (the rest are between two that the lens gives)");
    ok(keptHome == 0,
       "OWN NOTES keeps none, and at home neither does a lane that follows (but a bass under a chord with a BASS of its own: its root is not the lane's to play)");
}

// With BASE turned, a chord tone stays one under the other six chords.
void testStays() {
    int tones = 0, left = 0, out = 0;
    for (int sc = kScaleMajor; sc <= kScaleMinor; ++sc)
        for (int base = -3; base <= 3; ++base)
            for (int d = 0; d < 7; ++d)
                for (int p = 48; p < 72; ++p) {
                    Now n;
                    deal(n, sc, d, false, -1, 0);
                    const int root = 60, key = 9;
                    const lens::Lane l = lane(Follow::Chord, 3, sc, sc, base, false);
                    const auto tone = [&](const Now& c, int q) {
                        for (int k = 0; k < kTriad; ++k)
                            if (mod(key + c.c.root + c.c.iv[k] - q, 12) == 0) return true;
                        return false;
                    };
                    const auto inScale = [&](int q) { return lens::pulled(q - key, sc) == q - key; };
                    const lens::Spelt s = lens::spell(p, l, root, key, false, &n.c);
                    if (s.marks & lens::kKept || !inScale(p)) continue;
                    for (int e = 0; e < 7; ++e) {
                        Now o;
                        deal(o, sc, e, false, -1, 0);
                        const int q = lens::pitch(s.note, s.marks, l, root, key, false, &o.c);
                        if (tone(n, p)) {
                            ++tones;
                            left += !tone(o, q);
                        }
                        out += !inScale(q);
                    }
                }
    ok(tones > 1000 && !left, "a chord tone kept under one chord is a chord tone under every other");
    ok(!out, "and a note of the scale stays in the scale");
}

}   // namespace

int main() {
    testTables();
    testItself();
    testPositions();
    testBass();
    testLenses();
    testSpell();
    testStays();
    return done();
}
