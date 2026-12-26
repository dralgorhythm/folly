#include "core/PictureId.h"
#include "core/capacity/Screen.h"
#include "gfx/Screen.h"

#include <new>
#include <type_traits>

#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "gfx/KnockFace.h"
#include "gfx/Names.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Scene.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"

namespace gfx {

using namespace page;

// One row per Mode, from app/PanelState.h's FOLLY_MODES: the view's draw entry point, its accent, and its corner name.
struct ModeView {
    void (*draw)(Canvas&, const Ui&, const UiFrameState&, uint32_t);
    uint32_t accent;
    const char* name;
};

// WORLD (U04): the scene is drawn full-bleed by views::kWorld under the frame (drawScreen). Over it, while choosing, the names, and the lane that will play it.
static bool emptySlot(const Ui& ui) { return !worlds::find(ui.worldSetup(ui.worldPage().slot()).type); }
static void drawWorld(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const WorldMode& w = ui.worldPage();
    if (!w.choosing()) return;
    const names::Lit lit = names::pick(cv, acc, w.choices(), [&](int i) { return w.choiceName(i); });
    if (f.wait.worlds >> w.slot() & 1) waitMark(cv, f.wait, lit.x - 3, names::kTopY - 1, lit.w + 6, names::kLine + 3, 6);   // the World before it plays on to the bar line
    if (emptySlot(ui)) return;
    names::level(cv, acc);
    Str<24> t;
    if (const int on = w.boards()) names::sign(cv, acc, t.num(on).add(on == 1 ? " LANE GETS ON" : " LANES GET ON").c_str());
    if (w.gives() < 0) return;
    t.add("LANE ").num(w.gives() + 1).add(" PLAYS IT");
    names::sign(cv, acc, t.c_str());
}

// WORLD's label says which lanes the world plays, and for a picked lane it does not play, the key that gives it one: the page looked like
// the place to hand a lane over and never said it was SOURCE's.
static void drawWorldLanes(Canvas& cv, const Ui& ui) {
    const int slot = ui.worldPage().slot();
    if (emptySlot(ui)) return;
    const Ground& g = ui.pattern();
    const auto plays = [&](int i) { return g.lanes[i].source == SRC_WORLD && g.lanes[i].world == slot; };
    int n = 0;
    for (int i = 0; i < kLanes; ++i) n += plays(i);
    Text more;
    more.add(n == 0 ? "NO LANE YET" : n == 1 ? "LANE" : "LANES");   // (short: the scene moves under every tile of it)
    for (int i = 0; i < kLanes; ++i)
        if (plays(i)) more.ch(' ').num(i + 1);
    const bool mine = plays(ui.sel());
    if (ui.worldPage().choosing()) return;   // (the chooser says who would play the World it is on, not this one's lanes)
    page::note(cv, more.c_str());
    if (mine) return;
    Text key;
    key.add(GLYPH_FORK " LETS IT PLAY LANE ").num(ui.sel() + 1);
    page::footer(cv, key.c_str());
}

// A new place is uncovered from the side the knob turned to (Ui::uncovered): what is still covered is not drawn and stays on the glass as it was.
// While that lasts both places stand still: the first picture's list is held, and each one after it moves only the edge, so all that has to go out is the
// strip the edge has crossed. A turn or a press meanwhile is a new list (UiFrameState::uncoverId).
static void uncover(Canvas& cv, const UiFrameState& f) {
    if (!f.uncoverWay) return;
    if (f.uncovered > 0.99f) { cv.openHeld(0, kWidth); return; }
    constexpr int kOf = kWidth / Canvas::kOpenBy;
    int n = jr(f.uncovered * (float)kOf);
    n = n < 1 ? 1 : n > kOf ? kOf : n;
    const int w = n * Canvas::kOpenBy, x0 = f.uncoverWay > 0 ? kWidth - w : 0;
    cv.openHeld(x0, x0 + w);
}

static constexpr ModeView kModeViews[] = {
#define X(mode, name, place, controller, draw, accent) {draw, accent, name},
    FOLLY_MODES(X)
#undef X
};

static uint32_t modeAccent(Mode m) { return kModeViews[(int)m].accent; }

// A descriptor face (U02) takes its key's colour: EXCITE as the oscillators, BODY as the filters, COLOUR as GRIT (the key it sits on).
static uint32_t placeAccent(Place p) { return p == Place::Excite ? 0xd0688c : p == Place::Body ? 0x9cc87a : 0xe06650; }

static uint32_t accent(const Ui& ui) {
    if (ui.mode() == Mode::Fx) return kPartHex[ui.part()];   // (the lane's own effects)
    if (ui.mode() != Mode::Sound) return modeAccent(ui.mode());
    return isDescFace(ui.page()) ? placeAccent(ui.place()) : pageDef(ui.page()).acc;
}

// a side capsule beside the pill: two small lines, a name and a value under it, centred
static void sideCap(Canvas& cv, int x, const char* top, uint32_t topC, const char* val, uint32_t valC) {
    capsule(cv, x, kSideY, kSideW, kSideH, 0, kSideH / 2);
    cv.text(F::kDisplay600_16, x + kSideW / 2, kSideY + 1, top, topC, Align::Center, kLs02, kSideW - 20);
    cv.text(F::kMono400_16, x + kSideW / 2, kSideY + 16, val, valC, Align::Center, 0, kSideW - 20);
}

static bool plainTag(const Cell& c) {   // T1..B4: the knob's own name, which the capsule's place already says
    return !c.ro && !c.lock && !c.costTag && c.tag.n == 2 && (c.tag.s[0] == 'T' || c.tag.s[0] == 'B') && c.tag.s[1] >= '1' && c.tag.s[1] <= '4';
}

constexpr int kTagPad = 12, kTagGap = 10;   // a capsule's name and tag: from its sides, and from each other
static void drawCell(Canvas& cv, const Cell& c, int i, uint32_t acc, bool active, float home, float live) {
    const int x = capX(i), y = i < 4 ? kCapTopY : kCapBotY;
    const uint32_t col = c.col ? c.col : acc;
    capsule(cv, x, y, kCapW, kCapH, active && !c.ro && !c.dis ? col : 0);
    if (c.ro) cv.hatch(x + 6, y + 4, kCapW - 12, kCapH - 8, kWhite, 12);   // #ffffff07 is below one RGB565 step; 12 is the faintest that shows
    const int a = c.dis || c.idle ? kOpacityOff : 255;
    if (c.bar >= 0) {   // the value gauge along the capsule's top
        const float b = c.bar > 1 ? 1 : c.bar;
        constexpr int kGw = kCapW - 28;
        cv.fill(x + 14, y + 4, kGw, 3, kCapEdge, kCapEdgeAlpha, 1);
        const int gw = jr(b * kGw), mid = kGw / 2;
        if (c.middle) {
            cv.fill(x + 14 + (gw < mid ? gw : mid), y + 4, gw < mid ? mid - gw : gw - mid, 3, col, a, 1);
            cv.fill(x + 14 + mid - 1, y + 2, 2, 7, col, a);
        } else cv.fill(x + 14, y + 4, gw > 2 ? gw : 2, 3, col, a, 1);
        for (int k = 1; c.cuts && k < app::feel::kTurnSteps; ++k) cv.fill(x + 14 + k * kGw / (int)app::feel::kTurnSteps, y + 3, 2, 5, kCapFill, 255);   // the knob key held: a click is one of these
        if (live >= 0.0f) {   // a mover: from the knob's own place to where it sounds now
            const int at = jr(live * (kGw - 4)), from = at < gw ? at : gw, to = at < gw ? gw : at;
            if (!c.middle) cv.fill(x + 14 + from, y + 4, to - from, 3, kCapInk, kOpacity62, 1);
            cv.fill(x + 14 + at, y + 1, 4, 9, kCapInk, 255, 1);
        }
        if (home >= 0.0f) cv.fill(x + 14 + jr(home * (kGw - 4)), y + 1, 4, 9, kAmber, 255, 1);   // TEMP: where it goes when it is let go
    }
    Str<20> lab = c.label;
    upper(lab);
    const uint32_t labC = c.ro ? kDim : c.lock ? kLock : col;
    const int tw = plainTag(c) ? 0 : Canvas::measure(F::kDisplay600_16, c.tag.c_str(), kLs04);
    // LOCK, INFO or a page counter: the name on the left, the tag on the right. The name comes first: with no room for both the tag goes
    // (a lock's colour and an INFO's hatching say it too).
    if (tw && Canvas::measure(F::kDisplay600_16, lab.c_str(), kLs04) + kTagGap + tw <= kCapW - 2 * kTagPad) {
        cv.text(F::kDisplay600_16, x + kCapW - kTagPad, y + 7, c.tag.c_str(), c.lock ? kLock : c.costTag ? kAmber : kDim, Align::Right, kLs04, 0, a);
        cv.text(F::kDisplay600_16, x + kTagPad, y + 7, lab.c_str(), labC, Align::Left, kLs04, 0, a);
    } else {
        cv.text(F::kDisplay600_16, x + kCapW / 2, y + 7, lab.c_str(), labC, Align::Center, kLs04, kCapW - 16, a);
    }
    const uint32_t vc = c.warn ? kWarn : c.lock ? kLock : c.pend ? kAmber : c.ro ? kRoVal : kCapInk;
    Text val = c.value;
    if (c.warn) val.add(" !");   // too much, or as far as it goes; and `pend`, asked for and not taken yet: a sign as well as the colour
    else if (c.pend) val.clear(), val.add(GLYPH_NEXT " ").add(c.value.c_str());
    if (c.dest.empty()) {
        const bool wide = Canvas::measure(F::kMono600_18, val.c_str(), kLsVal) > kCapW - 14;   // a long name: in the narrower face
        if (wide) cv.text(F::kDisplay600_16, x + kCapW / 2, y + 26, val.c_str(), vc, Align::Center, 0, kCapW - 10, a);
        else cv.text(F::kMono600_18, x + kCapW / 2, y + 24, val.c_str(), vc, Align::Center, kLsVal, 0, a);
    } else {   // a step offset and the note it lands on, centred together
        Text sp = val;
        sp.ch(' ');
        const int vw = Canvas::measure(F::kMono600_18, sp.c_str(), kLsVal), dw = Canvas::measure(F::kMono600_18, c.dest.c_str(), kLsVal);
        int x0 = x + (kCapW - vw - dw) / 2;
        if (x0 < x + 6) x0 = x + 6;
        cv.text(F::kMono600_18, x0, y + 24, sp.c_str(), vc, Align::Left, kLsVal, kCapW - 12, a);
        const int rest = x + kCapW - 6 - (x0 + vw);
        cv.text(F::kMono600_18, x0 + vw, y + 24, c.dest.c_str(), acc, Align::Left, kLsVal, rest > 0 ? rest : 1, a);
    }
}

static void drawPill(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int& x0, int& x1);

// What is in play beside what is selected, on every page: a gesture that has landed is heard, so it is seen, until it is over. Both capsules are there
// only while they have something to say, outside the side capsules, so nothing else moves when they come.
constexpr int kMoreW = 60;
// The row's seats, the same on every page: the transport, the pill (the place's seat, then the lanes), the Ground and bar, the table's cards, the embers.
constexpr int kRowX = 16, kPillX = kRowX + kSideW + kSideGap, kHeadW = 288, kMoreGap = kSideGap / 2;   // (the transport's words start a tile in, so PLAY and STOP change two tiles and not three; the lanes stand where their marks straddle fewest)
static_assert(kPillX + kHeadW + cap::kLanes * 30 + 8 + kSideGap + kSideW + 2 * (kMoreGap + kMoreW) + kSideGap <= gfx::kWidth, "the row's seats fit the glass");   // count-ok: a lane mark's pitch
// The table's three places as small cards in the slots' colours; a card with a LIFE burns down a bar at a time. One that comes or lifts has the waiting mark.
static bool drawTableCap(Canvas& cv, const UiFrameState& f, int x) {
    constexpr int kW = 13, kH = 24, kBand = 6, kPitch = 17;
    bool any = false;
    for (int s = 0; s < kTableSlots; ++s) any = any || f.cards[s] || f.wait.card[s];
    if (!any) return false;
    capsule(cv, x, kSideY, kMoreW, kSideH, 0, 9);
    for (int s = 0; s < kTableSlots; ++s) {
        const int cx = x + (kMoreW - kTableSlots * kPitch + kPitch - kW) / 2 + s * kPitch, cy = kSideY + (kSideH - kH) / 2;
        const uint32_t c = slotColour((CardSlot)s);
        if (f.cards[s]) {
            cv.fill(cx, cy, kW, kH, mix(kCardStock, kDark, 70), 255, 2);
            const int left = f.cardLeft[s].life ? kH * f.cardLeft[s].bars / f.cardLeft[s].life : kH;
            cv.fill(cx, cy + kH - left, kW, left, kCardStock, 255, 2);
            cv.fill(cx, cy, kW, kBand, c, 255, 2);
        } else {
            cv.stroke(cx, cy, kW, kH, 1, mix(c, kDark, 110), false, 255, 2);
        }
        if (f.wait.card[s] || f.wait.lifts >> s & 1) waitMark(cv, f.wait, cx - 2, cy - 3, kW + 4, kH + 6, 4);
    }
    return true;
}
// Energy away from GROUND, as HOME's embers: FILL, SHIFT + FILL, or a Ground that rests higher or lower
static bool drawEmberCap(Canvas& cv, const UiFrameState& f, int x) {
    if (f.energy == EN_GROUND || f.energy >= cap::kRanks) return false;
    static constexpr uint8_t kHigh[] = {5, 9, 7, 10, 6, 8};   // of ten, an uneven bed
    static constexpr uint8_t kUp[cap::kRanks] = {6, 12, 18, 26};
    capsule(cv, x, kSideY, kMoreW, kSideH, 0, 9);
    int k = 0;
    for (const uint8_t e : kHigh) {
        const int h = kUp[f.energy] * e / 10;
        cv.fill(x + 7 + k++ * 8, kSideY + kSideH - 6 - h, 6, h, kHeat[f.energy], 255, 2);
    }
    return true;
}

// NEXT, right of the lanes and there only while something waits: what was asked for and has not come in, a token each (coming on filled, going off hollow),
// and under them how long: the beats to the bar line, the bars to the end of the Ground (or the song) it waits for. It has the row's free end, `room`
// wide; the table's cards and the embers leave it less, and then what does not fit is counted.
static void drawNext(Canvas& cv, const Ui& ui, const UiFrameState& f, int x, int room) {
    const WaitingView& w = f.wait;
    if (!w.shows(f.tp.nextPat)) return;
    struct Token { Str<12> t; uint32_t c; bool off; };
    constexpr int kMax = 3 + cap::kLanes + 2 * kTableSlots + cap::kWorldSlots, kTokenH = 18, kPadX = 14, kGap = 4;   // (the song, the Ground, the chord, then the rest)
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    Token tk[kMax];
    int n = 0;
    const auto add = [&](uint32_t c, bool off) -> Str<12>& { tk[n].c = c; tk[n].off = off; return tk[n++].t; };
    if (w.song) {
        Str<12>& t = add(kAmber, false);
        if (w.round) t.add("ROUND ").num(w.round);
        else t.add("SONG");
    }
    if (f.tp.nextPat >= 0) add(kAmber, false).ch('G').num(f.tp.nextPat + 1);
    if (w.chord >= 0) add(kAmber, false).add(kNumerals[w.chord]);
    for (int l = 0; l < cap::kLanes; ++l) if (w.mutes >> l & 1) add(kPartHex[l], ui.laneHeard(l)).num(l + 1);
    for (int s = 0; s < kTableSlots; ++s) {
        if (w.card[s]) add(slotColour((CardSlot)s), false);   // (no word: a small card)
        if (w.lifts >> s & 1) add(slotColour((CardSlot)s), true);
    }
    for (int s = 0; s < cap::kWorldSlots; ++s) if (w.worlds >> s & 1) add(kCapInk, false).ch((char)('A' + s));
    const auto wide = [&](int i) { if (!tk[i].t.n) return 12; const int m = Canvas::measure(F::kDisplay600_16, tk[i].t.c_str()) + 8; return m < 18 ? 18 : m; };
    int all = 0;
    for (int i = 0; i < n; ++i) all += wide(i) + kGap;
    const int word = Canvas::measure(F::kDisplay600_16, "NEXT", kLs02) + 8, in = room - 2 * kPadX;
    const bool named = word + all - kGap <= in;
    constexpr int kCount = 24;   // "+12"
    int shown = n, used = all - kGap;
    if (!named) while (shown && used > in) { --shown; used = kCount; for (int i = 0; i < shown; ++i) used += wide(i) + kGap; }
    int body = (named ? word : 0) + used;
    if (body < kSideW - 2 * kPadX) body = kSideW - 2 * kPadX;
    capsule(cv, x, kSideY, body + 2 * kPadX, kSideH, 0, kSideH / 2);
    int tx = x + kPadX;
    if (named) { cv.text(F::kDisplay600_16, tx, kSideY + 2, "NEXT", kAmber, Align::Left, kLs02); tx += word; }
    for (int i = 0; i < shown; ++i) {
        const int wd = wide(i);
        if (tk[i].off) cv.stroke(tx, kSideY + 3, wd, kTokenH, 2, tk[i].c, false, 255, 4);
        else cv.fill(tx, kSideY + 3, wd, kTokenH, tk[i].c, 255, 4);
        cv.text(F::kDisplay600_16, tx + wd / 2, kSideY + 2, tk[i].t.c_str(), tk[i].off ? tk[i].c : kDark, Align::Center);
        tx += wd + kGap;
    }
    if (shown < n) { Str<8> m; m.ch('+').num(n - shown); cv.text(F::kDisplay600_16, tx, kSideY + 2, m.c_str(), kAmber); }
    const int by = kSideY + kSideH - 11;
    int bx = x + kPadX;
    if (w.atBar() || w.bars <= 1) for (int b = 0, beats = cap::kStepsPerBar / cap::kStepsPerBeat; b < beats; ++b, bx += 14) cv.fill(bx, by, 11, 4, kAmber, b < beats - w.beats ? 60 : 255, 1);   // burnt down from the left, as the bar goes
    if (w.bars > 1) {
        Str<12> t;
        t.num(w.bars).add(" BARS");
        const int right = x + kPadX + body, tw = Canvas::measure(F::kMono400_16, t.c_str());
        if (right - tw >= bx) cv.text(F::kMono400_16, w.atBar() ? right : bx, kSideY + kSideH - 20, t.c_str(), kAmber, w.atBar() ? Align::Right : Align::Left);   // (no room beside the beats: its token is enough)
    }
}

// A song or a Round waits for its bar line: the fuse, along the top of every page, as long as what is left of the bar.
static void drawFuse(Canvas& cv, const UiFrameState& f) {
    if (f.moments.fuse < 0.0f) return;
    constexpr int kThick = 4;
    const int left = (int)(f.moments.fuse * (float)kWidth);
    cv.fill(0, 0, left, kThick, kAmber);
    cv.fill(left - 3, 0, 9, kThick + 2, kWhite, 255, 2);
    cv.fill(left + 6, 1, 12, 2, kAmber, 110);
}

static void drawFrame(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const TransportView& tp = f.tp;
    drawFuse(cv, f);
    if (ui.hushed()) return;
    int knobs = (int)(sizeof(f.cells) / sizeof(f.cells[0]));
    if (ui.onFinds()) knobs = ui.lastEvening() ? 0 : ui.onPorch() ? 1 : 2;   // count-ok: PLACE and FIND; the page has its hint where the next two would be
    if (ui.onKnock()) knobs = 0;   // (nothing to turn: the scene has the whole page)
    const bool bare = ui.mode() == Mode::Fx || (ui.mode() == Mode::Mixer && !ui.theatre()) || ui.onTable();   // FX, DECK's HAND and a page beside MIX have a capsule for each knob that does something, and no empty ones
    for (int i = 0; i < knobs; ++i) if (!bare || f.cells[i].label.n) drawCell(cv, f.cells[i], i, acc, f.active == i, f.home[i], f.live[i]);
    int x0 = 0, x1 = 0;
    drawPill(cv, ui, f, acc, x0, x1);
    // left of the pill, what plays: PLAY or STOP and the tempo heard (the Ground's own, the project's, or the clock's it follows; no such clock: that it
    // waits for one), the Ground and the bar (bar.beat; stopped: 1.1), and a red D-level badge on its corner while the CPU gives things up
    Str<16> bpm, at;
    bpm.add(tp.playing ? GLYPH_PLAY " " : GLYPH_STOP " ").num(tp.bpm);
    const int st = tp.shownStep > 0 ? tp.shownStep : 0, lx = kRowX;
    if (tp.waitsFor) at.add("ON ").add(tp.waitsFor);
    else at.ch('G').num(tp.pat + 1).ch(' ').num(st / cap::kStepsPerBar + 1).ch('.').num(st % cap::kStepsPerBar / cap::kStepsPerBeat + 1);
    sideCap(cv, lx, tp.waitsFor ? GLYPH_PLAY " WAITS" : bpm.c_str(), tp.waitsFor ? kAmber : tp.playing ? kGood : kCapMute, at.c_str(), tp.waitsFor ? kAmber : kCapInk);
    const int gx = x1 + kSideGap, more = gx + kSideW + kMoreGap;
    const bool table = drawTableCap(cv, f, more), embers = drawEmberCap(cv, f, more + kMoreW + kMoreGap);
    drawNext(cv, ui, f, gx, table ? kSideW : embers ? kSideW + kMoreGap + kMoreW : kWidth - kRowX - gx);
    if (f.degradeLevel > 0) {   // (on the transport's corner: it is the transport's news)
        Str<8> d;
        d.ch('D').num(f.degradeLevel);
        const int w = Canvas::measure(F::kDisplay600_16, d.c_str());
        cv.fill(lx - 4, kSideY - 8, w + 12, 20, kWarn, 255, 3);
        cv.text(F::kDisplay600_16, lx + 2, kSideY - 8, d.c_str(), 0x220e0a, Align::Left);
    }
}

// The key strip (design 11, HOME C), drawn as the frame's lane pill (U05): a capsule floating above the bottom capsules naming the place the lane keys act in, then a mark per
// lane key that says why the lane sounds or is silent. Shape is the source (a square for steps, a disc for Euclid, a bar for a world,
// a post for follow), lit is sounding, hollow is muted: the panel's lane keys have one-colour LEDs, so the screen says it.
static void laneMark(Canvas& cv, int cx, int cy, uint8_t source, uint32_t c, bool lit, bool muted) {
    int w = 12, h = 12, r = 2;
    if (source == SRC_EUCLID) r = 6;
    else if (source == SRC_WORLD) { w = 18; h = 6; r = 2; }
    else if (source == SRC_FOLLOW) { w = 6; h = 14; r = 1; }
    const int x = cx - w / 2, y = cy - h / 2;
    if (muted) cv.stroke(x, y, w, h, 2, mix(c, kScreenBg, 120), false, 255, r);
    else cv.fill(x, y, w, h, lit ? c : mix(c, kScreenBg, 150), 255, r);
}

// The pill, on every page (design 5's permanent line): the page's name (a lock open: where it is), the key's printed cap when the page isn't
// named for it (C1: EXCITE · FLT 1), the faces as dots (the arrows move them: design 11.2), then the ten lanes as marks with the selected one lit
// (shape = source, lit = sounding, hollow = muted or left out by a solo). REC writing the lane keys' steps (L9) says REC in place of the name. Returns its ends.
// What the place seat says, the first row that holds (hints-and-state; one table, so a page never argues with the footer):
//   1 REC armed or waiting for PLAY          4 KNOBS, GROUNDS: what a held key makes of the knobs or keys
//   2 a held key's job for the ten lane keys 5 LOCK: the step whose knobs these are
//   3 HAND, CHORDS, MOD: a held layer        6 the place: whose · the key's page · its face (· what the keys are, when not lanes)
// then what is on beside it: SONG n/m, KEYS, LIT, SOLO.
static void drawPill(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int& x0, int& x1) {
    const Ground& pat = ui.pattern();
    const Place pl = ui.place();
    Str<32> name, cap, sound, faceName;   // (the place's sentence: `name` is whose it is, `sound` the lane's sound, `cap` the page, `faceName` its face)
    Str<48> keys;
    bool placed = false;
    uint32_t nameC = acc;
    if (ui.stepRecording()) { name.add("REC"); nameC = kWarn; }   // the lane keys write steps (L9): the pill says so
    else if (ui.recWaits()) name.add("REC " GLYPH_DOT " PLAY STARTS IT");
    else if (ui.muteHeld()) name.add("MUTE " GLYPH_DOT " LANE KEYS");
    else if (ui.fxHeld()) name.add("THROW ").add(app::sendName(ui.project(), ui.shift())).add(" " GLYPH_DOT " LANE KEYS");
    else if (const char* verb = ui.verbName()) name.add(verb).add(" " GLYPH_DOT " LANE KEYS");
    else if (ui.handHeld()) name.add("HAND");                       // the lane keys are the hand's cards
    else if (ui.harmonyHeld()) name.add("CHORDS");                  // the lane keys are chords (H04b)
    else if (ui.modHeld()) name.add("MOD " GLYPH_DOT " TURN A KNOB");
    else if (ui.bigSteps()) name.add("KNOBS " GLYPH_DOT " BIG STEPS");
    else if (ui.deckHeld()) name.add("GROUNDS");                    // the lane keys type Grounds into the song (design 13.1)
    else if (ui.lockOpen()) { name.add("LOCK L").num(ui.lockLane() + 1).add(" S").num(ui.lockIdx() + 1); nameC = kLock; }
    else if (pl != Place::Count) {
        // The place, one sentence on every page (hints-and-state): whose it is, the key's page, its face. A lane's page leads with the lane and its sound,
        // the mix's half of a key with ALL in gold, HOME, WORLD and HARMONY with the Ground, the rest with SONG. `cap` holds the page and the face.
        const Place kp = ui.keyPlace();
        const ViewRow& row = viewOf(kp);
        const bool whole = ui.wholeMix();
        const bool lanes = kp == Place::Source || kp == Place::Step || kp == Place::Excite || kp == Place::Body || kp == Place::Colour || kp == Place::Fx || kp == Place::Mix || kp == Place::Movers || kp == Place::File;
        if (whole) { name.add("ALL"); nameC = MixPages::kEverything; }
        else if (lanes) { name.add("LANE ").num(ui.sel() + 1); nameC = kPartHex[ui.sel()]; }
        else if (kp == Place::Home || kp == Place::World || ui.onChords()) { name.add("GROUND ").num(f.tp.pat + 1); nameC = kCapInk; }
        else { name.add("SONG"); nameC = kCapInk; }
        placed = true;
        cap.add(GLYPH_DOT).add(ui.onChords() ? "HARMONY" : row.name);
        const char* const face = kp == Place::Step || ui.onChords() ? row.name : whole ? wholeFaceOf(kp, ui.face()).name : faceOf(kp, ui.project().sounds[ui.sel()].engine, ui.face()).name;
        const size_t keyLen = strlen(row.name);
        if (strcmp(face, row.name)) faceName.add(GLYPH_DOT).add(!strncmp(face, row.name, keyLen) && face[keyLen] == ' ' ? face + keyLen + 1 : face);   // (WORLD · A, not WORLD · WORLD A)
        if (lanes && !whole) {   // the lane's sound, as HOME's rows call it
            const Project& pj = ui.project();
            Text sn;
            if (samplerOf(pj, ui.sel())) page::sampleName(sn, ui, ui.sel());
            else sn.add(app::soundName(pj.sounds[ui.sel()].engine, pj.sounds[ui.sel()].preset, pj.sounds[ui.sel()].role));
            page::upper(sn);
            if (sn.n) sound.ch(' ').add(sn.c_str());
        }
        // STEP: what the lane keys do here (H04c; K5: every control says what it is): a KEY or CHORD lane's notes, a FREE lane's steps
        if (ui.onTable()) keys.add(GLYPH_DOT "KEYS: CARDS");   // DECK's HAND: the lane keys are the hand (design 13.2)
        if (ui.onChords()) keys.add(GLYPH_DOT "KEYS: CHORDS");   // HARMONY: the lane keys are chords (its shelf says whether a key writes or plays)
        if (pl == Place::Step) keys.add(GLYPH_DOT "KEYS: ").add(ui.noteKeys() ? "NOTES" : "STEPS");
    } else {
        name.add(kModeViews[(int)ui.mode()].name);
    }
    if (!keys.n && f.tp.playing && f.tp.songPlaying) {   // the song is playing, which slot, and of how many: 9/9 is where it ends (design 13.1). A take says REC on every page
        keys.add(ui.taking() ? GLYPH_DOT "REC SONG " : GLYPH_DOT "SONG ").num(f.tp.playRow + 1);
        if (ui.project().rowLen) keys.ch('/').num(ui.project().rowLen);   // (a song being made has no end yet)
    }
    const bool plays = ui.keysOn();   // KEYS: the lane and its octave, then the notes of the lane keys where the lanes stood
    if (plays && !ui.taking()) { keys.clear(); keys.add(ui.keysLatch() ? GLYPH_DOT "LIT L" : GLYPH_DOT "KEYS L").num(ui.sel() + 1).add(GLYPH_DOT "OCT ").num(app::floorDiv(ui.keyNote(0), 12) - 1); }
    else if (ui.litLane() >= 0 && !ui.taking()) keys.add(GLYPH_DOT "LIT L").num(ui.litLane() + 1);   // (they play on under every page: the dot puts them out)
    if (ui.soloing()) keys.add(GLYPH_DOT "SOLO");   // (on every page: it silences the other lanes until it is let go)
    const bool house = pl == Place::Step;   // (STEPS and NOTES)
    const int faces = house ? 2 : ui.faces() > 1 ? ui.faces() : 0, face = house ? ui.noteKeys() : ui.face();
    constexpr int kPitch = 30, kPad = 14, kDot = 12;
    const int nameW = Canvas::measure(F::kDisplay600_16, name.c_str(), kLs02);
    const int keysW = keys.n ? Canvas::measure(F::kDisplay600_16, keys.c_str(), kLs02) : 0;
    // the seat is full: the lane's sound is the first word to go, then the face's name (its dots still say which)
    const int restW = kPad + keysW + faces * kDot + (faces ? 6 : 0) + 8 + Canvas::measure(F::kDisplay600_16, cap.c_str(), kLs02);
    const int soundW = Canvas::measure(F::kDisplay600_16, sound.c_str(), kLs02), faceW = Canvas::measure(F::kDisplay600_16, faceName.c_str(), kLs02);
    if (restW + nameW + soundW + faceW <= kHeadW) { name.add(sound.c_str()); cap.add(faceName.c_str()); }
    else if (restW + nameW + faceW <= kHeadW) cap.add(faceName.c_str());
    else if (restW + nameW + soundW <= kHeadW) name.add(sound.c_str());
    else if (placed && restW + nameW > kHeadW) {   // (still full: the page and what the keys are stay, whose it is goes)
        Str<32> page;
        page.add(cap.c_str() + sizeof(GLYPH_DOT) - 1);
        name.clear();
        cap.clear();
        cap.add(page.c_str());
    }
    const int nameW2 = Canvas::measure(F::kDisplay600_16, name.c_str(), kLs02), capW = cap.n ? Canvas::measure(F::kDisplay600_16, cap.c_str(), kLs02) : 0;
    int marks = kLanes;
    // Seats (hints-and-state): the pill starts and ends at one x on every page, and the lanes stand at one x in it. The head is the place's
    // seat: its words are cut to it, never the other way round.
    int lanes0 = kPillX + kHeadW;
    if (ui.onFinds() && !ui.knocking()) {   // its lane keys are the places, or the place's things: fewer lamps, in the middle of the lanes' seat
        marks = ui.findsPage().onShore() ? (int)FindPlace::Count : kFindsAPlace;
        lanes0 += (kLanes - marks) * kPitch / 2;
    }
    x0 = kPillX;
    x1 = kPillX + kHeadW + kLanes * kPitch + 8;
    const int w = x1 - x0;
    const int y0 = kPillY;
    capsule(cv, x0, y0, w, kPillH, 0, kPillH / 2);
    if (ui.unsaved()) cv.fill(x0 + 5, y0 + kPillH / 2 - 3, 6, 6, kWarn, 255, 3);   // the song has edits no slot holds (in the margin: nothing else moves)
    int x = x0 + kPad;
    const int dots0 = x0 + kHeadW - 8 - faces * kDot, textEnd = dots0 - (faces ? 6 : 0);   // the faces' dots close the seat, at one x for a page's count
    cv.text(F::kDisplay600_16, x, y0 + 5, name.c_str(), nameC, Align::Left, kLs02, textEnd - x);
    x += nameW2;
    if (cap.n && x < textEnd) { cv.text(F::kDisplay600_16, x, y0 + 5, cap.c_str(), placed ? kCapInk : kCapMute, Align::Left, kLs02, textEnd - x); x += capW; }
    if (keys.n && x < textEnd) { cv.text(F::kDisplay600_16, x, y0 + 5, keys.c_str(), ui.taking() ? kWarn : kCapInk, Align::Left, kLs02, textEnd - x); x += keysW; }
    for (int k = 0; k < faces; ++k) {
        const int cx = dots0 + k * kDot + kDot / 2, cy = y0 + kPillH / 2;
        if (k == face) cv.fill(cx - 4, cy - 4, 8, 8, kCapInk, 255, 4);
        else cv.stroke(cx - 4, cy - 4, 8, 8, 1, kCapMute, false, 255, 4);
    }
    for (int k = 0; plays && k < marks; ++k) {
        const int cx = lanes0 + kPitch / 2 + k * kPitch, note = ui.keyHeard(k);
        const bool down = (ui.keysDown() | ui.keysLit()) >> k & 1, home = k == 0 || k == app::PlayKeys::kNotes - 1;
        const char* t = k == app::PlayKeys::kDown ? "\xE2\x88\x92" "8" : k == app::PlayKeys::kUp ? "+8" : note < 0 ? "" : app::spelt(note, ui.project());
        if (down) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, acc, 255, 4);
        if (ui.keysLit(true) >> k & 1) cv.fill(cx, y0 + kPillH - (down ? 7 : 5), kPitch / 2 - (down ? 6 : 2), 2, down ? kCapInk : acc);   // (lit, a semitone over it)
        cv.text(F::kDisplay600_16, cx, y0 + 5, t, down ? kScreenBg : home ? acc : k < app::PlayKeys::kNotes ? kCapInk : kCapMute, Align::Center, 0);
    }
    for (int li = 0; !plays && li < marks; ++li) {
        if (ui.onFinds() && !ui.knocking()) { findLamp(cv, ui, li, lanes0 + kPitch / 2 + li * kPitch, y0 + kPillH / 2, acc); continue; }
        const int cx = lanes0 + kPitch / 2 + li * kPitch, cy = y0 + kPillH / 2;
        if (li == ui.sel()) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, mix(kPartHex[li], kScreenBg, 41), 255, 4);
        laneMark(cv, cx, cy, pat.lanes[li].source, kPartHex[li], f.voices[li] > 0, !ui.laneHeard(li));
        if (ui.onChords() && app::Harmony::followOf(pat.lanes[li], ui.project().sounds[li].role) == app::Follow::Chord) cv.fill(cx - 7, y0 + kPillH - 5, 14, 2, kCapInk);   // HARMONY: under the lanes that play its chords
        for (int s = 0; s < cap::kSendSlots; ++s) {   // thrown: its echoes trail off, over the mark into slot A, under it into slot B
            if (!(f.thrown[s] >> li & 1)) continue;
            constexpr int kSize[] = {5, 4, 3, 2};
            int tx = cx - 11;
            for (const int d : kSize) { cv.fill(tx, (s ? y0 + kPillH - 6 : y0 + 5) - d / 2, d, d, kCapInk); tx += d + 3; }
        }
        if (f.wait.mutes >> li & 1) waitMark(cv, f.wait, cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, 4);
    }
}

