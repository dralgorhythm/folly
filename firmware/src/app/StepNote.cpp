#include "app/StepNote.h"

#include <string.h>

#include "app/LaneNotes.h"

namespace app {

static Follow followOf(const Project& pj, const Ground& g, int lane) { return Harmony::followOf(g.lanes[lane], pj.sounds[lane].role); }

int stepPitch(const Project& pj, const Ground& g, int lane, const LaneNote& n) {
    const lens::Lane l = lensFor(pj, g, lane, n);
    if (l.lens == Follow::Chord || (l.lens == Follow::ToChord && !(n.sp.marks & lens::kKept))) return -1;
    return clampi(lensPitch(l, n.sp, g.lanes[lane].root, pj.key, nullptr), 0, 127);
}

void noteWords(const Project& pj, const Ground& g, int lane, int note, Cell& c) {
    const LaneNote n = knobNote(pj, g, lane, note);
    const bool smp = pj.sounds[lane].engine == core::unit::Sampler, degree = stepDegree(pj, g, lane, n, c.value);
    c.label.add(smp && !degree ? "PITCH" : "NOTE");
    if (!degree) c.value.sgn(note);
    if (smp) { if (!degree) c.value.add(" st"); return; }   // (its pitch is its sample's root, tuned to the key: no note to name)
    const int m = stepPitch(pj, g, lane, n);   // what plays: a high root and +24 run out of notes
    if (m >= 0) noteName(c.dest, m, pj);
}

void stepChordName(const Project& pj, const Ground& g, int lane, int note, int chord, Str<16>& out) {
    if (chord && followOf(pj, g, lane) == Follow::Chord) { out.add("CHORD"); return; }
    if (kChords[chord].count < kTriad) { out.add(kChords[chord].name); return; }
    int v[kMaxChordNotes];
    const int n = drawnNotes(pj, g, lane, knobNote(pj, g, lane, note), chord, 0, 0, v), root = v[0];
    for (int k = 0; k < n; ++k) v[k] -= root;
    const int type = chordType(v, n);
    for (const Chord& c : kChords) {   // (the knob's own word where there is one)
        int iv[kMaxChordNotes];
        for (int k = 0; k < c.count; ++k) iv[k] = c.iv[k];
        if (c.count == n && chordType(iv, n) == type && type >= 0) { out.add(c.name); return; }
    }
    if (type >= 0) out.add(kChordTypes[type].symbol); else out.num(n).add(" NOTES");
}

int nextStepChord(const Project& pj, const Ground& g, int lane, int note, int chord, int dir) {
    if (followOf(pj, g, lane) == Follow::Chord) return dir > 0 ? (chord ? chord : 1) : 0;   // (it is the Ground's chord, or one note of it)
    int was[kMaxChordNotes], v[kMaxChordNotes];
    const LaneNote at = knobNote(pj, g, lane, note);
    const int n = drawnNotes(pj, g, lane, at, chord, 0, 0, was);
    for (int c = chord + dir; c >= 0 && c < kChordCount; c += dir)
        if (drawnNotes(pj, g, lane, at, c, 0, 0, v) != n || memcmp(v, was, (size_t)n * sizeof v[0])) return c;
    return chord;
}

}  // namespace app
