#include "core/PictureId.h"
#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "app/Wires.h"
#include "gfx/ArtPixel.h"
#include "gfx/Cast.h"
#include "gfx/KnockFace.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx::page {

void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name) {
    int iv[kMaxChordNotes];
    const int n = stackedChord(scale, degree, stack, iv), type = chordType(iv, n);
    romanName(roman, degree, type);
    chordName(name, chordRoot(pj.key, scale, degree), iv, n, pj);
}

// HARMONY: the Ground's chords are boats, each as long as it lasts, a pile a bar. On the mast its notes are lanterns,
// voiced as a lane plays them; its bass is the round lamp at the stern. The only warm light here is a chord that
// sounds.
constexpr uint32_t kSounding = 0xf2d488, kWarm = 0xffe9a8, kNightSky = 0x10112c, kNightSea = 0x0a0b20,
                   kNightInk = 0x0b0d28, kThread = 0x7fd0c8;
constexpr uint32_t kWood = 0x3a2848, kWoodLit = 0x8078a4, kWoodDark = 0x1e1630, kPile = 0x4a3c62, kHull = 0x93622a,
                   kRim = 0xe2b25e, kPaleWood = 0xe6c07c, kPaleRim = 0xfae8b8, kPaper = 0x8c86b8, kHome = 0xdcd8f0,
                   kMast = 0x3a3050;
// tools/art/jetty.py's windows, in art pixels. With no sheet on the card each is drawn plain, so the page still reads.
constexpr Figure kYouFig{4, 4, 30, 34}, kLantern{104, 4, 9, 12}, kSlimLantern{116, 4, 7, 12}, kLamp{126, 4, 9, 9},
    kFlag{150, 4, 8, 7}, kWake{170, 4, 40, 2};
// for a boat `from` art pixels long or longer; the row of its near rail, and how many rows of its inside show
struct Boat {
    Figure bow, stern;
    int from, rail, inside;
};
// 17: under it the page calls a boat slim, and stands its mast at its stern
constexpr Boat kBoats[] = {{{104, 44, 14, 17}, {142, 44, 5, 17}, 34, 3, 2},
                           {{122, 44, 9, 17}, {150, 44, 3, 17}, 17, 3, 2},
                           // the last two: a dinghy, its name over it
                           {{104, 64, 8, 17}, {126, 64, 3, 17}, 12, 10, 1},
                           {{116, 64, 6, 17}, {132, 64, 2, 17}, 0, 10, 1}};
// amidships: far rail, inside, near rail, its side down to the keel's row
constexpr int kA = art::kPx, kDeck = 318, kHullY = 348, kKeelRow = 13, kHullH = (kKeelRow + 1) * kA, kLean = 2;

static void drawYou(Canvas& cv, const Backdrop* cast, int cx, int feet) {
    if (cast) {
        cv.figure(art::snap(cx) - kYouFig.w * kA / 2, feet - 28 * kA, kYouFig.w, kYouFig.h, *cast, kYouFig.x, kYouFig.y,
                  0, 0);
        return;
    }
    art::disc(cv, cx, feet - 15, 12, 0xa8904a);
    art::disc(cv, cx, feet - 33, 8, 0xb89c52);
    cv.fill(cx - 9, feet - 27, 18, 4, 0x3aa39a);
}

static void drawLantern(Canvas& cv, const Backdrop* cast, int x, int y, bool slim, uint32_t paper, bool lit,
                        bool stripe = false) {
    const Figure& f = slim ? kSlimLantern : kLantern;
    const uint32_t body = lit ? kWarm : paper;
    const int x0 = art::snap(x) - f.w / 2 * kA, y0 = art::snap(y) - 8 * kA;
    if (lit) art::disc(cv, x, y, 27, kWarm, 40);
    if (cast) cv.figure(x0, y0, f.w, f.h, *cast, f.x, f.y, body, mix(kWhite, body, 102));
    else {
        cv.fill(x0, y0 + 4 * kA, f.w * kA, 9 * kA, kNightInk);
        cv.fill(x0 + kA, y0 + 5 * kA, (f.w - 2) * kA, 7 * kA, body);
    }
    // borrowed from the other mode
    if (stripe) cv.fill(x0 + kA, y0 + 7 * kA, (f.w - 2) * kA, 2 * kA, mix(kNightInk, body, 158));
    if (lit) cv.fill(x0 + (f.w - 3) / 2 * kA, y0 + 6 * kA, 3 * kA, 3 * kA, mix(kWhite, kWarm, 166));
}