// SHIFT held alone (C2, control clarity: the screen names the keys, no sticker, L10): the panel's two key blocks as they sit,
// each key with what is printed on it, what it is now (its page, or app/KeyMap.h nameOf) and, in amber, what SHIFT + it does on this page (KeyMap.h's SHIFT
// rows). The order inside a block is the board's (a trio, a 3x3, a trio, then the block's odd key, at the outer corner).
// `parts`: how many of its thirds are up, two columns of keys each
static void drawShiftMap(Canvas& cv, const Ui& ui, uint32_t acc, int parts) {
    using namespace app::keymap;
    static constexpr Key kLeft[] = {Key::Stop, Key::Play, Key::Rec, Key::Add, Key::Up, Key::Clear, Key::Left, Key::Ok, Key::Right,
                                    Key::Copy, Key::Down, Key::Paste, Key::Mute, Key::Fill, Key::StepK, Key::Spare};
    static constexpr Key kRight[] = {Key::File, Key::PartK, Key::Glob, Key::Osc1, Key::Osc2, Key::Sub, Key::Flt1, Key::Flt2, Key::Grit,
                                     Key::Amp, Key::ModK, Key::Mixer, Key::Lane, Key::Info, Key::SongK, Key::Shift};
    static_assert(sizeof(kLeft) == sizeof(kRight), "two blocks of the same shape");
    constexpr int kCols = 3, kCellW = 124, kCellH = 58, kPitchX = 132, kPitchY = 63, kTop = 62;
    const Place pl = ui.place();
    const Where here = whereAt(pl, ui.mapFace());
    const Key* const blocks[] = {kLeft, kRight};
    const int x0s[] = {48, kWidth - 48 - (kCols - 1) * kPitchX - kCellW};
    const int kEdge[app::kShiftMapParts + 1] = {0, x0s[0] + 2 * kPitchX - 4, x0s[1] + kPitchX - 4, kWidth};
    const int right = kEdge[parts];
    for (int i = 0; i < parts; ++i) cv.fill(kEdge[i], kTop - 4, kEdge[i + 1] - kEdge[i], kPillY - kTop, kScreenBg, 235);   // (one fill that grew would be sent again whole)
    const int perBlock = int(sizeof(kLeft) / sizeof(kLeft[0]));
    constexpr int kBlocks = int(sizeof(blocks) / sizeof(blocks[0]));
    for (int b = 0; b < kBlocks; ++b)
        for (int i = 0; i < perBlock; ++i) {
            const Key k = blocks[b][i];
            const int col = i < perBlock - 1 ? i % kCols : b == 0 ? 0 : kCols - 1, row = i / kCols;   // the odd key: the outer corner
            const int x = x0s[b] + col * kPitchX, y = kTop + row * kPitchY;
            if (x >= right) continue;
            const ViewRow* v = viewOfKey(k);
            const bool here_ = (v && v->place == pl) || k == Key::Shift;
            capsule(cv, x, y, kCellW, kCellH, here_ ? acc : 0);
            cv.text(F::kDisplay600_16, x + kCellW / 2, y + 1, capOf(k), kCapMute, Align::Center, kLs02, kCellW - 8);
            const char* name = v ? v->name : nameOn(k, here);
            const bool built = v ? v->built : true;
            cv.text(F::kDisplay600_16, x + kCellW / 2, y + 19, name ? name : "", built ? kCapInk : kDim, Align::Center, kLs02, kCellW - 8);
            if (const Brief* g = shiftRow(k, here)) cv.text(F::kDisplay600_16, x + kCellW / 2, y + 37, g->brief, kAmber, Align::Center, kLs02, kCellW - 8);
        }
}

