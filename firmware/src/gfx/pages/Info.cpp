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

// HARMONY, the jetty (#1923): INFO's face one. The Ground's chords are boats tied up along a jetty, each as long as it lasts, a pile a bar. On a boat's mast its
// notes are lanterns at their heights, voiced as a lane plays them (led from the boat before; the key note's lantern has a pale heart, a borrowed chord's a stripe),
// and its bass is the round lamp at its stern. A pushed boat hangs off its pile by a rope. You stand at the boat the knobs turn, a thread joins the notes it shares
// with the one before, and past the last boat is the NEXT berth. Playing, a firefly goes along the deck and the boat that sounds is lit warm: the only warm
// light here is a chord that sounds. Over eight bars the view goes with you. Under it, the shelf: what each lane key writes.
constexpr uint32_t kSounding = 0xf2d488, kNightSky = 0x10112c, kNightSea = 0x0a0b20, kWood = 0x6a5d7e, kPile = 0x4a4162, kHull = 0x34305a, kPaper = 0x8c84b8, kThread = 0x58c0b0;

static void drawYou(Canvas& cv, int cx, int feet) {   // (docs/PEOPLE.md: a drop, mustard under a teal scarf, turned away; the night takes its colour down)
    art::disc(cv, cx, feet - 15, 12, 0xa8904a);
    art::disc(cv, cx, feet - 33, 8, 0xb89c52);
    cv.fill(cx - 9, feet - 27, 18, 4, 0x3aa39a);
    cv.fill(cx + 6, feet - 24, 4, 10, 0x3aa39a);
}

