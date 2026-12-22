#!/usr/bin/env node
// Generates the harmony tables the firmware shares with tonal.js (https://github.com/tonaljs/tonal, MIT), so the device and the
// web companion name chords the same way. Writes two files, both committed:
//
//   firmware/src/app/TheoryTables.h      tonal's chord dictionary as {pitch-class set, symbol}, for app/Theory.h
//   tests/core/fixtures/theory_tonal.h   what tonal says about our scales and their diatonic chords, for tests/core/test_theory.cpp
//
// Run (tonal is not a repo dependency; CI checks the committed output, it never fetches):
//   npm install --prefix /tmp/tonal tonal@6.20.0 && node tools/gen_theory.mjs /tmp/tonal/node_modules/tonal
import { createRequire } from "node:module";
import { readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const TONAL_VERSION = "6.20.0";
const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const dir = process.argv[2];
if (!dir) { console.error("usage: node tools/gen_theory.mjs <path to the tonal package>"); process.exit(2); }
const pkg = JSON.parse(readFileSync(join(dir, "package.json"), "utf8"));
if (pkg.version !== TONAL_VERSION) { console.error(`tonal ${pkg.version}, want ${TONAL_VERSION} (bump TONAL_VERSION on purpose)`); process.exit(2); }
const t = createRequire(join(resolve(dir), "package.json"))(resolve(dir));

const fail = (m) => { console.error("gen_theory: " + m); process.exit(1); };
const pcsOf = (chroma) => [...chroma].reduce((m, c, i) => (c === "1" ? m | (1 << i) : m), 0);   // tonal's chroma string: char i = semitone i
const sym = (alias) => (alias === "M" ? "" : alias);   // tonal writes a major triad as "C" in names and roman numerals (Mode.triads, Progression)

// ---- the chord dictionary: one row per pitch-class set; where tonal has two types with one set, tonal's detect picks the name
const byPcs = new Map();
for (const c of t.ChordType.all()) {
    const k = pcsOf(c.chroma);
    if (!byPcs.has(k)) byPcs.set(k, []);
    byPcs.get(k).push(c);
}
const rows = [];
for (const [pcs, types] of [...byPcs].sort((a, b) => a[0] - b[0])) {
    let pick = types[0];
    if (types.length > 1) {
        const notes = [];
        for (let i = 0; i < 12; ++i) if (pcs & (1 << i)) notes.push(t.Note.pitchClass(t.Note.fromMidiSharps(60 + i)));
        const name = t.Chord.detect(notes).find((n) => !n.includes("/"));
        const s = name && t.Chord.get(name).aliases[0];
        pick = types.find((c) => c.aliases[0] === s) || fail(`no detect pick for ${types.map((c) => c.aliases[0])}`);
    }
    rows.push({ pcs, symbol: sym(pick.aliases[0]) });
}

// ---- our scales (app/Theory.h kScales, by display name) and tonal's name for each
const SCALES = [
    ["MAJOR", "major"], ["MINOR", "minor"], ["DORIAN", "dorian"], ["PHRYGIAN", "phrygian"], ["LYDIAN", "lydian"],
    ["MIXOLYD", "mixolydian"], ["LOCRIAN", "locrian"], ["HARM MIN", "harmonic minor"], ["MEL MIN", "melodic minor"],
    ["MAJ PENT", "major pentatonic"], ["MIN PENT", "minor pentatonic"], ["BLUES", "blues"],
];
const MODES = { MAJOR: "ionian", MINOR: "aeolian", DORIAN: "dorian", PHRYGIAN: "phrygian", LYDIAN: "lydian", MIXOLYD: "mixolydian", LOCRIAN: "locrian" };
const STACKS = [3, 4, 5];   // triad, seventh, ninth: notes in a stack of thirds

const scales = [], chords = [], extra = new Map();
for (const [ours, theirs] of SCALES) {
    const st = t.ScaleType.get(theirs);
    if (st.empty) fail(`tonal has no scale "${theirs}"`);
    const semis = st.intervals.map((i) => t.Interval.semitones(i));
    scales.push({ ours, theirs, semis });
    if (semis.length !== 7) continue;   // diatonic chords are stacked thirds of a seven-note scale
    const notes = t.Scale.get("C " + theirs).notes;
    for (let d = 0; d < 7; ++d) {
        for (const n of STACKS) {
            const stack = [];
            for (let k = 0; k < n; ++k) stack.push(notes[(d + 2 * k) % 7]);
            const name = t.Chord.detect(stack).find((x) => !x.includes("/") && t.Note.pitchClass(t.Chord.get(x).tonic) === notes[d]);
            // a stack the dictionary lacks (a minor ii or v with a flat ninth) takes the name detect builds, and becomes a row
            const ch = name && t.Chord.get(name);
            const symbol = ch ? sym(ch.aliases[0] ?? ch.symbol.slice(ch.tonic.length)) : null;   // null: tonal has no name for it
            if (ch && !ch.aliases.length) extra.set(pcsOf(ch.chroma), symbol);
            // tonal counts numerals from the major scale (a minor key's III is bIII), so only the major scale's agree with ours
            const roman = ch && ours === "MAJOR" ? t.Progression.toRomanNumerals("C", [notes[d] + symbol])[0] : "";
            chords.push({ ours, d, n, symbol, roman });
        }
    }
    // tonal's own mode and key tables must agree with stacking its scale (a check on this generator, not on the firmware)
    const want = MODES[ours] ? [t.Mode.triads(MODES[ours], "C"), t.Mode.seventhChords(MODES[ours], "C")]
        : ours === "HARM MIN" ? [t.Key.minorKey("C").harmonic.triads, t.Key.minorKey("C").harmonic.chords]
        : [t.Key.minorKey("C").melodic.triads, null];   // tonal's melodic-minor sevenths use a sixth on i (Cm6), not a stack
    want.forEach((list, si) => list && list.forEach((c, d) => {
        const got = chords.find((x) => x.ours === ours && x.d === d && x.n === STACKS[si]);
        const exp = sym(t.Chord.get(c).aliases[0]);
        if (got.symbol !== exp) fail(`${ours} degree ${d + 1}, ${STACKS[si]} notes: stacked ${got.symbol}, tonal's table ${exp}`);
    }));
}

for (const [pcs, symbol] of extra) {
    if (rows.some((r) => r.pcs === pcs)) fail(`detect named ${symbol}, but the dictionary already has its set`);
    rows.push({ pcs, symbol });
}
rows.sort((a, b) => a.pcs - b.pcs);

const q = (s) => JSON.stringify(s);
const head = (what) => `// GENERATED by tools/gen_theory.mjs from tonal.js ${TONAL_VERSION} (MIT, Copyright (c) 2015 danigb). Do not edit.\n// ${what}\n`;

writeFileSync(join(root, "firmware/src/app/TheoryTables.h"), head("tonal's chord dictionary, one row per pitch-class set, for app/Theory.h.") + `#ifndef __APP_THEORY_TABLES_H
#define __APP_THEORY_TABLES_H

#include <stdint.h>

namespace app {

// A chord type: its pitch classes above the root (bit i = i semitones; bit 0 always set) and tonal's symbol ("" is major).
struct ChordType {
    uint16_t pcs;
    const char* symbol;
};
// Sorted by pcs.
inline constexpr ChordType kChordTypes[] = {
${rows.map((r) => `    {0x${r.pcs.toString(16).padStart(3, "0")}, ${q(r.symbol)}},`).join("\n")}
};
constexpr int kChordTypeCount = sizeof(kChordTypes) / sizeof(kChordTypes[0]);

}  // namespace app

#endif
`);

writeFileSync(join(root, "tests/core/fixtures/theory_tonal.h"), head("What tonal says about app/Theory.h's scales, for tests/core/test_theory.cpp.") + `#pragma once

struct TonalScale { const char* ours; const char* theirs; int count; int semis[7]; };
static const TonalScale kTonalScales[] = {
${scales.map((s) => `    {${q(s.ours)}, ${q(s.theirs)}, ${s.semis.length}, {${s.semis.join(", ")}}},`).join("\n")}
};

// The chord on each degree (0 = I) of a seven-note scale, stacked in thirds to \`notes\` notes. symbol null: tonal has no name.
struct TonalChord { const char* ours; int degree; int notes; const char* symbol; const char* roman; };
static const TonalChord kTonalChords[] = {
${chords.map((c) => `    {${q(c.ours)}, ${c.d}, ${c.n}, ${c.symbol === null ? "nullptr" : q(c.symbol)}, ${q(c.roman)}},`).join("\n")}
};
`);
console.log(`gen_theory: ${rows.length} chord types, ${scales.length} scales, ${chords.length} diatonic chords`);