// The scene's picture by night, under the pages behind it: the same pixels, every colour near the dark, so a page's lines and words read as on black.
const Backdrop* page::byNight(const Backdrop* bd) {
    static Backdrop night;
    if (!bd) return nullptr;
    const uint32_t hash = bd->hash * 16777619u + 1u;
    if (night.hash == hash) return &night;
    night = *bd;
    night.hash = hash;
    constexpr int kEvery = 61;   // bytes of the picture looked at: enough to tell a snow field from a night
    int sum = 0, n = 0;
    for (int i = 0; i < bd->w * bd->h / 2; i += kEvery, ++n) { const uint16_t c = bd->pal[bd->px[i] & 15]; sum += (c >> 11) * 2 + (c >> 5 & 63) * 2 + (c & 31); }   // its light, 0..219
    constexpr float kLeft = 100.0f, kDark = 45.0f;   // of 256: how much of a colour is left; less of a picture that is pale by day
    const float light = (float)sum / (float)(n ? n : 1);
    const int left = jr(light > kDark ? kLeft * sqrtf(kDark / light) : kLeft);
    for (uint16_t& c : night.pal) {   // nearest step of each, and green gives way only where it would be the strongest
        int r = ((c >> 11) * left + 128) >> 8, g = ((c >> 5 & 63) * left + 128) >> 8, b = ((c & 31) * left + 128) >> 8;
        const int top = 2 * (r > b ? r : b);
        const bool leaves = (c >> 5 & 63) > 2 * ((c & 31) > (c >> 11) ? (c & 31) : (c >> 11)) + 2;
        if (g > top && !leaves) g = top;
        c = (uint16_t)(r << 11 | g << 5 | b);
    }
    return &night;
}