static const Boat& boatOf(int w) {
    for (const Boat& b : kBoats)
        if (w >= b.from * kA) return b;
    return kBoats[3];
}

// From xa to xb (on the art grid). Its seams stop between `clearA` and `clearB`, round the chord's name.
static void drawHull(Canvas& cv, const Backdrop* cast, int xa, int xb, uint32_t body, uint32_t rim, int clearA,
                     int clearB) {
    const Boat& b = boatOf(xb - xa);
    if (cast) xb += kLean * kA;   // its bow's point leans out over the water before the next
    const int w = xb - xa;
    if (!cast) {
        cv.fill(xa, kHullY + kA, w, kHullH - kA, body, 255, 6);
        return;
    }
    const uint32_t shade = mix(body, 0, 128);
    const int top = kHullY - 3 * kA, x0 = xa + b.stern.w * kA, x1 = xb - b.bow.w * kA, mid = x1 - x0;
    cv.fill(xa + 2 * kA, kHullY + kHullH, (w - 5 * kA > kA ? w - 5 * kA : kA), kA, 0x0a0c26);
    for (int x = xa + kA; x < xb - 3 * kA; x += kWake.w * kA)
        cv.figure(x, kHullY + kHullH + kA, (xb - 3 * kA - x) / kA < kWake.w ? (xb - 3 * kA - x) / kA : kWake.w, kWake.h,
                  *cast, kWake.x, kWake.y, mix(body, 0x12143a, 150), 0);
    if (mid >= 0) cv.figure(xa, top, b.stern.w, b.stern.h, *cast, b.stern.x, b.stern.y, body, rim);
    cv.figure(x1, top, b.bow.w, b.bow.h, *cast, b.bow.x, b.bow.y, body, rim);
    if (mid <= 0) return;
    const int dip = b.inside > 1 && mid >= 10 * kA;
    const int xs[] = {x0, dip ? art::snap(x0 + mid / 8) : x1, dip ? art::snap(x0 + mid * 5 / 8) : x1, x1};
    for (int k = 0; k < 3; ++k) {
        const int sa = xs[k], sw = xs[k + 1] - sa, far = kHullY + (b.rail - b.inside - 1 + (k == 1)) * kA;
        if (sw <= 0) continue;
        cv.fill(sa, far, sw, kA, body);
        cv.fill(sa, far + kA, sw, b.inside * kA, shade);
        cv.fill(sa, far + (b.inside + 1) * kA, sw, kA, rim);
    }
    // a plank at a time, so no part of it is a box its name must fit in
    for (int r = b.rail + 1; r < kKeelRow; r += 3) {
        const int y = kHullY + r * kA, rows = kKeelRow - r < 2 ? kKeelRow - r : 2;
        if (r > b.rail + 1 || !dip) cv.fill(x0, y, mid, rows * kA, body);
        else {
            cv.fill(x0, y, xs[1] - x0, rows * kA, body);
            cv.fill(xs[1], y + kA, xs[2] - xs[1], kA, body);
            cv.fill(xs[2], y, x1 - xs[2], rows * kA, body);
        }
        if (r + 2 >= kKeelRow) break;
        cv.fill(x0, y + 2 * kA, mid, kA, body);
        if (b.inside < 2) continue;
        if (clearA > x0) cv.fill(x0, y + 2 * kA, clearA - x0, kA, shade);
        if (clearB < x1) cv.fill(clearB, y + 2 * kA, x1 - clearB, kA, shade);
    }
    cv.fill(x0, kHullY + kKeelRow * kA, mid, kA, shade);
    const int thwarts = mid >= 30 * kA ? 2 : mid >= 3 * kA ? 1 : 0;
    for (int k = 0; k < thwarts; ++k)
        cv.fill(art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) - kA,
                kHullY +
                    (b.rail - b.inside +
                     (art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) >= xs[1] &&
                      art::snap(x0 + mid * (2 * k + 2) / (thwarts * 2 + 3)) + 2 * kA <= xs[2])) *
                        kA,
                (b.inside + 1) * kA, b.inside * kA, mix(body, rim, 128));
}