static void drawHarmony(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kX = 32, kW = 896, kBar = cap::kStepsPerBar, kViewSteps = 8 * kBar, kStepW = kW / kViewSteps;
    constexpr int kDeck = 312, kHullY = 330, kHullH = 38, kGap = 4, kShelfY = 404;
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing, world = pg.advance == ADV_WORLD;
    ChordLook looks[cap::kChordSlots];
    const int len = chordLooks(pj, pg, looks), cur = ui.harmonyCursor();
    const bool berth = len < cap::kChordSlots;
    const int total = looks[len - 1].at + looks[len - 1].steps, all = total + (berth ? kBar : 0);
    // the night, the water
    cv.fill(0, 62, kWidth, 238, kNightSky);
    cv.fill(0, 300, kWidth, kShelfY - 300, kNightSea);
    cv.fill(0, 300, kWidth, 3, 0x2a2850);
    art::disc(cv, 876, 118, 21, 0xb9b2d6);
    art::disc(cv, 886, 111, 18, kNightSky);
    static constexpr int16_t kStars[][2] = {{70, 96}, {151, 141}, {214, 84}, {322, 120}, {405, 92}, {468, 150}, {560, 101}, {655, 132}, {742, 88}, {801, 160}, {936, 196}, {96, 204}};
    for (const auto& st : kStars) cv.fill(st[0], st[1], art::kPx, art::kPx, 0x6f6aa0);
    // the line over it: the key, how many, what moves them, who plays them; and where the knobs' other level is
    Text t;
    t.add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name);
    const int keyW = cv.text(F::kDisplay600_16, kX, 68, t.c_str(), kInk, Align::Left, kLs04);
    t.clear();
    t.add(GLYPH_DOT).num(len).add(len == 1 ? " CHORD" : " CHORDS");
    if (world) {
        const worlds::WorldDesc* d = pg.world < cap::kWorldSlots ? worlds::find(ui.pattern().worlds[pg.world].type) : nullptr;
        if (d && pg.channel < d->channels && d->channelName[pg.channel]) {
            Str<32> w;
            w.add(d->name).ch(' ').add(d->channelName[pg.channel]);
            upper(w);
            t.add(GLYPH_DOT).add(w.c_str()).add(" MOVES THEM");
        } else t.add(GLYPH_DOT "NOTHING MOVES THEM");
    } else {
        t.add(GLYPH_DOT).num(total / kBar);
        static const char* const kQuarters[] = {"", ".25", ".5", ".75"};
        t.add(kQuarters[total % kBar / cap::kStepsPerBeat]);
        t.add(total == kBar ? " BAR" : " BARS");
    }
    Text hint;
    if (ui.harmonyUpper()) hint.add(app::keymap::capOf(Key::Spare)).add(" AGAIN FOR THE CHORD");
    else hint.add("HOLD ").add(app::keymap::capOf(Key::Spare)).add(" FOR KEY AND SCALE");
    const int room = kW - keyW - 4 - Canvas::measure(F::kMono400_16, hint.c_str()) - 24;
    {   // who plays them, where the line has room
        Text who, w;
        int n = 0;
        for (int li = 0; li < kLanes; ++li)
            if (Harmony::followOf(ui.pattern().lanes[li], pj.sounds[li].role) == Follow::Chord) { who.ch(' ').num(li + 1); ++n; }
        w.add(GLYPH_DOT).add(n == 0 ? "NO LANE PLAYS THEM" : n == 1 ? "LANE" : "LANES").add(who.c_str()).add(n == 0 ? "" : n == 1 ? " PLAYS THEM" : " PLAY THEM");
        if (Canvas::measure(F::kMono400_16, t.c_str()) + Canvas::measure(F::kMono400_16, w.c_str()) <= room) t.add(w.c_str());
    }
    cv.text(F::kMono400_16, kX + keyW + 4, 67, t.c_str(), kDim, Align::Left, 0, room);
    cv.text(F::kMono400_16, kX + kW, 67, hint.c_str(), ui.harmonyUpper() ? kInk : kDim, Align::Right);
    hint.clear();   // the keys the shelf has no room for
    hint.add(app::keymap::capOf(Key::Up)).add(" COPY" GLYPH_DOT).add(app::keymap::capOf(Key::Down)).add(" UNTIE" GLYPH_DOT).add(app::keymap::capOf(Key::Ok)).add(" BORROW");
    cv.text(F::kMono400_16, kX, 89, hint.c_str(), kDim);

    // where the view begins: all of it up to eight bars, past that it goes with the firefly, or with you
    const int pos = live && !world ? ((int)tp.chordBar * kBar + (f.tp.shownStep >= 0 ? f.tp.shownStep % kBar : 0)) % total : -1;
    const int standAt = live && world && tp.chordSlot < len ? looks[tp.chordSlot].at : cur < len ? looks[cur].at : total;   // (a World moves them: the view goes with the boat that sounds)
    int first = 0;
    if (all > kViewSteps) first = clampi(((pos >= 0 ? pos : standAt) - 3 * kBar) / kBar * kBar, 0, (all - kViewSteps + kBar - 1) / kBar * kBar);
    const auto xOf = [&](int step) { return kX + (step - first) * kStepW; };
    const int deckTo = clampi(xOf(all) + 12, kX, kX + kW + 16);
    cv.pushClip(0, 62, kWidth, kShelfY - 62);
    // the jetty: its deck, a pile a bar (a World gives no bars: a pile a boat), the bar's number under it
    cv.fill(first ? 0 : kX - 12, kDeck, deckTo - (first ? 0 : kX - 12), 6, kWood);
    cv.fill(first ? 0 : kX - 12, kDeck + 6, deckTo - (first ? 0 : kX - 12), 3, 0x3a3350);
    for (int st = first; st <= all && st <= first + kViewSteps; st += kBar) {
        const int x = xOf(st);
        cv.fill(x - 3, kDeck - 6, 5, 62, kPile);
        if ((st < total || (st == total && berth)) && x + 30 <= kX + kW) {
            Text n;
            n.num(st / kBar + 1);
            cv.text(F::kMono400_16, x + 4, kHullY + 50, n.c_str(), st < total ? kDim : kOffText);
        }
    }
    if (xOf(total) <= kX + kW) {   // the round's end: a flag, and TURNAROUND's two plates under it
        const int x = xOf(total);
        cv.fill(x - 2, kDeck - 44, 3, 44, kPile);
        cv.fill(x + 1, kDeck - 44, 15, 9, 0xd8d0e8);
        if (pg.turnaround)
            for (int k = 0; k < 2; ++k) {   // count-ok: the V, the I
                const bool on = live && (tp.chordFlags & kChordTurn) && tp.chordDegree == (k ? lim::kChordDegree.lo : lim::kChordDegree.lo + 4);
                cv.fill(x + 4 + k * 26, kDeck - 30, 24, 22, on ? kSounding : kHull, 255, 4);
                cv.text(F::kDisplay600_16, x + 16 + k * 26, kDeck - 28, k ? "I" : "V", on ? kDark : kInk, Align::Center);
            }
    }
    // you, behind the lanterns of the boat you stand at
    {
        const int x0 = cur < len ? xOf(looks[cur].at - looks[cur].push) : xOf(total), w = (cur < len ? looks[cur].steps : kBar) * kStepW - kGap;
        drawYou(cv, x0 + w / 2, kDeck);
    }
    // the boats
    for (int i = 0; i < len; ++i) {
        const ChordLook& c = looks[i];
        const int x = xOf(c.at - c.push), w = xOf(i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - x - kGap;   // (the next one's push cuts it short)
        if (x + w < 0 || x > kWidth) continue;
        const bool on = live && tp.chordSlot == i, mine = i == cur, slim = w < 40;
        // WANDER, a played chord and the FILL's V sound something else than the boat holds: its hull says what sounds
        const bool other = on && (tp.chordDegree != c.degree || ((tp.chordFlags & kChordBorrow) != 0) != c.borrow);
        const uint32_t hull = mine ? kCardStock : on ? 0x5a4c7c : kHull, ink = mine ? kCardInk : c.borrow && !other ? kAmber : kInk;
        cv.fill(x, kHullY, w, kHullH, hull, 255, 6);
        if (on) cv.stroke(x, kHullY, w, kHullH, 2, kSounding, false, 255, 6);
        else if (cur == len && i == len - 1) cv.stroke(x, kHullY, w, kHullH, 2, kCardStock, false, 255, 6);   // (from the NEXT berth the knobs turn the last boat: it says so)
        if (c.borrow && mine) cv.fill(x + 6, kHullY + kHullH - 7, w - 12, 3, kAmber);
        Str<12> roman;
        Str<16> name;
        if (other) {
            Str<12> nm;
            chordLabels(pj, tp.chordFlags & kChordBorrow ? parallelScale(pj.scale) : pj.scale, tp.chordDegree, pg.stack, roman, nm);
            name.add(nm.c_str());
        } else chordTitle(pj, c, roman, name);
        Text digit;
        digit.num((other ? tp.chordDegree : c.degree) + 1);
        static const char* const kBare[] = {"I", "II", "III", "IV", "V", "VI", "VII"};   // (a boat too short for its name: the numeral, then the lane key's number)
        const char* const bare = kBare[(other ? tp.chordDegree : c.degree) % kDegrees];
        const auto fits = [&](const char* s, int room) { return Canvas::measure(F::kDisplay600_16, s) + room <= w; };
        const bool wide = fits(name.c_str(), 44);   // (room for its number beside its name)
        const char* const label = fits(name.c_str(), 8) ? name.c_str() : fits(roman.c_str(), 8) ? roman.c_str() : fits(bare, 6) ? bare : fits(digit.c_str(), 2) ? digit.c_str() : "";
        const bool whole = x >= 0 && x + w <= kWidth;   // (half off the view: its hull, and no words)
        if (whole) cv.text(F::kDisplay600_16, x + w / 2, kHullY + 10, label, ink, Align::Center);
        if (wide && whole) {
            Text n;
            n.num(i + 1);
            cv.text(F::kMono400_16, x + 8, kHullY + 10, n.c_str(), mine ? kCardLine : kDim);
        }
        // its mast and lanterns, 5 px a semitone
        const int mx = slim ? x + w / 2 : x + 22, size = slim ? 9 : 12;
        const uint32_t paper = on ? (other ? mix(kSounding, kPaper, 128) : kSounding) : mine ? 0xdcd4ec : kPaper;
        int ys[kMaxChordNotes], xs[kMaxChordNotes], top = kDeck;
        for (int k = 0; k < c.n; ++k) {
            ys[k] = clampi(250 - c.note[k] * 5, 120, kDeck - 14);
            xs[k] = mx + (slim ? 0 : k & 1 ? 8 : -8);
            if (ys[k] < top) top = ys[k];
        }
        cv.fill(mx - 1, top, 3, kHullY - top, kPile);
        if (mine && i && !slim)   // the notes it shares with the boat before: a thread from lantern to lantern
            for (int k = 0; k < c.n; ++k)
                for (int j = 0; j < looks[i - 1].n; ++j)
                    if (looks[i - 1].note[j] == c.note[k]) art::dots(cv, xOf(looks[i - 1].at - looks[i - 1].push) + 36, ys[k], xs[k] - size, ys[k], 9, kThread);
        for (int k = 0; k < c.n; ++k) {
            if (on) art::disc(cv, xs[k], ys[k], 12, kSounding, 40);
            cv.fill(xs[k] - size / 2 - 2, ys[k] - size / 2 - 2, size + 4, size + 4, 0x1a1838, 255, 2);
            cv.fill(xs[k] - size / 2, ys[k] - size / 2, size, size, paper, 255, 2);
            if (mod(c.note[k], 12) == 0) cv.fill(xs[k] - 2, ys[k] - 2, 4, 4, kWhite);
            if (c.borrow) cv.fill(xs[k] - size / 2, ys[k] - 1, size, 3, kAmber);
        }
        if (c.push) art::dots(cv, xOf(c.at), kDeck - 8, mx, kDeck - 30, 6, kInk, 200);   // its rope, from its own pile up to its mast: the pile is where its line is
        // its bass: the round lamp at its stern, a dark heart when it is not the root
        const int bx = slim ? mx : x + 7, by = kDeck - (slim ? 5 : 9);
        art::disc(cv, bx, by, slim ? 4 : 7, paper);
        if (mod(c.bass - c.root, 12)) art::disc(cv, bx, by, slim ? 2 : 3, 0x1a1838);
    }
    // the NEXT berth: an empty outline a bar long
    if (berth) {
        const int x = xOf(total), w = kBar * kStepW - kGap;
        const bool mine = cur == len;
        cv.stroke(x, kHullY, w, kHullH, 2, mine ? kCardStock : kDim, true, mine ? 255 : 150, 6);
        if (x + w <= kWidth) cv.text(F::kDisplay600_16, x + w / 2, kHullY + 10, "NEXT", mine ? kCardStock : kDim, Align::Center);
    }
    // the firefly: where the music is along the deck; a World says when, so it waits over the boat that sounds
    if (pos >= 0) {
        const int x = xOf(pos) + (int)((float)kStepW * (float)f.tp.stepPart / 256.0f);
        art::disc(cv, x, kDeck - 5, 9, kSounding, 60, true);
        art::disc(cv, x, kDeck - 5, 4, kSounding, 255, true);
    } else if (live && tp.chordSlot < len) {
        const int x = xOf(looks[tp.chordSlot].at) + looks[tp.chordSlot].steps * kStepW / 2;
        art::disc(cv, x, kDeck - 5, 4, kSounding);
    }
    if (first) for (int k = 0; k < 3; ++k) cv.fill(8 + k * 7, kDeck - 24, art::kPx, art::kPx, kDim);   // count-ok: three dots: more that way
    if (first + kViewSteps < all) for (int k = 0; k < 3; ++k) cv.fill(kWidth - 12 - k * 7, kDeck - 24, art::kPx, art::kPx, kDim);   // count-ok: three dots
    cv.popClip();

    // the shelf: what a lane key does now, and the chord each one is
    cv.fill(24, kShelfY, 912, 34, 0x0c0c18, 255, 8);
    cv.stroke(24, kShelfY, 912, 34, 1, kLine, false, 255, 8);
    cv.text(F::kMono400_16, 38, kShelfY + 8, live ? "A KEY PLAYS IT" : cur == len ? "A KEY TIES ONE UP" : "A KEY WRITES HERE", kDim);
    const ChordLook& at = looks[ui.harmonySlot()];
    constexpr int kKeyX = 236, kKeyW = 86;
    for (int d = 0; d <= kDegrees; ++d) {
        const int x = kKeyX + d * kKeyW;
        Text n;
        n.num(d + 1);
        Str<12> roman, name;
        if (d < kDegrees) chordLabels(pj, pj.scale, d, pg.stack, roman, name);
        else name.add("AGAIN");
        const bool here = !live && d == at.degree && !at.borrow, lit = live && d == tp.chordDegree && !(tp.chordFlags & kChordBorrow);
        if (here || lit) cv.fill(x - 6, kShelfY + 4, kKeyW - 4, 26, here ? kCardStock : kSounding, 255, 6);
        cv.text(F::kMono400_16, x, kShelfY + 8, n.c_str(), here || lit ? kCardLine : kDim);
        cv.text(F::kDisplay600_16, x + 16, kShelfY + 8, name.c_str(), here || lit ? kDark : kInk, Align::Left, 0, kKeyW - 26);
    }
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