// Our own shore late at night, under the pages that are the player's own and no scene's: HOME, the cards, the song, the sounds, HARMONY. The knock's
// picture (tools/art/evening.py) in sixteen colours of its own: only outlines are left of what is near, so words and rows read as on a plain ground.
constexpr uint32_t kNearShore = 0x0a0c20;
static const Backdrop* shoreByNight() {
    static Backdrop night;
    const Backdrop* const bd = views::backdropOf(core::unit::Evening);
    if (!bd) return nullptr;
    const uint32_t hash = bd->hash * 16777619u + 3u;
    if (night.hash == hash) return &night;
    static constexpr uint32_t kNight[kBackdropColours] = {0x060818, 0x080a1a, 0x0a0c20, kNearShore, 0x0d1028, 0x0c1328, 0x131534, 0x11142e,
                                                          0x0f182f, 0x151632, 0x1a1836, 0x161734, 0x171c38, 0x1c1a38, 0x1e1b3a, page::kShoreLight};   // dark to light, as the file has them
    night = *bd;
    night.hash = hash;
    for (int i = 0; i < kBackdropColours; ++i) night.pal[i] = rgb565(kNight[i]);
    return &night;
}

// Nobody is out and no window is lit, and a dark window would say that nobody lives there: woods stand before the far house, the lighthouse and the village.
static void drawWoods(Canvas& cv) {
    using scenes::kPx;
    struct At { uint8_t x, top, foot; };   // art px, x in twos
    static constexpr At kWoods[] = {{70, 85, 89}, {74, 78, 89}, {78, 77, 89}, {82, 85, 89}, {85, 86, 89}, {90, 77, 91}, {94, 68, 94}, {97, 59, 94}, {103, 56, 94}, {117, 54, 97},
                                    {127, 49, 101}, {137, 46, 107}, {145, 44, 114}, {153, 41, 122}, {160, 39, 129}};
    static constexpr uint8_t kPines[] = {0, 1, 3, 5, 3, 1, 0, 2, 4, 2, 0, 1, 2, 4, 6, 4, 2, 0, 1, 3, 1};
    constexpr int kFirst = 2 * kWoods[0].x, kCols = kWidth / kPx - kFirst;
    int at = 0;
    for (int i = 0; i < kCols; ++i) {
        const int x = kFirst + i;
        while (x >= 2 * kWoods[at + 1].x) ++at;
        const At &a = kWoods[at], &b = kWoods[at + 1];
        const int past = x - 2 * a.x, wide = 2 * (b.x - a.x), foot = a.foot + (b.foot - a.foot) * past / wide;
        const int top = a.top + (b.top - a.top) * past / wide - kPines[i % (int)sizeof kPines];
        gColumns.a[i] = (int16_t)(kPx * (top < foot ? top : foot));
        gColumns.b[i] = (int16_t)(kPx * foot);
        gColumns.pick[i] = 0;
    }
    cv.columns(kFirst * kPx, gColumns.a, gColumns.b, gColumns.pick, kCols, kNearShore, kNearShore, kPx);
}

