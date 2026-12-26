#ifndef __APP_LENS_H
#define __APP_LENS_H

#include <stdint.h>

#include "app/Theory.h"

// One stored form for a note (issue 1935). A step holds the pitch as it was written, in semitones over its lane's ROOT, and in its marks the
// chord it was written over. The lane's PITCH is a lens, read as a note starts:
//   OWN NOTES      the pitch, whatever the key and the chords are
//   IN KEY         the nearest note of the scale now (what OWN NOTES did before this: a drum or a line that stays where it is, in key)
//   TO CHORD       the nearest note of the chord sounding now
//   FOLLOWS KEY    it moves with the key, and keeps its degree when the scale changes
//   FOLLOWS CHORD  the same job in the chord sounding now: under the chord it was written over, itself
// Nothing here writes a step, so a lens can always be turned back. A note marked kept is moved by no lens but the key's own shift.
//
// Pure integer maths on small constant tables: the sequencer calls it in the audio interrupt, the pages call the same functions to draw.
// Positions (a scale degree, a chord tone: what a knob, a Starter's table, a World's hit and a Phrase count in) are turned into the stored form
// by atNotch and read back by notchOf, so everything that counts in positions still does.
namespace app::lens {

// ---- a step's marks (StepCore's flags above the on bit, app/Model.h stepMarks), as they are stored
// bits 1..3 the degree + 1 of the chord it was written over, bit 4 that chord was borrowed, bits 5..6 its shape, bit 7 kept: no lens moves it
// but the key's own shift. No chord and not kept means one thing: no hand wrote the step (a rhythm may hit it all the same). On a lane that
// follows, every reader here gives it the lane's resting position (rests) and never asks its note byte; on a lane that counts in semitones the
// resting position is ROOT, which is the 0 such a step holds. So a note written while no chord is known is stored kept (spell, atNotch), and
// nothing has to give a rhythm's steps a note when the rhythm is made, grows or is loaded.
constexpr uint8_t kKept = 0x80, kTagBits = 0x7e;
enum Shape : uint8_t { Thirds, Sus2, Sus4, Fifth };
constexpr uint8_t tagOf(int degree, bool borrow, int shape) { return (uint8_t)((((degree + 1) & 7) | (borrow ? 8 : 0) | (shape & 3) << 4) << 1); }
constexpr uint8_t shapeOf(int kind) {   // `kind`: a ChordKind, or -1 for the Ground's stack of thirds
    return kind == CK_SUS2 ? Sus2 : kind == CK_SUS4 ? Sus4 : kind == CK_FIFTH ? Fifth : Thirds;
}
constexpr bool tagged(uint8_t marks) { return (marks & 0x0e) != 0; }
constexpr bool written(uint8_t marks) { return (marks & (0x0e | kKept)) != 0; }   // a hand wrote it: it has a chord, or it is kept

// ---- a lane's home (LaneHead::home): where its ROOT sat over the key note when its notes were written (bits 0..3; a sampler: 0), and the scale
// they were written in (bits 4..7). With it a note is `over + note` semitones above the lane's tonic, whatever ROOT and KEY are now.
constexpr int kHomeScaleAt = 4;   // count-ok: the bit a home's scale starts at
constexpr uint8_t kHomeOverMask = (1u << kHomeScaleAt) - 1u;
constexpr uint8_t homeOf(int root, int key, int scale, bool sampler) { return (uint8_t)((sampler ? 0 : (((root - key) % 12) + 12) % 12) | scale << kHomeScaleAt); }
constexpr int homeOver(uint8_t home) { return home & kHomeOverMask; }
constexpr int homeScale(uint8_t home) { return (home >> kHomeScaleAt) < kScaleCount ? home >> kHomeScaleAt : 0; }
constexpr bool homeFits(uint8_t home) { return homeOver(home) < 12 && (home >> kHomeScaleAt) < kScaleCount; }   // (sanitize: a home that does not is none)
static_assert(kScaleCount <= 1 << (8 - kHomeScaleAt), "a scale fits a home's four bits. A seventeenth scale: the home's scale takes a byte of its own, added at the end of the lane's record (app/LaneBytes.h), and homeScale reads that");

// ---- each scale's tables, worked out by the compiler: from a pitch class above the key note, to the nearest note of the scale (the lower on a
// tie: scaleNote), up to the next one, and the degree at or below it.
constexpr int kPitchClasses = 12;   // the semitones of an octave
struct ScaleTab {
    int8_t pull[kPitchClasses];
    uint8_t up[kPitchClasses];
    uint8_t at[kPitchClasses];
};
struct ScaleTabs { ScaleTab s[kScaleCount]; };
constexpr ScaleTabs scaleTabs() {
    ScaleTabs t{};
    for (int sc = 0; sc < kScaleCount; ++sc) {
        const Scale& s = kScales[sc];
        for (int pc = 0; pc < kPitchClasses; ++pc) {
            if (!s.count) { t.s[sc].pull[pc] = 0; t.s[sc].up[pc] = 1; t.s[sc].at[pc] = (uint8_t)pc; continue; }   // OFF: every semitone is a degree
            int best = 99, up = 12, at = 0;
            for (int i = 0; i < s.count; ++i) {
                const int x = s.deg[i];
                for (int o = -kPitchClasses; o <= kPitchClasses; o += kPitchClasses) {
                    const int d = x - pc + o, a = d < 0 ? -d : d, b = best < 0 ? -best : best;
                    if (a < b || (a == b && d < best)) best = d;
                    if (d > 0 && d < up) up = d;
                }
                if (x <= pc) at = i;
            }
            t.s[sc].pull[pc] = (int8_t)best;
            t.s[sc].up[pc] = (uint8_t)up;
            t.s[sc].at[pc] = (uint8_t)at;
        }
    }
    return t;
}
inline constexpr ScaleTabs kTabs = scaleTabs();
inline const ScaleTab& tab(int scale) { return kTabs.s[scale > 0 && scale < kScaleCount ? scale : 0]; }

inline int pulled(int q, int scale) { return q + tab(scale).pull[(unsigned)(q + 1200) % 12u]; }

// The degree at or below `y` (semitones above the tonic) in `scale`, and how far above it y is
inline int degreeOf(int y, int scale, int& above) {
    const int n = scaleSteps(scale), oct = floorDiv(y, 12), pc = y - 12 * oct;
    if (n == 12) { above = 0; return y; }
    const int i = tab(scale).at[pc];
    above = pc - kScales[scale].deg[i];
    return oct * n + i;
}

// FOLLOWS KEY: y, written in scale `hs`, as scale `now` has it, `base` degrees up. Scales of one size: the note keeps its degree (a major third
// becomes the minor's) and what it had above it. Else the nearest note of the scale now.
inline int inKey(int y, int hs, int now, int base) {
    if (hs == now && !base) return y;
    int above;
    const int d = degreeOf(y, hs, above) + base;
    if (scaleSteps(hs) == scaleSteps(now)) return degreeNote(0, now, d) + above;
    return pulled(degreeNote(0, hs, d) + above, now);
}
// The chord sounding now, as the lens reads it (Harmony's HeardChord, or a page's): semitones above the key note
struct Chord {
    int root, bass;
    const int* iv;
    int tri;        // the tones a single note counts round
    uint8_t tag;    // tagOf: what a note written over it is marked with
    int all = 0;    // the notes it sounds with (its own kind's, or the Ground's STACK: a seventh, a ninth), which TO CHORD fits to. 0: tri
};

// The chord a mark names, in the scale its lane was written in: its root above the key note and the tones a note counts round
struct Source {
    int root, tri;
    int iv[kTriad];
};
// Each scale's seven triads, worked out by the compiler (chordRoot's and diatonicChord's: SCALE OFF has MAJOR's): a note away from home asks
// for its chord at every step, and the sums cost more than the rest of its reading (seq.step.fill.chord).
constexpr int kDegrees = 7;   // I..VII (lim::kChordDegree)
struct TriadTab { int8_t root[kDegrees], iv[kDegrees][kTriad]; };
struct TriadTabs { TriadTab s[kScaleCount]; };
constexpr TriadTabs triadTabs() {
    TriadTabs t{};
    for (int sc = 0; sc < kScaleCount; ++sc) {
        const Scale& s = kScales[sc].count ? kScales[sc] : kScales[kScaleMajor];
        const auto note = [&s](int d) { return s.deg[d % s.count] + kPitchClasses * (d / s.count); };
        for (int d = 0; d < kDegrees; ++d) {
            t.s[sc].root[d] = (int8_t)note(d);
            for (int k = 0; k < kTriad; ++k) t.s[sc].iv[d][k] = (int8_t)(note(d + 2 * k) - note(d));
        }
    }
    return t;
}
inline constexpr TriadTabs kTriads = triadTabs();

inline Source source(uint8_t marks, int hs) {
    const int t = marks >> 1, degree = (t & 7) ? (t & 7) - 1 : 0, shape = t >> 4 & 3;
    const int sc = (t & 8) ? parallelScale(hs) : hs;
    const TriadTab& tt = kTriads.s[sc > 0 && sc < kScaleCount ? sc : 0];
    Source s;
    s.root = tt.root[degree];
    for (int k = 0; k < kTriad; ++k) s.iv[k] = tt.iv[degree][k];
    s.tri = kTriad;
    if (shape == Sus2) { s.iv[1] = 2; s.iv[2] = 7; }
    if (shape == Sus4) { s.iv[1] = 5; s.iv[2] = 7; }
    if (shape == Fifth) { s.iv[1] = 7; s.tri = 2; }
    return s;
}

// What a note is to a chord: its tone `k`, counted through the octaves of a chord of `tri` tones, `steps` of the scale above that, `above`
// semitones above those
// (jobOf and plays are always inlined: every file that reads a note makes its own copy of these functions and the link keeps one, so left to
// the compiler the step player may get a copy that calls where its own would not, and the image comes out 700 B larger: seq.step.fill.chord.)
struct Job { int k, tri, steps, above; };
__attribute__((always_inline)) inline Job jobOf(int y, int root, const int* iv, int tri, int scale) {
    const int x = y - root, oct = floorDiv(x, 12), in = x - 12 * oct;
    int k = 0;
    for (int i = 1; i < tri; ++i) if (iv[i] <= in && iv[i] > iv[k]) k = i;
    int at = iv[k], steps = 0;
    const ScaleTab& t = tab(scale);
    for (int up; at + (up = t.up[(unsigned)(root + at + 1200) % 12u]) <= in; ++steps) at += up;
    return {k + tri * oct, tri, steps, in - at};
}
// ... and the note with that job in the chord on `root`, `base` chord tones up. Between a chord of three tones and a bare fifth the fifth stays
// the fifth, and a third has the fifth to go to.
inline int doJob(const Job& j, int base, int root, int bass, const int* iv, int tri, int scale, bool bassLane) {
    int k = j.k;
    if (j.tri != tri) {
        const int oct = floorDiv(k, j.tri), tone = (k - oct * j.tri) * (j.tri == 2 ? 2 : 1);   // 0 the root, 1 the third, 2 the fifth
        k = oct * tri + (tri == 2 ? (tone + 1) / 2 : tone);
    }
    k += base;
    int q = bassLane && bass != root && !j.steps && !j.above && mod(k, tri) == 0 ? bass + 12 * floorDiv(k, tri) : root + chordTone(iv, tri, k);   // (a bass plays the chord's BASS note where it would play the root)
    const ScaleTab& t = tab(scale);
    for (int s = j.steps; s > 0; --s) q += t.up[(unsigned)(q + 1200) % 12u];
    return q + j.above;
}

// FOLLOWS CHORD: y, written in scale `hs` over the chord its marks name, under chord `c` in scale `now`, `base` chord tones up. Under the chord
// it was written over, at home, it is itself: the sums below give that too, and this is the short way.
inline int withChord(int y, uint8_t marks, int hs, int now, int base, const Chord& c, bool bassLane) {
    if ((marks & kTagBits) == c.tag && hs == now && !base && !(bassLane && c.bass != c.root)) return y;
    const Source s = source(marks, hs);
    return doJob(jobOf(y, s.root, s.iv, s.tri, hs), base, c.root, c.bass, c.iv, c.tri, now, bassLane);
}

// TO CHORD: the nearest note of chord `c` to q (the lower on a tie), of every note the chord sounds with: a tune on its seventh stays there.
// (FOLLOWS CHORD counts round `tri` alone.) The ninth is the one a chord lane plays (Theory.h easeNinth).
inline int toChord(int q, const Chord& c) {
    int best = 99;
    for (int k = 0, n = c.all > c.tri ? c.all : c.tri; k < n; ++k) {
        int d = mod(c.root + (k == kNinth - 1 ? easedNinth(c.iv) : c.iv[k]) - q, 12);
        if (d > 6) d -= 12;
        const int a = d < 0 ? -d : d, b = best < 0 ? -best : best;
        if (a < b || (a == b && d < best)) best = d;
    }
    return q + best;
}

// A lane's lens: its PITCH (Theory.h Follow, AUTO resolved), where its notes were written, and what moves them now
struct Lane {
    Follow lens;
    uint8_t home;      // LaneHead::home
    int8_t base;       // LaneHead::base: degrees (a chord lens: chord tones) every note is moved by
    uint8_t scale;     // the project's, now
    bool bass;         // its sound's role is the bass
};

// The lane's resting position, which a step no hand wrote plays: where a note written on position 0 plays. On FOLLOWS KEY that is BASE's degree
// read as the lane's written notes are (inKey from its home scale), so a rhythm's untouched hit and a step a hand turned on beside it stay one
// note when SCALE goes to a scale of another size; a lane with no home scale (it holds no note yet, or its notes were written with SCALE OFF,
// where the two can still part) counts BASE in the scale now. On FOLLOWS CHORD: that tone of the chord now (a bass: its BASS note).
// (Written out, not doJob with an empty job, and never inlined: either way the compiler takes plays or doJob out of line, and every
// chord-following note pays the calls: seq.step.fill.chord.)
__attribute__((noinline)) inline int rests(const Lane& l, const Chord* c) {
    if (l.lens == Follow::Key) {
        const int hs = homeScale(l.home);
        return hs ? inKey(0, hs, l.scale, l.base) : degreeNote(0, l.scale, l.base);
    }
    if (!c) return 0;
    return l.bass && c->bass != c->root && mod(l.base, c->tri) == 0 ? c->bass + 12 * floorDiv(l.base, c->tri) : c->root + chordTone(c->iv, c->tri, l.base);   // count-ok: an octave
}

// What a stored note plays on a lane that follows (FOLLOWS KEY, FOLLOWS CHORD), in semitones above the lane's tonic now (laneTonic of its ROOT
// and the KEY; a sampler lane: its own). `c` may be null on FOLLOWS KEY.
__attribute__((always_inline)) inline int plays(int note, uint8_t marks, const Lane& l, const Chord* c) {
    const int y = note + homeOver(l.home), hs = homeScale(l.home);
    if (marks & kKept) return y;
    if (!tagged(marks)) return rests(l, c);
    if (l.lens == Follow::Key) return inKey(y, hs, l.scale, l.base);
    return c ? withChord(y, marks, hs, l.scale, l.base, *c, l.bass) : y;
}

// A note as it is stored
struct Spelt {
    int8_t note;
    uint8_t marks;   // the tag and kept (never the on bit)
};

// The pitch a stored note plays through any lens: a MIDI note. A sampler lane: semitones over the sample's own pitch, and over its tonic when it
// follows (a sampler lane is never IN KEY or TO CHORD: app/Spelling.h lensOf). `c` may be null where no chord is read.
inline int pitch(int note, uint8_t marks, const Lane& l, int root, int key, bool sampler, const Chord* c) {
    switch (l.lens) {
        case Follow::Key:
        case Follow::Chord: return (sampler ? 0 : laneTonic(root, key)) + plays(note, marks, l, c);
        case Follow::InKey: return marks & kKept ? root + note : key + pulled(root + note - key, l.scale);
        case Follow::ToChord: return (marks & kKept) || !c ? root + note : key + toChord(root + note - key, *c);
        default: return (sampler ? 0 : root) + note;
    }
}

// ... on a synth lane, in one copy: for whoever is not the step player (a page, a hand's note, spell). A sampler's note is this one less its root,
// or less its tonic where it follows (the same sum, said once by the caller).
__attribute__((noinline)) inline int pitchOf(Spelt sp, const Lane& l, int root, int key, const Chord* c) { return pitch(sp.note, sp.marks, l, root, key, false, c); }

// A chord step on a lane that follows the key: its root goes where its single note goes (plays' `q`: with the scale changed for one of another
// size, to the nearest note), and the chord is stacked in the scale now on the degree at or below that, `above` semitones up with it.
struct Stacked { int degree, above; };
inline Stacked stackedOn(int q, int scale) {
    Stacked s{};
    s.degree = degreeOf(q, scale, s.above);
    return s;
}

constexpr int8_t held8(int v) { return (int8_t)(v < -128 ? -128 : v > 127 ? 127 : v); }

// The stored form of what was heard: pitch `p` (as pitch() gives one), over chord `c` (null: none is known). Played back through the same lens
// it is p again. Away from home, or by BASE or a bass note, the stored number is not the pitch: the same lens, with now and then changed about, gives
// the note that has p's job there. Where no note of the lane's can be p (a note outside the scale on IN KEY, a scale since changed, a note between
// two the lens would part), or no chord is known to mark it with, it is stored kept.
__attribute__((noinline)) inline Spelt spell(int p, const Lane& l, int root, int key, bool sampler, const Chord* c) {
    const uint8_t tag = c ? c->tag : 0;
    const bool follows = l.lens == Follow::Key || l.lens == Follow::Chord;
    const int tonic = follows ? laneTonic(root, key) : root, over = follows ? homeOver(l.home) : 0, hs = homeScale(l.home);
    if (sampler) p += tonic;   // (as a synth lane's, from here)
    const int own = p - tonic - over;
    int note = own;
    for (int i = 0; tag && i < 2 && note == held8(note); ++i) {
        if (pitchOf({(int8_t)note, tag}, l, root, key, c) == p) return {(int8_t)note, tag};
        if (!follows) break;
        if (l.lens == Follow::Key) { note = inKey(p - tonic, l.scale, hs, -l.base) - over; continue; }
        const Source s = source(tag, hs);
        note = withChord(p - tonic, tag, l.scale, hs, -l.base, {s.root, s.root, s.iv, s.tri, tag}, false) - over;
    }
    return {held8(own), (uint8_t)(tag | kKept)};
}

// ---- positions. `grid`: what the lane counts in (Follow::Free semitones over ROOT, Key degrees of its scale, Chord tones of the note's chord).
// BASE is the lens's: a position never holds it. A step no hand wrote is on the resting position, 0.
inline int notchOf(int note, uint8_t marks, Follow grid, uint8_t home) {
    if (grid == Follow::Free) return note;
    if (!written(marks)) return 0;
    const int y = note + homeOver(home), hs = homeScale(home);
    int above;
    if (grid == Follow::Key) return degreeOf(y, hs, above);
    const Source s = source(marks, hs);
    return jobOf(y, s.root, s.iv, s.tri, hs).k;
}
// ... and the stored form of position `notch`, written over the chord `tag` names (none: kept, as spell has it)
inline Spelt atNotch(int notch, Follow grid, uint8_t home, uint8_t tag) {
    const int over = homeOver(home), hs = homeScale(home);
    tag &= kTagBits;
    if (!tagged(tag)) tag |= kKept;
    if (grid == Follow::Free) return {held8(notch), tag};
    if (grid == Follow::Key) return {held8(degreeNote(0, hs, notch) - over), tag};
    const Source s = source(tag, hs);
    return {held8(s.root + chordTone(s.iv, s.tri, notch) - over), tag};
}

}  // namespace app::lens

#endif
