#include "core/PictureId.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "app/MidiMap.h"
#include "gfx/ArtPixel.h"
#include "gfx/Cast.h"
#include "gfx/KnockFace.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"
#include "app/Staged.h"

namespace gfx::page {

// INFO's lanes as a patch bay: each lane's plug (its number, colour and what it plays) cabled to its MIDI channel's socket. A channel one lane
// has sits on that lane's row; a shared one sits between its lanes, so the cables that meet there say "shared". On each cable, by the plug,
// the note it listens for ("all": every note); a cable whose note another lane on its channel also has is red (MIDI in reaches the first).
static void drawMidi(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    const int y0 = 184, rowH = 25, plugX = 352, sockX = 690;
    cv.text(F::kDisplay600_16, 28, 159, "LANE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 120, 159, "PLAYS", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 384, 159, "NOTE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, sockX - 8, 159, "MIDI IN", kDim, Align::Left, kLs04);
    auto rowY = [&](int i) { return y0 + i * rowH + rowH / 2; };
    // each channel's socket at the mean of its lanes' rows, pushed apart where two would share a line of text, and back up off the last row
    constexpr int kChannels = lim::kMidiCh.hi;
    int sockY[kChannels + 1] = {}, order[kChannels], used = 0;
    for (int ch = 1; ch <= kChannels; ++ch) {
        int s = 0, n = 0;
        for (int k = 0; k < kLanes; ++k) if (pj.sounds[k].midiCh == ch) { s += rowY(k); ++n; }
        if (!n) continue;
        sockY[ch] = s / n;
        int at = used++;
        for (; at > 0 && sockY[order[at - 1]] > sockY[ch]; --at) order[at] = order[at - 1];
        order[at] = ch;
    }
    for (int k = 1; k < used; ++k) if (sockY[order[k]] < sockY[order[k - 1]] + rowH) sockY[order[k]] = sockY[order[k - 1]] + rowH;
    for (int k = used - 1, most = rowY(kLanes - 1); k >= 0; --k, most -= rowH) if (sockY[order[k]] > most) sockY[order[k]] = most;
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
        if (lanesOnChannel(pj, m.midiCh) > 1 || samplerOf(pj, i)) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote, pj); }
        else note.add("all");
        const int ya = rowY(i), yb = sockY[m.midiCh], xa = plugX + 34 + Canvas::measure(i == selLane ? F::kMono600_18 : F::kMono400_16, note.c_str()), xb = sockX - 14;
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
        const int ty = y + (rowH - 1 - 22) / 2;
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, 46, ty, no.c_str(), fg, Align::Right);
        cv.fill(60, y + 3, 30, rowH - 7, kPartHex[i], 255, 3);
        Text what;
        if (smp) what.add(lib.count ? lib.items[clampi(sampleOf(pj, i), 0, lib.count - 1)].name : "?");
        else { what.add("synth, root "); noteName(what, ui.pattern().lanes[i].root, pj); }
        cv.text(F::kMono400_16, 120, ty, what.c_str(), fg, Align::Left, 0, 220);
        // the plug
        cv.fill(plugX - 6, cy - 6, 18, 12, kCardInk, 255, 3);
        cv.fill(plugX - 4, cy - 4, 14, 8, m.midiCh ? kPartHex[i] : kOffText, 255, 2);
        if (!m.midiCh) { cv.text(F::kMono400_16, plugX + 24, ty, "OFF", kDim); continue; }
        Text note;
        if (lanesOnChannel(pj, m.midiCh) > 1 || smp) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote, pj); }
        else note.add("all");
        cv.text(sel ? F::kMono600_18 : F::kMono400_16, plugX + 24, ty, note.c_str(), sel ? kInk : kCellText);
    }
    // the sockets: one per channel in use, its number, and what it does
    for (int ch = 1; ch <= lim::kMidiCh.hi; ++ch) {
        const int n = lanesOnChannel(pj, ch);
        if (!n) continue;
        const int y = sockY[ch];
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

void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name) {
    int iv[kMaxChordNotes];
    const int n = stackedChord(scale, degree, stack, iv), type = chordType(iv, n);
    romanName(roman, degree, type);
    chordName(name, chordRoot(pj.key, scale, degree), iv, n, pj);
}