static void drawHarmony(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kX = 32, kW = 896, kBar = cap::kStepsPerBar;
    constexpr int kGap = 9, kShelfY = 404;
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing, world = pg.advance == ADV_WORLD;
    ChordLook looks[cap::kChordSlots] = {};   // a song may land in mid-picture
    const int len = chordLooks(pj, pg, looks), cur = ui.harmonyCursor();
    const bool berth = len < cap::kChordSlots;
    const int total = looks[len - 1].at + looks[len - 1].steps, all = total + (berth ? kBar : 0);
    // Up to four bars (and the berth) the boats are drawn large, then eight bars across.
    const int kStepW = all <= 5 * kBar ? 11 : 7, kViewSteps = kW / kStepW / kBar * kBar;
    const Backdrop* const cast = views::backdropOf(core::unit::Jetty + gfx::kCast);
    if (!views::backdropOf(core::unit::Jetty)) {
        cv.fill(0, 62, kWidth, 193, kNightSky);
        cv.fill(0, 255, kWidth, kShelfY - 255, kNightSea);
        cv.fill(0, 255, kWidth, 3, 0x2a2850);
        art::disc(cv, 888, 120, 24, 0x9a96bc);
        art::disc(cv, 900, 111, 21, kNightSky);
    }
    Text t;
    // "C OFF" read as the key switched off
    t.add(spelt(pj.key, pj)).ch(' ').add(pj.scale ? kScales[pj.scale].name : "NO SCALE");
    const int keyW = cv.text(F::kDisplay600_16, kX, 68, t.c_str(), kInk, Align::Left, kLs04);
    t.clear();
    t.add(GLYPH_DOT).num(len).add(len == 1 ? " CHORD" : " CHORDS");
    if (world) {
        const worlds::WorldDesc* d =
            pg.world < cap::kWorldSlots ? worlds::find(ui.pattern().worlds[pg.world].type) : nullptr;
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
    {
        Text who, w;
        int n = 0, play = 0;
        for (int li = 0; li < kLanes; ++li)
            if (Harmony::followOf(ui.pattern().lanes[li], pj.sounds[li].role) == Follow::Chord) {
                who.ch(' ').num(li + 1);
                ++n;
                play += lanePlaysOn(pj, ui.pattern(), li);
            }
        // Lanes that follow and have no note yet play nothing.
        if (n && !play)
            w.add(GLYPH_DOT)
                .add(n == 1 ? "LANE" : "LANES")
                .add(who.c_str())
                .add(n == 1 ? " FOLLOWS, NO NOTES YET" : " FOLLOW, NO NOTES YET");
        else
            w.add(GLYPH_DOT)
                .add(n == 0       ? "NO LANE PLAYS THEM"
                         : n == 1 ? "LANE"
                                  : "LANES")
                .add(who.c_str())
                .add(n == 0       ? ""
                         : n == 1 ? " PLAYS THEM"
                                  : " PLAY THEM");
        if (Canvas::measure(F::kMono400_16, t.c_str()) + Canvas::measure(F::kMono400_16, w.c_str()) <= room)
            t.add(w.c_str());
    }
    cv.text(F::kMono400_16, kX + keyW + 4, 67, t.c_str(), kDim, Align::Left, 0, room);
    cv.text(F::kMono400_16, kX + kW, 67, hint.c_str(), ui.harmonyUpper() ? kInk : kDim, Align::Right);
    hint.clear();
    hint.add(GLYPH_OK " BORROW" GLYPH_DOT "HELD + " GLYPH_OK ": C COPY, P TIE UP, " GLYPH_RING " UNTIE");
    cv.text(F::kMono400_16, kX, 89, hint.c_str(), kDim);

    // Up to eight bars all of it is in view; past that it goes with the music, or with you.
    const int pos =
        live && !world ? ((int)tp.chordBar * kBar + (f.tp.shownStep >= 0 ? f.tp.shownStep % kBar : 0)) % total : -1;
    // a World moves them: the view goes with the boat that sounds
    const int standAt = live && world && tp.chordSlot < len ? looks[tp.chordSlot].at
        : cur < len                                         ? looks[cur].at
                                                            : total;
    int first = 0;
    if (all > kViewSteps)
        first = clampi(((pos >= 0 ? pos : standAt) - 3 * kBar) / kBar * kBar, 0,
                       (all - kViewSteps + kBar - 1) / kBar * kBar);
    const auto xOf = [&](int step) { return kX + (step - first) * kStepW; };
    const int deckTo = clampi(xOf(all) + 12, kX, kX + kW + 16);
    cv.pushClip(0, 62, kWidth, kShelfY - 62);
    // In turn on the mast's two sides, 5 px a semitone.
    // px: no room for a lantern on each side of its mast
    const auto slimAt = [&](int i) {
        return ((i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - (looks[i].at - looks[i].push)) * kStepW <
            60;
    };
    // a dinghy's stands at its stern, its name beside it
    const auto mastAt = [&](int i) {
        const int x = art::snap(xOf(looks[i].at - looks[i].push) + 1);
        return slimAt(i) ? x + kA : x + 13 * kA;
    };
    const auto lampAt = [&](int i) {
        return slimAt(i) ? mastAt(i)
                         : art::snap(xOf(i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - kGap) - 7 * kA;
    };
    const auto hangX = [&](int i, int k) { return mastAt(i) + (slimAt(i) ? 0 : k & 1 ? 5 * kA : -5 * kA); };
    const auto hangY = [](int note) { return clampi(250 - note * 5, 138, kDeck - 20); };
    // A World gives no bars: a pile a boat.
    for (int st = first; st <= all && st <= first + kViewSteps; st += kBar) {
        const int x = art::snap(xOf(st));
        cv.fill(x - kA, kDeck - 4 * kA, 3 * kA, 30 * kA, kWoodDark);
        cv.fill(x - kA, kDeck - 4 * kA, kA, 26 * kA, kPile);
        cv.fill(x - kA, kDeck - 5 * kA, 3 * kA, kA, kWoodLit);
        if ((st < total || (st == total && berth)) && x + 36 <= kX + kW) {
            Text n;
            n.num(st / kBar + 1);
            const int nx = x + 15, to = nx + Canvas::measure(F::kMono400_16, n.c_str());
            bool room = true;   // a mast or a pole stands where the number would: the pile says it alone
            for (int i = 0; i < len; ++i)
                room = room && (mastAt(i) < nx - 4 || mastAt(i) > to + 3) && (lampAt(i) < nx - 4 || lampAt(i) > to + 3);
            if (room) cv.text(F::kMono400_16, nx, kDeck + 4 * kA - 1, n.c_str(), st < total ? kDim : kOffText);
        }
    }
    {
        const int x0 = first ? 0 : kX - 12, w = deckTo - x0;
        cv.fill(x0, kDeck, w, 4 * kA, kWood);
        cv.fill(x0, kDeck, w, kA, kWoodLit);
        cv.fill(x0, kDeck + 3 * kA, w, kA, kWoodDark);
        for (int x = art::snap(x0) + 3 * kA; x < deckTo - kA; x += 7 * kA)
            cv.fill(x, kDeck + kA, kA, 2 * kA, kWoodDark);
    }
    if (xOf(total) <= kX + kW) {
        const int x = art::snap(xOf(total));
        cv.fill(x, kDeck - 15 * kA, kA, 15 * kA, kPile);
        if (cast) cv.figure(x + kA, kDeck - 15 * kA, kFlag.w, kFlag.h, *cast, kFlag.x, kFlag.y, 0, 0);
        else cv.fill(x + kA, kDeck - 15 * kA, 15, 9, 0xb8b2cc);
        if (pg.turnaround) {
            const int tx = x + 22 * kA;
            cv.fill(tx, kDeck - 34 * kA, kA, 34 * kA, kMast);
            cv.fill(tx - 6 * kA, kDeck - 34 * kA, 13 * kA, kA, kMast);
            for (int k = 0; k < 2; ++k) {
                const bool on = live && (tp.chordFlags & kChordTurn) &&
                    tp.chordDegree == (k ? lim::kChordDegree.lo : lim::kChordDegree.lo + 4);
                const int lx = tx + (k ? 6 : -6) * kA, ly = kDeck - (k ? 18 : 26) * kA;
                drawLantern(cv, cast, lx, ly, false, k ? kHome : kPaper, on);
                cv.text(F::kDisplay600_16, lx + 1, ly - 9, k ? "I" : "V", kNightInk, Align::Center);
            }
        }
    }
    {
        const int x0 = cur < len ? xOf(looks[cur].at - looks[cur].push) : xOf(total),
                  w = (cur < len ? looks[cur].steps : kBar) * kStepW - kGap;
        drawYou(cv, cast, x0 + w / 2, kDeck);
    }
    for (int i = 0; i < len; ++i) {
        const ChordLook& c = looks[i];
        // the next one's push cuts it short
        const int x = xOf(c.at - c.push), w = xOf(i + 1 < len ? looks[i + 1].at - looks[i + 1].push : total) - x - kGap;
        if (x + w < 0 || x > kWidth) continue;
        const int xa = art::snap(x + 1), xb = art::snap(x + w);
        const bool on = live && tp.chordSlot == i, mine = i == cur, slim = slimAt(i);
        // WANDER, a played chord and the FILL's V sound something else than the boat holds: its hull says what sounds.
        const bool differs = on && (tp.chordDegree != c.degree || ((tp.chordFlags & kChordBorrow) != 0) != c.borrow);
        const bool waits = differs && ui.harmonyWaits() == i;
        const bool other = differs && !waits;
        // from the NEXT berth the knobs turn the last boat: its rim says so
        const bool last = cur == len && i == len - 1;
        const uint32_t ink = mine ? kCardInk : c.borrow && !other ? kBorrow : kInk;
        {
            const int px = art::snap(xOf(c.at)) + kA, from = px < xa ? px : xa, to = px < xa ? xa : px;
            cv.fill(from, kHullY + (boatOf(xb - xa).inside < 2 ? 11 : 5) * kA, to - from > kA ? to - from : kA, kA,
                    c.push ? 0xb8b2cc : kWoodLit);
        }
        Str<12> roman;
        Str<16> name;
        if (other) {
            Str<12> nm;
            chordLabels(pj, tp.chordFlags & kChordBorrow ? parallelScale(pj.scale) : pj.scale, tp.chordDegree, pg.stack,
                        roman, nm);
            name.add(nm.c_str());
        } else chordTitle(pj, c, roman, name);
        Text digit;
        digit.num((other ? tp.chordDegree : c.degree) + 1);
        static const char* const kBare[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
        const char* const bare = kBare[(other ? tp.chordDegree : c.degree) % kDegrees];
        const Boat& boat = boatOf(xb - xa);
        const int room = xb - xa - (boat.inside > 1 ? boat.bow.w / 2 - kLean : 0) * kA,
                  mid = xa + room / 2 + (boat.inside < 2 ? 3 * kA : 0), low = boat.inside < 2,
                  textY = low ? kHullY + 3 : kHullY + (boat.rail + 2) * kA + 3, numX = xa + (boat.stern.w + 1) * kA;
        const auto fits = [&](const char* s, int more) { return Canvas::measure(F::kDisplay600_16, s) + more <= room; };
        Text ordinal;
        ordinal.num(i + 1);
        const bool wide =
            fits(name.c_str(), 2 * (Canvas::measure(F::kMono400_16, ordinal.c_str()) + (boat.stern.w + 2) * kA + 5));
        const char* const label = fits(name.c_str(), 20) ? name.c_str()
            : fits(roman.c_str(), 16)                    ? roman.c_str()
            : fits(bare, 10)                             ? bare
            : fits(digit.c_str(), 6)                     ? digit.c_str()
                                                         : "";
        const bool whole = xa >= 0 && xb <= kWidth;
        const int half = Canvas::measure(F::kDisplay600_16, label) / 2 + 2 * kA;
        drawHull(cv, cast, xa, xb, mine ? kPaleWood : kHull,
                 on && !waits ? kWarm
                     : mine   ? kPaleRim
                     : last   ? kCardStock
                              : kRim,
                 art::snap(wide ? numX - kA : mid - half), art::snap(mid + half) + kA);
        if (c.borrow && mine)
            cv.fill(xa + boat.stern.w * kA, kHullY + kKeelRow * kA, xb - xa - (boat.stern.w + boat.bow.w) * kA, kA,
                    kBorrow);
        if (whole) cv.text(F::kDisplay600_16, mid, textY, label, low && mine ? kPaleRim : ink, Align::Center);
        if (wide && whole)
            cv.text(F::kMono400_16, numX, textY, ordinal.c_str(), mine ? kCardLine : mix(kHull, kInk, 110));
        const int mx = mastAt(i);
        int top = kHullY;
        for (int k = 0; k < c.n; ++k)
            if (hangY(c.note[k]) < top) top = hangY(c.note[k]);
        cv.fill(mx, top - 8 * kA, kA, kHullY - top + (8 + boat.rail - boat.inside - 1) * kA, kMast);
        if ((mine || i - 1 == cur) && i && !slim && !slimAt(i - 1))
            for (int k = 0; k < c.n; ++k)
                for (int j = 0; j < looks[i - 1].n; ++j)
                    if (looks[i - 1].note[j] == c.note[k])
                        art::dots(cv, hangX(i - 1, j) + 5 * kA, hangY(c.note[k]), hangX(i, k) - 5 * kA,
                                  hangY(c.note[k]), 9, kThread);
        for (int k = 0; k < c.n; ++k) {
            const int lx = hangX(i, k), ly = hangY(c.note[k]);
            if (!slim) cv.fill(lx < mx ? lx : mx, art::snap(ly) - 8 * kA, 6 * kA, kA, kMast);
            drawLantern(cv, cast, lx, ly, slim, mod(c.note[k], 12) == 0 ? kHome : kPaper, on, c.borrow);
        }
        // A dark heart when it is not the chord's root: a slim boat shows it only then.
        const bool slash = mod(c.bass - c.root, 12) != 0;
        if (!slim || slash) {
            const int bx = lampAt(i), by = art::snap(300 - mod(c.bass, 12) * 2);
            const uint32_t body = on ? kWarm : mod(c.bass, 12) == 0 ? kHome : kPaper;
            cv.fill(bx, by, kA, kHullY - by + (boat.rail - boat.inside - 1) * kA, kMast);
            if (on) art::disc(cv, bx + 1, by + 1, 24, kWarm, 40);
            if (cast)
                cv.figure(bx - 4 * kA, by - 4 * kA, kLamp.w, kLamp.h, *cast, kLamp.x, kLamp.y, body,
                          mix(kWhite, body, 128));
            else art::disc(cv, bx + 1, by + 1, 10, body);
            if (slash) cv.fill(bx - kA, by - kA, 3 * kA, 3 * kA, kNightInk);
        }
    }
    if (berth) {
        const int x = art::snap(xOf(total) + 3), w = kBar * kStepW - kGap - 3;
        const bool mine = cur == len;
        cv.stroke(x, kHullY + kA, w, kHullH - kA, 2, mine ? kCardStock : kDim, true, mine ? 255 : 150, 6);
        if (x + w <= kWidth)
            cv.text(F::kDisplay600_16, x + w / 2, kHullY + 15, "NEXT", mine ? kCardStock : kDim, Align::Center);
    }
    // A World says when, so it waits over the boat that sounds.
    if (pos >= 0) {
        const int x = xOf(pos) + (int)((float)kStepW * (float)f.tp.stepPart / 256.0f);
        art::disc(cv, x, kDeck - 5, 9, kSounding, 60, true);
        art::disc(cv, x, kDeck - 5, 4, kSounding, 255, true);
    } else if (live && tp.chordSlot < len) {
        const int x = xOf(looks[tp.chordSlot].at) + looks[tp.chordSlot].steps * kStepW / 2;
        art::disc(cv, x, kDeck - 5, 4, kSounding);
    }
    if (first)
        for (int k = 0; k < 3; ++k) cv.fill(8 + k * 7, kDeck - 24, art::kPx, art::kPx, kDim);
    if (first + kViewSteps < all)
        for (int k = 0; k < 3; ++k) cv.fill(kWidth - 12 - k * 7, kDeck - 24, art::kPx, art::kPx, kDim);
    cv.popClip();

    cv.fill(24, kShelfY, 912, 34, 0x0c0c18, 255, 8);
    cv.stroke(24, kShelfY, 912, 34, 1, kLine, false, 255, 8);
    cv.text(F::kMono400_16, 38, kShelfY + 8,
            ui.keysAre() != app::KeysAre::Chords && !ui.harmonyHeld() ? "HOLD I: KEYS ARE"
                : live                                                ? "A KEY PLAYS IT"
                : !ui.recOn()                                         ? "A KEY IS HEARD"
                : cur == len                                          ? "A KEY TIES ONE UP"
                                                                      : "A KEY WRITES HERE",
            kInk);
    const ChordLook& at = looks[ui.harmonySlot()];
    constexpr int kKeyX = 236, kKeyW = 86;
    for (int d = 0; d <= kDegrees; ++d) {
        const int x = kKeyX + d * kKeyW;
        Text n;
        n.num(d + 1);
        Str<12> roman, name;
        if (d < kDegrees) chordLabels(pj, pj.scale, d, pg.stack, roman, name);
        else name.add("AGAIN");
        const bool here = !live && d == at.degree && !at.borrow,
                   lit = live && d == tp.chordDegree && !(tp.chordFlags & kChordBorrow);
        if (here || lit) cv.fill(x - 6, kShelfY + 4, kKeyW - 1, 26, here ? kCardStock : kSounding, 255, 6);
        cv.text(F::kMono400_16, x, kShelfY + 8, n.c_str(), here || lit ? kCardLine : kDim);
        cv.text(F::kDisplay600_16, x + 16, kShelfY + 8, name.c_str(), here || lit ? kDark : kInk, Align::Left, 0,
                kKeyW - 26);
    }
}

void drawInfo(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.onChords()) {
        drawHarmony(cv, ui, f, acc);
        return;
    }
    if (ui.onKnock()) {
        KnockScene s;
        ui.knockScene(s);
        s.cast = views::backdropOf(core::unit::Evening + kCast);
        drawKnock(cv, s);
        return;
    }
    if (ui.onFinds()) {
        drawFinds(cv, ui, acc);
        return;
    }
    if (ui.onCredits()) {
        const app::CreditsMode& page = ui.credits();
        ThanksScene s;
        s.cast = views::backdropOf(core::unit::Evening + kCast);
        s.ms = ui.nowMs();
        s.who = page.who();
        s.whoMs = page.whoMs(s.ms);
        for (int i = 0; i < app::kThankCount; ++i)
            s.boatMs[i] = page.out(i) ? page.outMs(i, s.ms) : ThanksScene::kAshore;
        drawThanks(cv, s);
        return;
    }
    if (ui.onCables()) {
        drawCables(cv, ui, f);
        return;
    }
    if (ui.onTaught()) {
        drawTaught(cv, ui);
        return;
    }
    drawLanes(cv, ui, f);
}

}   // namespace gfx::page
