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
constexpr uint32_t kSounding = 0xf2d488, kWarm = 0xffe9a8, kNightSky = 0x10112c, kNightSea = 0x0a0b20, kNightInk = 0x0b0d28, kThread = 0x7fd0c8;
constexpr uint32_t kWood = 0x3a2848, kWoodLit = 0x8078a4, kWoodDark = 0x1e1630, kPile = 0x4a3c62, kHull = 0x93622a, kRim = 0xe2b25e, kPaleWood = 0xe6c07c, kPaleRim = 0xfae8b8, kPaper = 0x8c86b8, kHome = 0xdcd8f0, kMast = 0x3a3050;
// The jetty's figures: windows of its sheet (tools/art/jetty.py), in art pixels. With no sheet on the card each is drawn plain, so the page still reads.
constexpr Figure kYouFig{4, 4, 30, 34}, kLantern{104, 4, 9, 12}, kSlimLantern{116, 4, 7, 12}, kLamp{126, 4, 9, 9}, kFlag{150, 4, 8, 7}, kWake{170, 4, 40, 2};
struct Boat { Figure bow, stern; int from, rail, inside; };   // a drawn size, for a boat this many art pixels long or longer; the row its near rail is on, and how many rows of its inside show over it
constexpr Boat kBoats[] = {{{104, 44, 14, 17}, {142, 44, 5, 17}, 34, 3, 2}, {{122, 44, 9, 17}, {150, 44, 3, 17}, 17, 3, 2},   // (17: under it the page calls a boat slim, and stands its mast at its stern)
                           {{104, 64, 8, 17}, {126, 64, 3, 17}, 12, 10, 1}, {{116, 64, 6, 17}, {132, 64, 2, 17}, 0, 10, 1}};   // (the last two: a dinghy, which sits low; its name is written over it, where a sail would be)
constexpr int kA = art::kPx, kDeck = 318, kHullY = 348, kKeelRow = 13, kHullH = (kKeelRow + 1) * kA, kLean = 2;   // (a boat amidships: far rail, its inside, near rail, its side down to the keel's row)

static void drawYou(Canvas& cv, const Backdrop* cast, int cx, int feet) {   // (docs/PEOPLE.md: a drop, mustard under a teal scarf, turned away; the night takes its colour down)
    if (cast) { cv.figure(art::snap(cx) - kYouFig.w * kA / 2, feet - 28 * kA, kYouFig.w, kYouFig.h, *cast, kYouFig.x, kYouFig.y, 0, 0); return; }
    art::disc(cv, cx, feet - 15, 12, 0xa8904a);
    art::disc(cv, cx, feet - 33, 8, 0xb89c52);
    cv.fill(cx - 9, feet - 27, 18, 4, 0x3aa39a);
}

// A paper lantern on its hook, the middle of its paper at (x, y). Lit: the only warm light here, and it glows.
static void drawLantern(Canvas& cv, const Backdrop* cast, int x, int y, bool slim, uint32_t paper, bool lit, bool stripe = false) {
    const Figure& f = slim ? kSlimLantern : kLantern;
    const uint32_t body = lit ? kWarm : paper;
    const int x0 = art::snap(x) - f.w / 2 * kA, y0 = art::snap(y) - 8 * kA;
    if (lit) art::disc(cv, x, y, 27, kWarm, 40);
    if (cast) cv.figure(x0, y0, f.w, f.h, *cast, f.x, f.y, body, mix(kWhite, body, 102));
    else { cv.fill(x0, y0 + 4 * kA, f.w * kA, 9 * kA, kNightInk); cv.fill(x0 + kA, y0 + 5 * kA, (f.w - 2) * kA, 7 * kA, body); }   // (no picture on the card: a plain lantern, a row taller so a numeral has room)
    if (stripe) cv.fill(x0 + kA, y0 + 7 * kA, (f.w - 2) * kA, 2 * kA, mix(kNightInk, body, 158));   // borrowed from the other mode
    if (lit) cv.fill(x0 + (f.w - 3) / 2 * kA, y0 + 6 * kA, 3 * kA, 3 * kA, mix(kWhite, kWarm, 166));
}

static const Boat& boatOf(int w) {
    for (const Boat& b : kBoats) if (w >= b.from * kA) return b;
    return kBoats[3];
}

