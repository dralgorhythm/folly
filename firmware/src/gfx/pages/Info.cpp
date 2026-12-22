#include "app/KeyMap.h"
#include "app/MidiMap.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// INFO's lanes as a patch bay: each lane's plug (its number, colour and what it plays) cabled to its MIDI channel's socket. A channel one lane
// has sits on that lane's row; a shared one sits between its lanes, so the cables that meet there say "shared". On each cable, by the plug,
// the note it listens for ("all": every note); a cable whose note another lane on its channel also has is red (MIDI in reaches the first).
static void drawMidi(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    const int y0 = 197, rowH = 25, plugX = 352, sockX = 690;
    cv.text(F::kDisplay600_16, 28, 172, "LANE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 120, 172, "PLAYS", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 384, 172, "NOTE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, sockX - 8, 172, "MIDI IN", kDim, Align::Left, kLs04);
    auto rowY = [&](int i) { return y0 + i * rowH + rowH / 2; };
    auto sockY = [&](int ch) {   // the mean of its lanes' rows
        int s = 0, n = 0;
        for (int k = 0; k < kLanes; ++k) if (pj.sounds[k].midiCh == ch) { s += rowY(k); ++n; }
        return n ? s / n : 0;
    };
    const int selLane = ui.infoRow() > 0 ? ui.midiLane() : -1;
    // the cables, under everything: a sag of dots from the plug to the socket
    for (int i = 0; i < kLanes; ++i) {
        const Sound& m = pj.sounds[i];
        if (!m.midiCh) continue;
        int same = -1;
        if (lanesOnChannel(pj, m.midiCh) > 1)
            for (int k = 0; k < kLanes && same < 0; ++k) if (k != i && pj.sounds[k].midiCh == m.midiCh && pj.sounds[k].midiNote == m.midiNote) same = k;
        const uint32_t c = same >= 0 ? kWarn : kPartHex[i];
        Text note;   // the cable leaves from after its note's label
        if (lanesOnChannel(pj, m.midiCh) > 1 || samplerOf(pj, i)) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote); }
        else note.add("all");
        const int ya = rowY(i), yb = sockY(m.midiCh), xa = plugX + 34 + Canvas::measure(i == selLane ? F::kMono600_18 : F::kMono400_16, note.c_str()), xb = sockX - 14;
        const int sag = 10 + (ya > yb ? ya - yb : yb - ya) / 6;
        constexpr int kDots = 28;
        for (int t = 1; t < kDots; ++t) {   // a quadratic: the control point below the middle
            const int u = kDots - t;
            const int x = (u * u * xa + 2 * u * t * ((xa + xb) / 2) + t * t * xb) / (kDots * kDots);
            const int y = (u * u * ya + 2 * u * t * ((ya > yb ? ya : yb) + sag) + t * t * yb) / (kDots * kDots);
            cv.fill(x - 2, y - 2, 4, 4, c, i == selLane ? 255 : 170);
        }
        cv.fill(plugX + 12, ya - 1, 8, 3, c, i == selLane ? 255 : 170);   // the lead from the plug to its label
    }
    for (int i = 0; i < kLanes; ++i) {
        const Sound& m = pj.sounds[i];
        const int y = y0 + i * rowH, cy = rowY(i);
        const bool sel = i == selLane, smp = samplerOf(pj, i);
        if (sel) cv.fill(0, y, plugX - 8, rowH - 1, acc, 255, 3);
        const uint32_t fg = sel ? kDark : kInk;
        const int ty = y + (rowH - 1 - 20) / 2;
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, 46, ty, no.c_str(), fg, Align::Right);
        cv.fill(60, y + 3, 30, rowH - 7, kPartHex[i], 255, 3);
        Text what;
        if (smp) what.add(lib.count ? lib.items[clampi(sampleOf(pj, i), 0, lib.count - 1)].name : "?");
        else { what.add("synth, root "); noteName(what, ui.pattern().lanes[i].root); }
        cv.text(F::kMono400_16, 120, ty, what.c_str(), fg, Align::Left, 0, 220);
        // the plug
        cv.fill(plugX - 6, cy - 6, 18, 12, kCardInk, 255, 3);
        cv.fill(plugX - 4, cy - 4, 14, 8, m.midiCh ? kPartHex[i] : kOffText, 255, 2);
        if (!m.midiCh) { cv.text(F::kMono400_16, plugX + 24, ty, "OFF", kDim); continue; }
        Text note;
        if (lanesOnChannel(pj, m.midiCh) > 1 || smp) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote); }
        else note.add("all");
        cv.text(sel ? F::kMono600_18 : F::kMono400_16, plugX + 24, ty, note.c_str(), sel ? kInk : kCellText);
    }
    // the sockets: one per channel in use, its number, and what it does
    for (int ch = 1; ch <= lim::kMidiCh.hi; ++ch) {
        const int n = lanesOnChannel(pj, ch);
        if (!n) continue;
        const int y = sockY(ch);
        bool smp = false, mine = false;
        for (int k = 0; k < kLanes; ++k) if (pj.sounds[k].midiCh == ch) { smp |= samplerOf(pj, k); mine |= k == selLane; }
        art::disc(cv, sockX, y, 12, kCardInk);
        art::disc(cv, sockX, y, 6, mine ? kInk : 0x6b5a46);
        art::disc(cv, sockX, y, 2, kCardInk);
        Text t;
        t.add("CH ").num(ch);
        const int w = cv.text(mine ? F::kMono600_18 : F::kMono400_16, sockX + 20, y - 11, t.c_str(), mine ? kInk : kCellText);
        Text h;
        if (n > 1) h.num(n).add(" lanes");
        else h.add(smp ? "transposes" : "every note");
        cv.text(F::kMono400_16, sockX + 30 + w, y - 10, h.c_str(), kDim);
    }
}

