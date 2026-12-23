#include "app/StepNote.h"

#include <string.h>

#include "app/LaneNotes.h"

namespace app {

static Follow followOf(const Project& pj, const Ground& g, int lane) { return Harmony::followOf(g.lanes[lane], pj.sounds[lane].role); }

void noteWords(const Project& pj, const Ground& g, int lane, int note, Cell& c) {
    const LaneHead& ln = g.lanes[lane];
    const uint8_t role = pj.sounds[lane].role;
    const bool smp = pj.sounds[lane].engine == core::unit::Sampler, degree = stepDegree(pj, ln, role, note, c.value);
    c.label.add(smp && !degree ? "PITCH" : "NOTE");
    if (!degree) c.value.sgn(note);
    if (smp) { if (!degree) c.value.add(" st"); return; }   // (its pitch is its sample's root, tuned to the key: no note to name)
    const int m = stepPitch(pj, ln, role, note);   // what plays: a high root and +24 run out of notes
    if (m >= 0) noteName(c.dest, m, pj);
}

int stepChordSize(const Project& pj, const Ground& g, int lane, int chord) {
    return chord && followOf(pj, g, lane) == Follow::Chord ? stackNotes(g.prog.stack) : kChords[chord].count;
}

void stepChordName(const Project& pj, const Ground& g, int lane, int note, int chord, Str<16>& out) {
    if (chord && followOf(pj, g, lane) == Follow::Chord) { out.add("CHORD"); return; }
    if (kChords[chord].count < kTriad) { out.add(kChords[chord].name); return; }
    int v[kMaxChordNotes];
    const int n = drawnNotes(pj, g, lane, note, chord, 0, 0, v), root = v[0];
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
    const int n = drawnNotes(pj, g, lane, note, chord, 0, 0, was);
    for (int c = chord + dir; c >= 0 && c < kChordCount; c += dir)
        if (drawnNotes(pj, g, lane, note, c, 0, 0, v) != n || memcmp(v, was, (size_t)n * sizeof v[0])) return c;
    return chord;
}

}  // namespace app