// A boat is a wooden skiff from xa to xb (on the art grid), seen from the side and a little from above, pointing the way the song goes: a bow that
// sweeps up to a point and leans out past its foot, a lower stern cut off flat, the far rail and a thwart or two showing over the near rail, a side
// of three planks, and itself dark in the water. A longer chord is a longer boat with the same ends; a short one is a dinghy, drawn smaller. Its
// planks' seams stop at `clearA` and start again at `clearB`: the chord's name between them is the brightest thing on its side.
static void drawHull(Canvas& cv, const Backdrop* cast, int xa, int xb, uint32_t body, uint32_t rim, int clearA, int clearB) {
    const Boat& b = boatOf(xb - xa);
    if (cast) xb += kLean * kA;   // (its bow's point leans out over the water between it and the next)
    const int w = xb - xa;
    if (!cast) { cv.fill(xa, kHullY + kA, w, kHullH - kA, body, 255, 6); return; }   // (no picture on the card: a plain hull, clear of the bar's number)
    const uint32_t shade = mix(body, 0, 128);
    const int top = kHullY - 3 * kA, x0 = xa + b.stern.w * kA, x1 = xb - b.bow.w * kA, mid = x1 - x0;
    cv.fill(xa + 2 * kA, kHullY + kHullH, (w - 5 * kA > kA ? w - 5 * kA : kA), kA, 0x0a0c26);   // itself in the water: dark under its keel, then broken
    for (int x = xa + kA; x < xb - 3 * kA; x += kWake.w * kA)
        cv.figure(x, kHullY + kHullH + kA, (xb - 3 * kA - x) / kA < kWake.w ? (xb - 3 * kA - x) / kA : kWake.w, kWake.h, *cast, kWake.x, kWake.y, mix(body, 0x12143a, 150), 0);
    if (mid >= 0) cv.figure(xa, top, b.stern.w, b.stern.h, *cast, b.stern.x, b.stern.y, body, rim);
    cv.figure(x1, top, b.bow.w, b.bow.h, *cast, b.bow.x, b.bow.y, body, rim);
    if (mid <= 0) return;
    // Between its ends its rail dips by a step: the stern stands above the middle, the low part is behind the middle, and it climbs again
    // five eighths along, toward the bow's sweep. Its inside follows; its planks and its keel stay level.
    const int dip = b.inside > 1 && mid >= 10 * kA;
    const int xs[] = {x0, dip ? art::snap(x0 + mid / 8) : x1, dip ? art::snap(x0 + mid * 5 / 8) : x1, x1};
    for (int k = 0; k < 3; ++k) {   // count-ok: by the stern, the low part, toward the bow
        const int sa = xs[k], sw = xs[k + 1] - sa, far = kHullY + (b.rail - b.inside - 1 + (k == 1)) * kA;
        if (sw <= 0) continue;
        cv.fill(sa, far, sw, kA, body);
        cv.fill(sa, far + kA, sw, b.inside * kA, shade);
        cv.fill(sa, far + (b.inside + 1) * kA, sw, kA, rim);
    }
    for (int r = b.rail + 1; r < kKeelRow; r += 3) {   // its side, a plank at a time (so no part of it is a box its name must fit in), and the seam under each
        const int y = kHullY + r * kA, rows = kKeelRow - r < 2 ? kKeelRow - r : 2;
        if (r > b.rail + 1 || !dip) cv.fill(x0, y, mid, rows * kA, body);
        else { cv.fill(x0, y, xs[1] - x0, rows * kA, body); cv.fill(xs[1], y + kA, xs[2] - xs[1], kA, body); cv.fill(xs[2], y, x1 - xs[2], rows * kA, body); }
        if (r + 2 >= kKeelRow) break;
        cv.fill(x0, y + 2 * kA, mid, kA, body);
        if (b.inside < 2) continue;   // (a dinghy's side is too small for seams)
        if (clearA > x0) cv.fill(x0, y + 2 * kA, clearA - x0, kA, shade);
        if (clearB < x1) cv.fill(clearB, y + 2 * kA, x1 - clearB, kA, shade);
    }
    cv.fill(x0, kHullY + kKeelRow * kA, mid, kA, shade);
    const int thwarts = mid >= 30 * kA ? 2 : mid >= 3 * kA ? 1 : 0;   // a bench across it, or two
    for (int k = 0; k < thwarts; ++k) cv.fill(art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) - kA, kHullY + (b.rail - b.inside + (art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) >= xs[1] && art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) + 2 * kA <= xs[2])) * kA, (b.inside + 1) * kA, b.inside * kA, mix(body, rim, 128));
}