void page::coverWithShore(Canvas& cv, int top, int foot) {
    using scenes::kPx;
    const Backdrop* const bd = shoreByNight();
    if (!bd) { cv.fill(0, top, kWidth, foot - top, kScreenBg); return; }
    cv.pushClip(0, top, kWidth, foot - top);
    cv.picture(0, top / kPx * kPx, bd->w, (foot - 1) / kPx - top / kPx + 1, *bd, 0, top / kPx, kPx);
    drawWoods(cv);
    cv.popClip();
}

// The still picture under a page, or null (none on the card, or a page that is a board of its own): the first pages of an engine and of an effect
// stand in their scene, and what belongs to a scene stands in it by night: an engine's further pages, its COLOUR, a lane a world plays, a take.
static const Backdrop* sceneBackdrop(const Ui& ui) {
    using page::byNight;
    if (ui.mode() == Mode::Fx) return page::slotBackdrop(ui);
    if (ui.mode() == Mode::Mixer) return page::mixBackdrop(ui);
    if (ui.onKnock()) return evening(views::backdropOf(core::unit::Evening), ui.hour());
    if (ui.onFinds()) return page::findsBackdrop(ui);
    if (ui.mode() == Mode::Step) return page::houseBackdrop();
    if (ui.mode() == Mode::Info && ui.face() == 0) return views::backdropOf(core::unit::Jetty);   // HARMONY
    if (ui.mode() == Mode::Movers) return views::backdropOf(core::unit::Movers);
    if (ui.mode() == Mode::Record) return byNight(views::backdropOf(core::unit::Sampler));   // a take is a sample to be
    if (ui.mode() == Mode::Source) {
        const Backdrop* const world = ui.lane().source == SRC_WORLD && ui.face() == SourceMode::SOURCE ? views::backdropOf(ui.worldSetup(ui.lane().world).type) : nullptr;
        return world ? byNight(world) : views::backdropOf(core::unit::Transport);   // the stones' meadow: a lane that plays by itself, and NOTES
    }
    if (ui.mode() == Mode::Step) return nullptr;
    if (ui.mode() != Mode::Sound) return shoreByNight();
    const core::UnitId engine = ui.project().sounds[ui.part()].engine;
    const Backdrop* const bd = views::backdropOf(engine);
    if (engine == core::unit::Sampler && samplerScene(ui.page())) return bd;
    int n = 0;
    const engines::PageDef* pages = enginePages(engine, &n);
    const int at = enginePageOf(ui.page());
    return ui.page() >= kFaceEngine && at < n && hasScene(engine, pages[at]) ? bd : byNight(bd);
}