// The keyboard HARMONY draws its chords on: four octaves from a C, counted in semitones from the second one.
constexpr uint32_t kSounding = 0x5cb8b0;   // what sounds, on the pads, the roll and the keys: apart from the cream keys and BORROW's amber
constexpr int kKeysLo = -12, kKeys = 48, kWhiteW = 32;

// A chord's notes there, voiced as SPREAD does; the root is in the second octave, a wide bass in the first.
static int chordKeys(const Project& pj, const Progression& pg, int scale, int degree, int* out) {
    int iv[kMaxChordNotes];
    const int n = stackedChord(scale, degree, pg.stack, iv), root = mod(chordRoot(pj.key, scale, degree), 12);
    for (int k = 0; k < n; ++k) out[k] = root + iv[k];
    spreadVoicing(out, n, pg.spread);
    return n;
}

static void drawKeys(Canvas& cv, const Project& pj, const int* notes, int n, uint32_t lit, int x, int y, int h) {
    static constexpr int8_t kWhite7[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6}, kBlackAt[12] = {0, 1, 0, 2, 0, 0, 4, 0, 5, 0, 6, 0};   // count-ok: an octave's keys
    auto pressed = [&](int k) { for (int i = 0; i < n; ++i) if (notes[i] == k + kKeysLo) return true; return false; };
    auto inKey = [&](int k) { return scaleHas(pj.scale, mod(k - pj.key, 12)); };
    for (int black = 0; black < 2; ++black)   // count-ok: the black keys lie over the white ones
        for (int k = 0; k < kKeys; ++k) {
            const int o = k / 12, pc = k % 12;
            if ((kWhite7[pc] < 0) != (black == 1)) continue;
            const bool on = pressed(k);
            const int down = on ? 5 : 0;   // a pressed key sinks
            const int w = black ? 20 : kWhiteW - 2, kh = black ? h * 3 / 5 : h;
            const int kx = x + (o * 7 + (black ? kBlackAt[pc] : kWhite7[pc])) * kWhiteW - (black ? w / 2 + 1 : 0);
            cv.fill(kx, y + down, w, kh - down, on ? lit : black ? kCardInk : kCardStock, 255, 3);
            if (!on) cv.fill(kx, y + kh - 6, w, 6, black ? 0x0b0907 : kCardShade, 255, 3);
            if (inKey(k)) art::disc(cv, kx + w / 2, y + kh - 16, 3, on ? kDark : kCardLine);
        }
}