static void drawHarmony(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kX = 32, kW = 896, kBar = cap::kStepsPerBar;
    constexpr int kGap = 9, kShelfY = 404;   // (the water between two hulls)
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing, world = pg.advance == ADV_WORLD;
    ChordLook looks[cap::kChordSlots];
    const int len = chordLooks(pj, pg, looks), cur = ui.harmonyCursor();
    const bool berth = len < cap::kChordSlots;
    const int total = looks[len - 1].at + looks[len - 1].steps, all = total + (berth ? kBar : 0);
    // how much of it is in view: up to four bars (and the berth) the boats are drawn large, then eight bars across
    const int kStepW = all <= 5 * kBar ? 11 : 7, kViewSteps = kW / kStepW / kBar * kBar;
    // the night, the hills and the water: the place's picture (Screen.cpp begins the frame with it); with none on the card, a plain night
    const Backdrop* const cast = views::backdropOf(core::unit::Jetty + gfx::kCast);
    if (!views::backdropOf(core::unit::Jetty)) {
        cv.fill(0, 62, kWidth, 193, kNightSky);
        cv.fill(0, 255, kWidth, kShelfY - 255, kNightSea);
        cv.fill(0, 255, kWidth, 3, 0x2a2850);
        art::disc(cv, 888, 120, 24, 0x9a96bc);
        art::disc(cv, 900, 111, 21, kNightSky);
    }
    // the line over it: the key, how many, what moves them, who plays them; and where the knobs' other level is
    Text t;
    t.add(spelt(pj.key, pj)).ch(' ').add(pj.scale ? kScales[pj.scale].name : "NO SCALE");   // ("C OFF" read as the key switched off)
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
        int n = 0, play = 0;
        for (int li = 0; li < kLanes; ++li)
            if (Harmony::followOf(ui.pattern().lanes[li], pj.sounds[li].role) == Follow::Chord) { who.ch(' ').num(li + 1); ++n; play += lanePlaysOn(pj, ui.pattern(), li); }
        // (lanes that follow and have no note yet play nothing: PLAY says NOTHING TO PLAY, and so does this line)
        if (n && !play) w.add(GLYPH_DOT).add(n == 1 ? "LANE" : "LANES").add(who.c_str()).add(n == 1 ? " FOLLOWS, NO NOTES YET" : " FOLLOW, NO NOTES YET");
        else w.add(GLYPH_DOT).add(n == 0 ? "NO LANE PLAYS THEM" : n == 1 ? "LANE" : "LANES").add(who.c_str()).add(n == 0 ? "" : n == 1 ? " PLAYS THEM" : " PLAY THEM");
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
    // A boat's mast stands near its bow, on the left (a slim one's in its middle); its lanterns hang to the mast's two sides in turn, 5 px a semitone
    const auto slimAt = [&](int i) { return ((i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - (looks[i].at - looks[i].push)) * kStepW < 60; };   // (px: no room for a lantern on each side of its mast)
    const auto mastAt = [&](int i) { const int x = art::snap(xOf(looks[i].at - looks[i].push) + 1); return slimAt(i) ? x + kA : x + 13 * kA; };   // (a dinghy's stands at its stern, its name beside it)
    const auto lampAt = [&](int i) { return slimAt(i) ? mastAt(i) : art::snap(xOf(i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - kGap) - 7 * kA; };   // its bass lamp's pole, near its stern
    const auto hangX = [&](int i, int k) { return mastAt(i) + (slimAt(i) ? 0 : k & 1 ? 5 * kA : -5 * kA); };
    const auto hangY = [](int note) { return clampi(250 - note * 5, 138, kDeck - 20); };
    // the jetty: a pile a bar (a World gives no bars: a pile a boat) with the bar's number by it, then the deck over them
    for (int st = first; st <= all && st <= first + kViewSteps; st += kBar) {
        const int x = art::snap(xOf(st));
        cv.fill(x - kA, kDeck - 4 * kA, 3 * kA, 30 * kA, kWoodDark);
        cv.fill(x - kA, kDeck - 4 * kA, kA, 26 * kA, kPile);
        cv.fill(x - kA, kDeck - 5 * kA, 3 * kA, kA, kWoodLit);
        if ((st < total || (st == total && berth)) && x + 36 <= kX + kW) {
            Text n;
            n.num(st / kBar + 1);
            const int nx = x + 15, to = nx + Canvas::measure(F::kMono400_16, n.c_str());
            bool room = true;   // (a mast or a lamp's pole stands where the number would: the pile says it alone)
            for (int i = 0; i < len; ++i) room = room && (mastAt(i) < nx - 4 || mastAt(i) > to + 3) && (lampAt(i) < nx - 4 || lampAt(i) > to + 3);
            if (room) cv.text(F::kMono400_16, nx, kDeck + 4 * kA - 1, n.c_str(), st < total ? kDim : kOffText);
        }
    }
    {
        const int x0 = first ? 0 : kX - 12, w = deckTo - x0;
        cv.fill(x0, kDeck, w, 4 * kA, kWood);
        cv.fill(x0, kDeck, w, kA, kWoodLit);
        cv.fill(x0, kDeck + 3 * kA, w, kA, kWoodDark);
        for (int x = art::snap(x0) + 3 * kA; x < deckTo - kA; x += 7 * kA) cv.fill(x, kDeck + kA, kA, 2 * kA, kWoodDark);   // its boards
    }
    if (xOf(total) <= kX + kW) {   // the round's end: a flag, and TURNAROUND's post with its two lanterns, the V and the I
        const int x = art::snap(xOf(total));
        cv.fill(x, kDeck - 15 * kA, kA, 15 * kA, kPile);
        if (cast) cv.figure(x + kA, kDeck - 15 * kA, kFlag.w, kFlag.h, *cast, kFlag.x, kFlag.y, 0, 0);
        else cv.fill(x + kA, kDeck - 15 * kA, 15, 9, 0xb8b2cc);
        if (pg.turnaround) {
            const int tx = x + 22 * kA;
            cv.fill(tx, kDeck - 34 * kA, kA, 34 * kA, kMast);
            cv.fill(tx - 6 * kA, kDeck - 34 * kA, 13 * kA, kA, kMast);
            for (int k = 0; k < 2; ++k) {   // count-ok: the V, the I
                const bool on = live && (tp.chordFlags & kChordTurn) && tp.chordDegree == (k ? lim::kChordDegree.lo : lim::kChordDegree.lo + 4);
                const int lx = tx + (k ? 6 : -6) * kA, ly = kDeck - (k ? 18 : 26) * kA;
                drawLantern(cv, cast, lx, ly, false, k ? kHome : kPaper, on);
                cv.text(F::kDisplay600_16, lx + 1, ly - 9, k ? "I" : "V", kNightInk, Align::Center);
            }
        }
    }
    // you, behind the lanterns of the boat you stand at
    {
        const int x0 = cur < len ? xOf(looks[cur].at - looks[cur].push) : xOf(total), w = (cur < len ? looks[cur].steps : kBar) * kStepW - kGap;
        drawYou(cv, cast, x0 + w / 2, kDeck);
    }
    // the boats
    for (int i = 0; i < len; ++i) {
        const ChordLook& c = looks[i];
        const int x = xOf(c.at - c.push), w = xOf(i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - x - kGap;   // (the next one's push cuts it short)
        if (x + w < 0 || x > kWidth) continue;
        const int xa = art::snap(x + 1), xb = art::snap(x + w);
        const bool on = live && tp.chordSlot == i, mine = i == cur, slim = slimAt(i);
        // WANDER, a played chord and the FILL's V sound something else than the boat holds: its hull says what sounds
        const bool differs = on && (tp.chordDegree != c.degree || ((tp.chordFlags & kChordBorrow) != 0) != c.borrow);
        const bool waits = differs && ui.harmonyWaits() == i;   // changed here while it sounds: it shows what it holds now, and takes the light when that sounds
        const bool other = differs && !waits;
        const bool last = cur == len && i == len - 1;   // (from the NEXT berth the knobs turn the last boat: its rim says so)
        const uint32_t ink = mine ? kCardInk : c.borrow && !other ? kAmber : kInk;
        // its rope, from its own pile to its stern: the pile is where its line is, so a boat that comes early strains at it, the rope pale
        { const int px = art::snap(xOf(c.at)) + kA, from = px < xa ? px : xa, to = px < xa ? xa : px; cv.fill(from, kHullY + (boatOf(xb - xa).inside < 2 ? 11 : 5) * kA, to - from > kA ? to - from : kA, kA, c.push ? 0xb8b2cc : kWoodLit); }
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
        const Boat& boat = boatOf(xb - xa);
        const int room = xb - xa - (boat.inside > 1 ? boat.bow.w / 2 - kLean : 0) * kA, mid = xa + room / 2 + (boat.inside < 2 ? 3 * kA : 0), low = boat.inside < 2, textY = low ? kHullY + 3 : kHullY + (boat.rail + 2) * kA + 3, numX = xa + (boat.stern.w + 1) * kA;   // (its name sits on its side, clear of the bow's sweep)
        const auto fits = [&](const char* s, int more) { return Canvas::measure(F::kDisplay600_16, s) + more <= room; };
        Text ordinal;
        ordinal.num(i + 1);
        const bool wide = fits(name.c_str(), 2 * (Canvas::measure(F::kMono400_16, ordinal.c_str()) + (boat.stern.w + 2) * kA + 5));   // (room for its number beside its name)
        const char* const label = fits(name.c_str(), 20) ? name.c_str() : fits(roman.c_str(), 16) ? roman.c_str() : fits(bare, 10) ? bare : fits(digit.c_str(), 6) ? digit.c_str() : "";
        const bool whole = xa >= 0 && xb <= kWidth;   // (half off the view: its hull, and no words)
        const int half = Canvas::measure(F::kDisplay600_16, label) / 2 + 2 * kA;
        drawHull(cv, cast, xa, xb, mine ? kPaleWood : kHull, on && !waits ? kWarm : mine ? kPaleRim : last ? kCardStock : kRim, art::snap(wide ? numX - kA : mid - half), art::snap(mid + half) + kA);
        if (c.borrow && mine) cv.fill(xa + boat.stern.w * kA, kHullY + kKeelRow * kA, xb - xa - (boat.stern.w + boat.bow.w) * kA, kA, kAmber);
        if (whole) cv.text(F::kDisplay600_16, mid, textY, label, low && mine ? kPaleRim : ink, Align::Center);   // (over a dinghy it is on the water, not on pale wood)
        if (wide && whole) cv.text(F::kMono400_16, numX, textY, ordinal.c_str(), mine ? kCardLine : mix(kHull, kInk, 110));
        // its mast and lanterns; the key's own note hangs paler
        const int mx = mastAt(i);
        int top = kHullY;
        for (int k = 0; k < c.n; ++k) if (hangY(c.note[k]) < top) top = hangY(c.note[k]);
        cv.fill(mx, top - 8 * kA, kA, kHullY - top + (8 + boat.rail - boat.inside - 1) * kA, kMast);
        if ((mine || i - 1 == cur) && i && !slim && !slimAt(i - 1))   // the notes the boat you stand at shares with its neighbours: a thread from lantern to lantern
            for (int k = 0; k < c.n; ++k)
                for (int j = 0; j < looks[i - 1].n; ++j)
                    if (looks[i - 1].note[j] == c.note[k]) art::dots(cv, hangX(i - 1, j) + 5 * kA, hangY(c.note[k]), hangX(i, k) - 5 * kA, hangY(c.note[k]), 9, kThread);
        for (int k = 0; k < c.n; ++k) {
            const int lx = hangX(i, k), ly = hangY(c.note[k]);
            if (!slim) cv.fill(lx < mx ? lx : mx, art::snap(ly) - 8 * kA, 6 * kA, kA, kMast);   // its arm
            drawLantern(cv, cast, lx, ly, slim, mod(c.note[k], 12) == 0 ? kHome : kPaper, on, c.borrow);
        }
        // its bass: the round lamp on a pole at its stern, higher for a higher note, a dark heart when it is not the chord's root. A slim boat shows it only then
        const bool slash = mod(c.bass - c.root, 12) != 0;
        if (!slim || slash) {
            const int bx = lampAt(i), by = art::snap(300 - mod(c.bass, 12) * 2);
            const uint32_t body = on ? kWarm : mod(c.bass, 12) == 0 ? kHome : kPaper;
            cv.fill(bx, by, kA, kHullY - by + (boat.rail - boat.inside - 1) * kA, kMast);
            if (on) art::disc(cv, bx + 1, by + 1, 24, kWarm, 40);
            if (cast) cv.figure(bx - 4 * kA, by - 4 * kA, kLamp.w, kLamp.h, *cast, kLamp.x, kLamp.y, body, mix(kWhite, body, 128));
            else art::disc(cv, bx + 1, by + 1, 10, body);
            if (slash) cv.fill(bx - kA, by - kA, 3 * kA, 3 * kA, kNightInk);
        }
    }
    // the NEXT berth: an empty outline a bar long
    if (berth) {
        const int x = art::snap(xOf(total) + 3), w = kBar * kStepW - kGap - 3;
        const bool mine = cur == len;
        cv.stroke(x, kHullY + kA, w, kHullH - kA, 2, mine ? kCardStock : kDim, true, mine ? 255 : 150, 6);
        if (x + w <= kWidth) cv.text(F::kDisplay600_16, x + w / 2, kHullY + 15, "NEXT", mine ? kCardStock : kDim, Align::Center);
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