// The toast: centred, 100 px above the bottom, over the frame the canvas holds, in place of the one that was there.
void drawToast(Canvas& cv, const Ui& ui) {
    cv.backToUnder();
    const char* msg = ui.toast();
    if (!msg) return;
    Str<96> m;
    m.add(msg);
    upper(m);
    const int w = Canvas::measure(F::kDisplay600_16, m.c_str(), kLs10), bw = w + 32;
    int bx = 480 - bw / 2 > 4 ? 480 - bw / 2 : 4;
    // 100 px above the bottom, except where that sits on what is being worked on: STEP and the sound pages put it under the top bar (their data starts lower
    // or is a picture), PLAY on the half of the grid the selected lane is not in. By the evening
    // water it is in the sky: you and Fern sit where it would be
    const Mode md = ui.mode();
    const bool cards = ui.handHeld() || ui.onTable();   // over the table: the cards and their numbers stay clear
    const bool roof = md == Mode::Step;   // (over the house's rooms it would hide a lane)
    if (roof) {   // over the two dormers the bar on show is not one of
        constexpr int kLeft = 393, kRight = 753;   // their middles (gfx/pages/House.cpp)
        bx = (ui.stepPage() / 2 < 2 ? kRight : kLeft) - bw / 2;   // count-ok: two halves a bar, two bars a side
        bx = bx < 4 ? 4 : bx > kWidth - 4 - bw ? kWidth - 4 - bw : bx;
    }
    const int ty = cards || roof ? kCapTopY + kCapH - 1 : (md == Mode::Sound || (md == Mode::Play && ui.sel() >= 5) || ui.onKnock() || ui.onFinds()) ? 96 : 403;
    cv.fill(bx, ty, bw < kWidth - 8 ? bw : kWidth - 8, 37, accent(ui), 255, 4);
    cv.text(F::kDisplay600_16, bx + 16, ty + 8, m.c_str(), kDark, Align::Left, kLs10, kWidth - 8 - 32);
}