// HARMONY (H04a, design 14.5): INFO's face one. The scale's seven chords in a row, the one sounding lit and the one dealt for the next bar line
// outlined. Under them the Ground's progression as a piano roll, a panel per slot with its chord's notes at their heights: the slot
// cursor outlined, a BORROW slot's notes amber, the slot sounding lit. At the foot a keyboard, its dots the key's notes, holding down the
// chord that sounds (stopped: the picked slot's), voiced as SPREAD voices it.
static void drawHarmony(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kX = 32, kW = 896;
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing;
    const int len = clampi(pg.length, 1, cap::kChordSlots), cur = ui.harmonySlot();
    Text t;
    t.add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name);
    t.add(GLYPH_DOT).num(len).add(len == 1 ? " CHORD" : " CHORDS");
    if (pg.advance == ADV_WORLD) {
        const worlds::WorldDesc* d = pg.world < cap::kWorldSlots ? worlds::find(ui.pattern().worlds[pg.world].type) : nullptr;
        if (d && pg.channel < d->channels && d->channelName[pg.channel]) {
            Str<32> w;
            w.add(d->name).ch(' ').add(d->channelName[pg.channel]);
            upper(w);
            t.add(GLYPH_DOT).add(w.c_str()).add(" MOVES THEM");
        } else t.add(GLYPH_DOT "NOTHING MOVES THEM");
    }
    else t.add(GLYPH_DOT "EVERY ").num(pg.rate).add(pg.rate == 1 ? " BAR" : " BARS");
    {   // who plays them, where the line has room: the lanes whose notes are the chord's (SOURCE's NOTES face sets it)
        Text who;
        int n = 0;
        for (int li = 0; li < kLanes; ++li)
            if (Harmony::followOf(ui.pattern().lanes[li], pj.sounds[li].role) == Follow::Chord) { who.ch(' ').num(li + 1); ++n; }
        Text w;
        w.add(GLYPH_DOT).add(n == 0 ? "NO LANE PLAYS THEM" : n == 1 ? "LANE" : "LANES").add(who.c_str()).add(n == 0 ? "" : n == 1 ? " PLAYS THEM" : " PLAY THEM");
        if (224 + Canvas::measure(F::kMono400_16, t.c_str()) + Canvas::measure(F::kMono400_16, w.c_str()) <= kX + kW) t.add(w.c_str());
    }
    cv.text(F::kDisplay600_16, kX, 102, "CHORDS", kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, t.c_str(), kInk);
    // the scale's seven chords
    constexpr int tw = 120, tg = 8, ty = 128, th = 50;
    for (int d = 0; d < kDegrees; ++d) {
        Str<12> roman, name;
        chordLabels(pj, pj.scale, d, pg.stack, roman, name);
        const int x = kX + d * (tw + tg);
        const bool lit = live && !(tp.chordFlags & kChordBorrow) && tp.chordDegree == d;
        const bool next = live && !(tp.queuedFlags & kChordBorrow) && tp.queuedDegree == d && tp.queuedSlot != tp.chordSlot;
        cv.fill(x, ty, tw, th, lit ? kSounding : 0x141630, 255, 6);
        if (next) cv.stroke(x, ty, tw, th, 2, kSounding, false, 255, 6);
        cv.text(F::kDisplay600_16, x + tw / 2, ty + 5, roman.c_str(), lit ? kDark : kInk, Align::Center);
        cv.text(F::kMono400_16, x + tw / 2, ty + 26, name.c_str(), lit ? kDark : kDim, Align::Center);
    }
    // the progression: a panel per slot, 2 px a semitone, under the names
    constexpr int ry = 188, rh = 128, kNoteH = 4, kFoot = ry + rh - 6;
    constexpr int kTurnW = 52;   // TURNAROUND: a V and an I after the last panel, each lit as it plays
    const int pw = (kW - (pg.turnaround ? 2 * (kTurnW + tg) : 0) + tg) / len - tg;
    if (pg.turnaround)
        for (int k = 0; k < 2; ++k) {   // count-ok: the V, the I
            const int x = kX + kW - (2 - k) * (kTurnW + tg) + tg, degree = k ? lim::kChordDegree.lo : lim::kChordDegree.lo + 4;
            const bool on = live && (tp.chordFlags & kChordTurn) && tp.chordDegree == degree;
            cv.fill(x, ry, kTurnW, rh, on ? kSounding : 0x141630, 255, 6);
            if (!on) cv.stroke(x, ry, kTurnW, rh, 1, kDim, false, 160, 6);
            cv.text(F::kDisplay700_22, x + kTurnW / 2, ry + rh / 2 - 12, k ? "I" : "V", on ? kDark : kInk, Align::Center);
            if (!k) cv.text(F::kDisplay600_16, x + kTurnW / 2, ry + 8, "FILL", on ? kDark : kDim, Align::Center);
        }
    int keys[kMaxChordNotes], nKeys = 0;
    bool keysBorrow = false;
    for (int i = 0; i < len; ++i) {
        const ChordSlot& sl = pg.slots[i];
        const bool on = live && tp.chordSlot == i;
        // WANDER and a tapped chord sound something else than the slot holds: the sounding panel shows what sounds
        const int degree = on ? tp.chordDegree : sl.degree;
        const bool borrow = on ? (tp.chordFlags & kChordBorrow) != 0 : (sl.flags & kSlotBorrow) != 0;
        // ... and says what the slot holds: it comes back the next time round. A chord played over it (not WANDER's, not the FILL's V) is drawn dimmer
        const bool other = on && !(tp.chordFlags & kChordTurn) && (degree != sl.degree || borrow != ((sl.flags & kSlotBorrow) != 0));
        const bool played = other && !(tp.chordFlags & kChordWandered);
        const int scale = borrow ? parallelScale(pj.scale) : pj.scale;
        Str<12> roman, name;
        chordLabels(pj, scale, degree, pg.stack, roman, name);
        int notes[kMaxChordNotes];
        const int n = chordKeys(pj, pg, scale, degree, notes);
        const int x = kX + i * (pw + tg);
        cv.fill(x, ry, pw, rh, on ? mix(kSounding, 0x141630, played ? 24 : 60) : 0x141630, 255, 6);
        for (int k = 0; k < n; ++k)
            cv.fill(x + 8, kFoot - (notes[k] - kKeysLo) * 2 - kNoteH, pw - 16, kNoteH, played ? mix(borrow ? kAmber : kSounding, 0x141630, 130) : on && !borrow ? kSounding : borrow ? kAmber : i == cur ? kCardStock : kCardLine, 255, 2);
        if (i == cur) cv.stroke(x, ry, pw, rh, 2, on ? kInk : acc, false, 255, 6);
        if (on && pg.advance != ADV_WORLD) {   // along its foot, how much of it has gone: full, and the next one sounds (a World gives no notice)
            const int rate = pg.rate ? pg.rate : 1;
            cv.fill(x + 8, ry + rh - 5, (int)((float)(pw - 16) * ((float)(tp.chordBar % rate) + f.tp.through(cap::kStepsPerBar)) / (float)rate), 3, kSounding);
        }
        // its numeral, and its name where both fit (a narrow panel: the scale's row above has the names)
        Str<24> lent;   // a BORROW slot: its name, and the word where both fit
        lent.add("BORROW ").add(name.c_str());
        const int romanW0 = Canvas::measure(F::kDisplay600_16, roman.c_str());
        const char* const also = borrow && 10 + romanW0 + 12 + Canvas::measure(F::kMono400_16, lent.c_str()) + 10 <= pw ? lent.c_str() : name.c_str();
        if (other) {
            Str<12> r0, n0;
            chordLabels(pj, sl.flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale, sl.degree, pg.stack, r0, n0);
            Str<24> holds;
            holds.add("SLOT HOLDS ").add(r0.c_str());
            const char* h = holds.c_str();
            if (Canvas::measure(F::kMono400_16, h) + 20 > pw) h += 5;   // (a narrow panel: HOLDS III)
            if (Canvas::measure(F::kMono400_16, h) + 20 <= pw) cv.text(F::kMono400_16, x + 10, ry + 26, h, kInk);
        }
        const int romanW = Canvas::measure(F::kDisplay600_16, roman.c_str());
        cv.text(F::kDisplay600_16, romanW + 20 <= pw ? x + 10 : x + (pw - romanW) / 2, ry + 5, roman.c_str(), kInk);
        if (10 + romanW + 12 + Canvas::measure(F::kMono400_16, also) + 10 <= pw) cv.text(F::kMono400_16, x + pw - 10, ry + 4, also, borrow ? kAmber : kDim, Align::Right);
        if (live ? on : i == cur) {
            for (int k = 0; k < n; ++k) keys[k] = notes[k];
            nKeys = n;
            keysBorrow = borrow;
        }
    }
    drawKeys(cv, pj, keys, nKeys, keysBorrow ? kAmber : kSounding, kX, 326, 112);
}