// A chord of `scale` on `degree`, as HARMONY names it: its numeral ("IIm7") and its name in the key ("Dm7"). STACK sets how many thirds.
static void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name) {
    int iv[kMaxChordNotes];
    const int n = diatonicChord(scale, degree, kTriad + stack, iv), type = chordType(iv, n);
    romanName(roman, degree, type);
    chordName(name, degreeNote(pj.key, scale, degree), type);
}

// HARMONY (H04a, design 14.5): INFO's face one. The scale's seven chords in a row, the one sounding lit and the one dealt for the next bar line
// outlined; under them the Ground's progression, a box per slot: the slot cursor outlined, a BORROW slot tinted, the slot sounding filled.
static void drawHarmony(Canvas& cv, const Ui& ui, uint32_t acc) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1;
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing;
    const int len = clampi(pg.length, 1, cap::kChordSlots), cur = ui.harmonySlot();
    Text t;
    t.add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name);
    t.add(GLYPH_DOT).num(len).add(len == 1 ? " CHORD" : " CHORDS");
    if (pg.advance == ADV_WORLD) t.add(GLYPH_DOT "A WORLD MOVES THEM");
    else t.add(GLYPH_DOT "EVERY ").num(pg.rate).add(pg.rate == 1 ? " BAR" : " BARS");
    cv.text(F::kDisplay600_16, 32, 102, "CHORDS", kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, t.c_str(), kInk);
    // the scale's seven chords
    const int tw = 120, tg = 8, ty = 136, th = 92;
    for (int d = 0; d < kDegrees; ++d) {
        Str<12> roman, name;
        chordLabels(pj, pj.scale, d, pg.stack, roman, name);
        const int x = 32 + d * (tw + tg);
        const bool lit = live && !(tp.chordFlags & kChordBorrow) && tp.chordDegree == d;
        const bool next = live && !(tp.queuedFlags & kChordBorrow) && tp.queuedDegree == d && tp.queuedSlot != tp.chordSlot;
        cv.fill(x, ty, tw, th, lit ? acc : 0x1b1713, 255, 6);
        if (next) cv.stroke(x, ty, tw, th, 2, acc, false, 255, 6);
        cv.text(F::kDisplay700_22, x + tw / 2, ty + 18, roman.c_str(), lit ? kDark : kInk, Align::Center);
        cv.text(F::kMono400_16, x + tw / 2, ty + 56, name.c_str(), lit ? kDark : kDim, Align::Center);
    }
    // the progression's slots
    const int sw = 104, sg = 8, sy = 276, sh = 76;
    cv.text(F::kDisplay600_16, 32, sy - 26, "PROGRESSION", kDim, Align::Left, kLs04);
    for (int i = 0; i < len; ++i) {
        const ChordSlot& sl = pg.slots[i];
        const bool borrow = sl.flags & kSlotBorrow, on = live && tp.chordSlot == i;
        Str<12> roman, name;
        chordLabels(pj, borrow ? parallelScale(pj.scale) : pj.scale, sl.degree, pg.stack, roman, name);
        const int x = 32 + i * (sw + sg);
        cv.fill(x, sy, sw, sh, on ? acc : borrow ? 0x2a1f10 : 0x1b1713, 255, 6);
        if (i == cur) cv.stroke(x, sy, sw, sh, 2, on ? kInk : acc, false, 255, 6);
        cv.text(F::kDisplay700_22, x + sw / 2, sy + 12, roman.c_str(), on ? kDark : borrow ? kAmber : kInk, Align::Center);
        cv.text(F::kMono400_16, x + sw / 2, sy + 46, borrow ? "BORROW" : name.c_str(), on ? kDark : kDim, Align::Center);
    }
    t.clear();
    t.add(GLYPH_SHIFT " + ").add(app::keymap::capOf(Key::Left)).ch(' ').add(app::keymap::capOf(Key::Right)).add(" picks a slot" GLYPH_DOT);
    t.add(app::keymap::capOf(Key::Up)).ch(' ').add(app::keymap::capOf(Key::Down)).add(" its chord" GLYPH_DOT).add(app::keymap::capOf(Key::Ok)).add(" borrows");
    cv.text(F::kMono400_16, 32, 380, t.c_str(), kDim);
}

// INFO (design 13): face one is HARMONY; face two, SETUP, one list. Row 0 is the project's (clock, TEMP; the key and scale are HARMONY's), rows
// 1-10 the lanes' MIDI; UP and DOWN pick the row, the knobs are its.
void drawInfo(Canvas& cv, const Ui& ui, const UiFrameState&, uint32_t acc) {
    if (ui.face() == 0) { drawHarmony(cv, ui, acc); return; }
    const Project& pj = ui.project();
    const bool sel = ui.infoRow() == 0;
    if (sel) cv.fill(0, 93, 5, 66, acc);
    cv.text(F::kDisplay600_16, 32, 102, "PROJECT", sel ? acc : kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, "CLOCK" GLYPH_DOT "TEMP RELEASE AND LAND", kInk);
    Text t;
    t.add("KEY ").add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name).add(GLYPH_DOT "SET ON HARMONY, ").add(app::keymap::capOf(Key::Left));
    cv.text(F::kMono400_16, 224, 131, t.c_str(), kDim);
    // whose work this is and its licence (GPL-3.0 section 5d); the whole list is the site's credits page
    cv.text(F::kMono400_16, 932, 101, "FOLLY, BUILT ON NEMESIS BY ULF SANDFROST", kDim, Align::Right);
    cv.text(F::kMono400_16, 932, 131, "GPL 3 OR LATER, NO WARRANTY", kDim, Align::Right);
    drawMidi(cv, ui, acc);
}

}  // namespace gfx::page
