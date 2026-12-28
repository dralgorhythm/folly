// A keyboard that sets the chord (app/ChordKeys.h).
#include <string>

#include "app/ChordKeys.h"
#include "../core/Check.h"

using namespace app;
using Say = ChordKeys::Say;

namespace {
NoteSet notes(std::initializer_list<int> ns) {
    NoteSet s;
    for (int n : ns) s.set(n);
    return s;
}
bool is(const FoundChord& c, int degree, bool borrow = false) { return c.degree == degree && c.borrow == borrow; }
constexpr int kC = 0, kA = 9, kOff = 0, kPent = 11;   // kScales rows

void testSpelling() {
    ok(is(chordOf(notes({60, 64, 67}), kC, kScaleMajor), 0), "C E G in C major: I");
    ok(is(chordOf(notes({64, 67, 72}), kC, kScaleMajor), 0), "its first inversion: I");
    ok(is(chordOf(notes({57, 60, 64, 67}), kC, kScaleMajor), 5), "A C E G: VI, a seventh");
    ok(is(chordOf(notes({60, 64, 67, 69}), kC, kScaleMajor), 0), "C E G A, C below: I with a sixth");
    ok(is(chordOf(notes({55, 59, 62, 65}), kC, kScaleMajor), 4), "G B D F: V, not VII");
    ok(is(chordOf(notes({60, 65, 67}), kC, kScaleMajor), 0), "C F G: I, suspended");
    ok(is(chordOf(notes({60, 67}), kC, kScaleMajor), 0), "C G: I, a fifth");
    ok(is(chordOf(notes({36, 72}), kC, kScaleMajor), 0), "C in two octaves is one finger's chord: I");
    ok(is(chordOf(notes({62}), kC, kScaleMajor), 1), "one finger on D: II");
    ok(is(chordOf(notes({63}), kC, kScaleMajor), 2, true), "one finger on E flat: III of C minor, borrowed");
    ok(!chordOf(notes({61}), kC, kScaleMajor).ok(), "one finger on C sharp: neither scale has it");
    ok(!chordOf(notes({60, 61}), kC, kScaleMajor).ok(), "C and C sharp: no chord");
    ok(!chordOf(NoteSet{}, kC, kScaleMajor).ok(), "nothing held: no chord");
    ok(is(chordOf(notes({57, 60, 64}), kA, kScaleMinor), 0), "A C E in A minor: I");
    ok(is(chordOf(notes({62, 66, 69}), kA, kScaleMinor), 3, true), "D F# A in A minor: IV borrowed (the demo's)");
    ok(is(chordOf(notes({64, 68, 71}), kA, kScaleMinor), 4, true), "E G# B in A minor: V borrowed");
    ok(is(chordOf(notes({64, 67, 71}), kA, kScaleMinor), 4), "E G B: V in key");
    ok(is(chordOf(notes({65, 69, 72}), kC, kOff), 3), "no scale: MAJOR's chords, F A C is IV");
    // an augmented triad's twin has the same notes, and counts as found
    int wrong = 0, sevenths = 0;
    for (int sc = 1; sc < kScaleCount; ++sc) {
        const int n = scaleSteps(sc);
        for (int key = 0; key < 12; ++key)
            for (int d = 0; d < n; ++d) {
                int iv[kMaxChordNotes];
                diatonicChord(sc, d, kMaxChordNotes, iv);
                const int root = 48 + key + degreeNote(0, sc, d);
                for (int count = kTriad; count <= kSeventh; ++count)
                    for (int inv = 0; inv < kTriad; ++inv) {
                        NoteSet s;
                        for (int i = 0; i < count; ++i) s.set(root + iv[i] + (i < inv ? 12 : 0));
                        const FoundChord c = chordOf(s, key, sc);
                        if (n < 7) {
                            wrong += !c.ok() || c.degree >= n;
                            continue;
                        }
                        if (count == kSeventh) {
                            sevenths += inv == 0 && !is(c, d);
                            continue;
                        }
                        int got[kMaxChordNotes];
                        diatonicChord(c.borrow ? parallelScale(sc) : sc, c.ok() ? c.degree : 0, kMaxChordNotes, got);
                        const int at = degreeNote(0, c.borrow ? parallelScale(sc) : sc, c.ok() ? c.degree : 0);
                        uint32_t want = 0, have = 0;
                        for (int i = 0; i < kTriad; ++i) {
                            want |= 1u << mod(root - 48 - key + iv[i], 12);
                            have |= 1u << mod(at + got[i], 12);
                        }
                        wrong += !c.ok() || want != have;
                    }
            }
    }
    ok(wrong == 0, ("every triad, inverted or not, is found: " + std::to_string(wrong) + " wrong").c_str());
    ok(sevenths == 0, ("every seventh with its root below is found: " + std::to_string(sevenths) + " wrong").c_str());
    ok(chordOf(notes({57}), kA, kPent).degree < scaleSteps(kPent), "a pentatonic key has its five");
}

struct Hands {   // as main.cpp runs it: poll, then the queue
    ChordKeys k;
    NoteSet down;
    uint32_t now = 1000;
    bool playing = false;
    int step = -1;
    Say pass(std::initializer_list<int> struck = {}) {
        const Say s = k.poll(down, now, playing, step);
        for (int n : struck) k.strike(n, now);
        now += 5;
        return s;
    }
    void press(int n) { down.set(n); }
    void lift(int n) { down.w[n >> 5] &= ~(1u << (n & 31)); }
    Say wait(int ms) {
        Say s = Say::None;
        for (int t = 0; t < ms; t += 5) {
            const Say g = pass();
            if (g != Say::None) s = g;
        }
        return s;
    }
};

void testStopped() {
    Hands h;
    h.press(60);
    h.pass({60});
    ok(h.wait(200) == Say::None, "stopped, a slow roll: nothing yet");
    h.press(64);
    h.pass({64});
    h.press(67);
    h.pass({67});
    ok(h.wait(200) == Say::None, "nor with the whole chord down");
    h.lift(64);
    ok(h.pass() == Say::Write && is(chordOf(h.k.chord(), kC, kScaleMajor), 0),
       "the first finger to lift writes the whole chord");
    h.lift(60);
    ok(h.wait(100) == Say::None, "and the others write nothing more");
    // legato: G stays down; F of the old chord is not in the new one
    h.press(59);
    h.press(62);
    h.pass({59, 62});
    h.lift(67);
    ok(h.pass() == Say::Write && is(chordOf(h.k.chord(), kC, kScaleMajor), 4),
       "the next chord is what is still held and what is struck: G B D");
    h.down = NoteSet{};
    h.wait(20);
    h.pass({65});   // never seen down
    ok(h.pass() == Say::Write && is(chordOf(h.k.chord(), kC, kScaleMajor), 3),
       "a tap too short to be seen held still counts");
}

void testPlaying() {
    Hands h;
    h.playing = true;
    h.step = 3;
    h.press(60);
    h.pass({60});
    h.press(64);
    h.press(67);
    h.pass({64, 67});
    ok(h.wait(20) == Say::None && h.wait(20) == Say::Play, "playing, a chord is read once its keys have settled");
    ok(h.wait(200) == Say::None, "once");
    h.step = 15;
    ok(h.wait(50) == Say::None, "the bar it was played in asks nothing: its landing waits for the line");
    h.step = 16;
    ok(h.wait(50) == Say::None, "the bar it sounds in");
    h.step = 28;
    ok(h.pass() == Say::Hold && h.wait(50) == Say::None, "still held in the last beat: one more bar, asked once");
    h.lift(60);
    h.lift(64);
    h.wait(10);
    h.step = 44;
    ok(h.pass() == Say::Hold, "one finger is enough to hold it");
    h.lift(67);
    h.step = 60;
    ok(h.wait(50) == Say::None, "let go: the progression goes on");
    h.playing = false;
    ok(h.wait(50) == Say::None, "STOP writes nothing");
    // held over STOP
    h.playing = true;
    h.step = 0;
    h.press(62);
    h.pass({62});
    ok(h.wait(50) == Say::Play, "again");
    h.playing = false;
    h.wait(10);
    h.lift(62);
    ok(h.wait(50) == Say::None, "a chord that has played is not written when it is let go after STOP");
    // the millisecond clock wraps under a chord
    h.playing = true;
    h.now = 0xffffffffu - 10;
    h.press(62);
    h.pass({62});
    ok(h.wait(20) == Say::None && h.wait(20) == Say::Play, "the clock's wrap changes nothing");
}
}   // namespace

int main() {
    testSpelling();
    testStopped();
    testPlaying();
    return done();
}