// INFO (design 13): face one is HARMONY; face two, SETUP, one list. Row 0 is the project's (clock, TEMP; the key and scale are HARMONY's), rows
// 1-10 the lanes' MIDI; UP and DOWN pick the row, the knobs are its.
void drawInfo(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.face() == 0) { drawHarmony(cv, ui, f, acc); return; }
#if DBOY_KNOCK
    if (ui.onKnock()) {
        KnockScene s;
        ui.knockScene(s);
        s.cast = views::backdropOf(core::unit::Evening + kCast);
        drawKnock(cv, s);
        return;
    }
#endif
#if DBOY_FINDS
    if (ui.onFinds()) { drawFinds(cv, ui, acc); return; }
#endif
    const Project& pj = ui.project();
    const bool sel = ui.infoRow() == 0;
    if (sel) cv.fill(0, 93, 5, 58, acc);
    cv.text(F::kDisplay600_16, 32, 102, "PROJECT", sel ? acc : kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, "CLOCK" GLYPH_DOT "TEMP RELEASE AND LAND", kInk);
    Text t;
    t.add("KEY ").add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name).add(GLYPH_DOT "SET ON HARMONY, ").add(app::keymap::capOf(Key::Left));
    cv.text(F::kMono400_16, 224, 131, t.c_str(), kDim);
    // whose work this is and its licence (GPL-3.0 section 5d); the whole list is the site's credits page
    cv.text(F::kMono400_16, 932, 101, "FOLLY, BUILT ON NEMESIS BY ULF SANDFROST", kDim, Align::Right);
    cv.text(F::kMono400_16, 932, 131, "GPL 3 OR LATER, NO WARRANTY", kDim, Align::Right);
    drawMidi(cv, ui, acc);
}

}  // namespace gfx::page