void drawScreen(Canvas& cv, const Ui& ui) {
    alignas(UiFrameState) static uint8_t room[sizeof(UiFrameState)];   // not on the stack, which every page goes on from here (tools/stack_check.py)
    UiFrameState& f = *new (room) UiFrameState;   // what the interrupt moves, copied once: every part of this frame agrees
    static_assert(std::is_trivially_destructible<UiFrameState>::value, "nobody destroys it");
    ui.frame(f);
    if (f.uncoverWay && cv.heldFor(f.uncoverId)) {
        uncover(cv, f);
        drawToast(cv, ui);
        return;
    }
    const uint32_t acc = accent(ui);
    const Backdrop* const scene = sceneBackdrop(ui);
    if (ui.mode() == Mode::World) {   // a C4 view (views/View.h): its copy, then its backdrop and scene full-bleed
        alignas(8) static uint8_t st[cap::kViewStateBytes];
        const views::ViewDesc& v = views::kWorld;
        v.frame(ui, st);
        const Backdrop* bd = v.backdrop(st);
        if (emptySlot(ui)) bd = emptyBackdrop();
        if (bd) cv.begin(*bd);
        else cv.begin(kScreenBg);
        uncover(cv, f);
        drawFarLamp(cv, bd, ui.farLamp());
        v.draw(cv, st, views::Rect{0, 0, kWidth, kHeight});   // edge to edge: the frame's capsules float over it
        if (emptySlot(ui)) drawEmpty(cv, ui, f);
        openEdge(cv, acc);
        drawMoments(cv, f, true);
    } else if (scene) {
        cv.begin(*scene);
        if (scene == shoreByNight()) drawWoods(cv);
        if (ui.mode() == Mode::Fx || ui.mode() == Mode::Mixer || ui.mode() == Mode::Movers) uncover(cv, f);
        drawFarLamp(cv, scene, ui.farLamp());
    } else {
        cv.begin(kScreenBg);
    }
    const int top = ui.mode() == Mode::Play ? kCapTopY + kCapH + 2 : scene || ui.mode() == Mode::World || ui.onKnock() || (ui.mode() == Mode::Info && ui.face() == 0) ? 0 : kMainTop;   // HOME's embers burn between the knobs and the rows; a scene goes edge to edge, as a world's; HARMONY writes its top line there with its picture or without (a card older than its firmware)
    cv.pushClip(0, top, kWidth, kMainTop + kMainH - top);
    kModeViews[(int)ui.mode()].draw(cv, ui, f, acc);
    cv.popClip();
    if (ui.mode() == Mode::Play) drawMoments(cv, f, false);
    if (ui.mode() == Mode::World) drawWorldLanes(cv, ui);
    if (f.hand) drawHand(cv, ui, f, acc);
    else if (f.shiftMap) drawShiftMap(cv, ui, acc, f.shiftMap);
    drawFrame(cv, ui, f, acc);
    cv.keepUnder();
    if (f.uncoverWay) cv.hold(f.uncoverId);
    drawToast(cv, ui);
}

}  // namespace gfx
