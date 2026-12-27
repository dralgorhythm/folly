#include "core/PictureId.h"
#include "core/capacity/Screen.h"
#include "gfx/Screen.h"

#include <new>
#include <type_traits>

#include "app/Harmony.h"
#include "app/KeyMap.h"
#include "gfx/Frost.h"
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
    if (!w.listing() && !w.choosing()) return;
    const names::Lit lit = names::pick(cv, acc, w.choices(), [&](int i) { return w.choiceName(i); });
    if ((f.wait.into | f.wait.outOf) >> ui.sel() & 1 || f.wait.worlds >> w.slot() & 1) waitMark(cv, f.wait, lit.x - 3, names::kTopY - 1, lit.w + 6, names::kLine + 3, 6);   // what played before it plays on to the bar line
    if (w.choosing()) names::level(cv, acc);
}

// While STEPS or RANGE turns, where the lanes' note stands: a bar of the lane. Below, its own steps, dim while they rest. Over them, where the World
// may play: everywhere, on the steps alone or in their gaps, and as far up and down as RANGE lets its notes go.
static void drawWeave(Canvas& cv, const Ui& ui) {
    constexpr int kX = 15, kY = 90, kEach = 12, kW = 9, kMid = kY + 21, kFar = 15, kStepsY = kY + 42;
    static constexpr int8_t kWay[] = {0, 3, -2, 4, -4, 1, -3, 2};   // eighths of the way, as a World's notes wander
    const LaneHead& own = ui.lane();
    const bool heard = own.combine != COMB_WORLD;
    cv.fill(kX, kY, cap::kStepsPerBar * kEach + 15, 57, 0x0c0e18, 170, 6);
    for (int i = 0; i < cap::kStepsPerBar; ++i) {
        const int x = kX + 9 + i * kEach;
        const bool on = own.len && i < own.len && stepPlays(ui.pattern(), ui.sel(), i, false);
        if (on) cv.fill(x, kStepsY, kW, 6, kPartHex[ui.sel()], heard ? 255 : 90);
        else cv.fill(x, kStepsY + 2, kW, 2, kCapInk, 50);
        const bool open = own.combine == COMB_AGREE ? on : own.combine == COMB_STEPS_SILENCE ? !on : true;
        if (open) cv.fill(x, art::snap(kMid - kWay[i % 8] * kFar * own.range / (4 * lim::kRange.hi)), kW, 3, 0xf0c060);   // count-ok: kWay's
    }
}

// Whose the World on show is: a note at the top while it plays, clear of what moves on the ground of the scene. Under the scene, how several lanes go in at
// once, for a hand that needs it: the song is stopped, or the lane picked is not in it
static void drawWorldLanes(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const int slot = ui.worldPage().slot();
    if (emptySlot(ui)) { Text none; none.add("NO WORLD HERE YET: TURN LANE ").num(ui.sel() + 1).add(" IN"); page::footer(cv, none.c_str()); return; }
    Text who;
    int n = 0;
    for (int i = 0; i < kLanes; ++i) n += worldOfLane(ui.pattern().lanes[i]) == slot;
    who.add(n == 0 ? "NO LANE YET" : n == 1 ? "LANE" : "LANES");
    for (int i = 0; i < kLanes; ++i) if (worldOfLane(ui.pattern().lanes[i]) == slot) who.ch(' ').num(i + 1);
    const WorldSetup& w = ui.pattern().worlds[slot];
    if (const worlds::WorldDesc* const d = worlds::find(w.type); n && d && d->ear == worlds::Ear::Needs && w.hear >= kLanes) who.add(GLYPH_DOT "HEARS NOTHING");   // (so it is silent)
    if (ui.lane().rests && worldOfLane(ui.lane()) == slot) who.add(GLYPH_DOT "THIN ").num(ui.lane().rests).ch('%');   // (HOME's: some of its hits rest)
    const bool in = worldOfLane(ui.lane()) == slot, turns = f.active == 2 || f.active == 3;   // count-ok: STEPS and RANGE, on the page's own level
    if (!ui.worldPage().choosing()) {
        if (turns && in && ui.lane().over) drawWeave(cv, ui);
        else page::note(cv, who.c_str());
    }
    if (ui.doorsHere()) {
        Text keys;
        if (ui.keysAre() == KeysAre::Doors) keys.add("KEYS ARE DOORS" GLYPH_DOT "+ \xE2\x88\x92 NEXT LANE");
        else keys.add(app::keymap::capOf(Key::Shift)).add(" + ").add(app::keymap::capOf(Key::Osc1)).add(": KEYS ARE DOORS");
        page::footer(cv, keys.c_str());
        return;
    }
    if (ui.transport().playing && in) return;
    Text how;
    how.add("HOLD ").add(app::keymap::capOf(Key::Osc1)).add(" AND TAP LANES");
    page::footer(cv, how.c_str());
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
    const auto wide = [](const char* s) { return Canvas::measure(F::kDisplay600_16, s, kLs04); };
    const int name = wide(lab.c_str()), room = kCapW - 2 * kTagPad - kTagGap;
    const char* tag = c.tag.c_str();
    if (c.costTag && name + wide(tag) > room) tag = GLYPH_KNOB;   // (no room for what the knob key has there: that it has something)
    const int tw = plainTag(c) ? 0 : wide(tag);
    // LOCK, INFO or a page counter: the name on the left, the tag on the right. The name comes first: with no room for both the tag goes
    // (a lock's colour and an INFO's hatching say it too).
    if (tw && name + tw <= room) {
        cv.text(F::kDisplay600_16, x + kCapW - kTagPad, y + 7, tag, c.lock ? kLock : c.costTag ? kCapInk : kDim, Align::Right, kLs04, 0, a);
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
// and under them how long: the beats to the bar line, or the bars to the end of the Ground (or the song) it waits for. What comes at one time stands
// together over that time: first a song or a Round, which changes the most, then the bar line's, then the Ground that waits longer. It has the row's free
// end, `room` wide; the table's cards and the embers leave it less, and then what does not fit is counted, but never the song.
static void drawNext(Canvas& cv, const Ui& ui, const UiFrameState& f, int x, int room) {
    const WaitingView& w = f.wait;
    if (!w.any()) return;
    // `bars`: how long it waits, 0: to the bar line. `leaves`: how soon it goes when there is no room: a mute has its ring on the lanes, a card its place on
    // the table, a chord and the Ground nothing but this. `bare`: the count of what has gone
    enum Leaves : uint8_t { Never, Last, Late, Soon, First };
    struct Token { Str<20> t; uint32_t c; uint8_t bars; Leaves leaves; bool off, bare, on; };
    constexpr int kMax = 4 + 2 * cap::kLanes + 2 * kTableSlots + cap::kWorldSlots, kTokenH = 18, kPadX = 14, kGap = 4, kApart = 6;   // (the song, the Ground, the chord, the count, then the rest)
    constexpr int kBeats = cap::kStepsPerBar / cap::kStepsPerBeat, kBeatsW = kBeats * 14 - 3, kBeatsLeast = kBeats * 5 - 1;
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    Token tk[kMax];
    int n = 0;
    const auto add = [&](uint32_t c, bool off, Leaves leaves, uint8_t bars = 0) -> Str<20>& {
        Token& t = tk[n++];
        t.c = c; t.bars = bars; t.leaves = leaves; t.off = off; t.bare = false; t.on = true;
        return t.t;
    };
    if (w.song) {
        Str<20>& t = add(kAmber, false, Never, w.songBars);
        if (w.round) t.add("ROUND ").num(w.round);
        else t.add(w.name && *w.name ? w.name : "SONG");
    }
    const auto ground = [&] { add(kAmber, false, Last, w.groundBars).ch('G').num(w.ground + 1); };
    if (w.ground >= 0 && !w.groundBars) ground();
    if (w.chord >= 0) add(kAmber, false, Late).add(kNumerals[w.chord]);
    for (int l = 0; l < cap::kLanes; ++l) if (w.mutes >> l & 1) add(kPartHex[l], ui.laneHeard(l), First).num(l + 1);
    const auto seats = [&](uint16_t lanes, uint8_t bars) {   // (in or out of a World)
        for (int l = 0; l < cap::kLanes; ++l) if (lanes >> l & 1) add(kPartHex[l], w.outOf >> l & 1, First, bars).num(l + 1).add(w.into >> l & 1 ? " IN" : " OUT");
    };
    seats((w.into | w.outOf) & ~w.late, 0);
    for (int s = 0; s < kTableSlots; ++s) {
        if (w.card[s]) add(slotColour((CardSlot)s), false, Soon);   // (no word: a small card)
        if (w.lifts >> s & 1) add(slotColour((CardSlot)s), true, Soon);
    }
    for (int s = 0; s < cap::kWorldSlots; ++s) if (w.worlds >> s & 1) { const worlds::WorldDesc* const d = worlds::find(ui.worldSetup(s).type); if (d) add(kCapInk, false, Soon).upper(d->name); }   // (a World that takes another's place)
    const int count = n;   // it stands at the end of the bar line's, whose it counts
    add(kAmber, false, Never);
    tk[count].bare = true;
    tk[count].on = false;
    seats(w.late, 2);
    if (w.ground >= 0 && w.groundBars) ground();
    bool brief = false;   // the bars as a number alone
    const auto wide = [&](int i) {
        if (!tk[i].t.n) return 12;
        const int m = Canvas::measure(F::kDisplay600_16, tk[i].t.c_str()) + (tk[i].bare ? 0 : 8);
        return m < 18 && !tk[i].bare ? 18 : m;
    };
    const auto barsText = [&](int bars) { Str<12> t; t.num(bars); if (!brief) t.add(" BARS"); return t; };
    // the tokens from `i` that come at one time: where the next ones start, and how wide they are with their time under them
    struct Group { int end, w; };
    const auto group = [&](int i) {
        const int from = i, bars = tk[i].bars;
        int tokens = -kGap;
        for (; i < n && (!tk[i].on || tk[i].bars == bars); ++i) if (tk[i].on) tokens += wide(i) + kGap;
        bool others = false;
        for (int k = 0; k < n; ++k) others = others || (tk[k].on && (k < from || k >= i));
        const int under = bars ? Canvas::measure(F::kMono400_16, barsText(bars).c_str()) : others ? kBeatsLeast : kBeatsW;   // (beats that others stand beside are no wider than what they are for)
        return Group{i, tokens > under ? tokens : under};
    };
    const auto next = [&](int i) { while (i < n && !tk[i].on) ++i; return i; };
    const auto row = [&] { int all = -kApart; for (int i = next(0); i < n;) { const Group g = group(i); all += g.w + kApart; i = next(g.end); } return all; };
    const int word = Canvas::measure(F::kDisplay600_16, "NEXT", kLs02) + 8, in = room - 2 * kPadX + 4;   // (a last letter may stand a little into the round end)
    if (w.song && row() > in) { tk[0].t.clear(); tk[0].t.add("SONG"); }   // (its name, or the Round's number, only where there is room for it)
    for (int gone = 0; row() > in;) {
        int worst = -1;
        for (int i = 0; i < n; ++i) if (tk[i].on && !tk[i].bare && (worst < 0 || tk[i].leaves >= tk[worst].leaves)) worst = i;
        if (tk[worst].leaves < Soon) {   // what is left has no other sign: the count goes, then the word BARS, before any of it
            if (tk[count].on) { tk[count].on = false; continue; }
            if (!brief) { brief = true; continue; }
        }
        if (tk[worst].leaves == Never) break;
        tk[worst].on = false;
        tk[count].on = !brief;
        tk[count].t.clear();
        tk[count].t.ch('+').num(++gone);
    }
    const bool named = word + row() <= in;
    int body = (named ? word : 0) + row();
    if (body < kSideW - 2 * kPadX) body = kSideW - 2 * kPadX;
    capsule(cv, x, kSideY, body + 2 * kPadX < room ? body + 2 * kPadX : room, kSideH, 0, kSideH / 2);
    int gx = x + kPadX;
    if (named) { cv.text(F::kDisplay600_16, gx, kSideY + 2, "NEXT", kAmber, Align::Left, kLs02); gx += word; }
    for (int i = next(0); i < n; i = next(i)) {
        const Group g = group(i);
        const int bars = tk[i].bars;
        for (int tx = gx; i < g.end; ++i) {
            if (!tk[i].on) continue;
            const int wd = wide(i);
            if (tk[i].bare) cv.text(F::kDisplay600_16, tx, kSideY + 2, tk[i].t.c_str(), tk[i].c);
            else {
                if (tk[i].off) cv.stroke(tx, kSideY + 3, wd, kTokenH, 2, tk[i].c, false, 255, 4);
                else cv.fill(tx, kSideY + 3, wd, kTokenH, tk[i].c, 255, 4);
                cv.text(F::kDisplay600_16, tx + wd / 2, kSideY + 2, tk[i].t.c_str(), tk[i].off ? tk[i].c : kDark, Align::Center);
            }
            tx += wd + kGap;
        }
        if (bars) cv.text(F::kMono400_16, gx, kSideY + kSideH - 20, barsText(bars).c_str(), kAmber);
        else {   // burnt down from the left, as the bar goes
            const int pitch = ((g.w < kBeatsW ? g.w : kBeatsW) + 3) / kBeats;
            for (int b = 0; b < kBeats; ++b) cv.fill(gx + b * pitch, kSideY + kSideH - 11, pitch - (pitch > 8 ? 3 : 1), 4, kAmber, b < kBeats - w.beats ? 60 : 255, 1);
        }
        gx += g.w + kApart;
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

// The knobs that have a capsule on this page, a bit each
constexpr int kCells = (int)(sizeof(UiFrameState::cells) / sizeof(UiFrameState::cells[0]));
static uint8_t capsulesOf(const Ui& ui, const UiFrameState& f) {
    static_assert(kCells <= 8, "a bit each");
    if (ui.hushed()) return 0;
    int knobs = kCells;
    if (ui.onFinds()) knobs = ui.lastEvening() ? 0 : ui.onPorch() ? 1 : 2;   // count-ok: PLACE and FIND; the page has its hint where the next two would be
    if (ui.onCredits()) knobs = 1;   // count-ok: THANKS
    if (ui.onKnock()) knobs = 0;   // (nothing to turn: the scene has the whole page)
    const bool bare = ui.mode() == Mode::Fx || (ui.mode() == Mode::Mixer && !ui.theatre()) || ui.onTable();   // FX, DECK's HAND and a page beside MIX have a capsule for each knob that does something, and no empty ones
    uint8_t has = 0;
    for (int i = 0; i < knobs; ++i) if (!bare || f.cells[i].label.n) has |= (uint8_t)(1u << i);
    return has;
}

static void drawFrame(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const TransportView& tp = f.tp;
    drawFuse(cv, f);
    if (ui.hushed()) return;
    const uint8_t has = capsulesOf(ui, f);
    for (int i = 0; i < kCells; ++i) if (has >> i & 1) drawCell(cv, f.cells[i], i, acc, f.active == i, f.home[i], f.live[i]);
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

// REC in the place seat: red and filled where a lane key writes (over the song on every page: that take is of the whole panel), an outline that says
// NO REC on a page where it does not, amber while it waits for PLAY.
struct Mark { const char* word = nullptr; uint32_t c = 0; bool filled = false; };
static Mark recMark(const Ui& ui) {
    if (ui.recWaits()) return {"REC " GLYPH_PLAY, kAmber, false};
    if (!ui.stepRecording() && !ui.taking()) return {};
    return ui.taking() || ui.recWritesHere() ? Mark{"REC", kWarn, true} : Mark{"NO REC", kCapMute, false};
}

// The pill, on every page (design 5's permanent line): the page's name (a lock open: where it is), the key's printed cap when the page isn't
// named for it (C1: EXCITE · FLT 1), the faces as dots (the arrows move them: design 11.2), then the ten lanes as marks with the selected one lit
// (shape = source, lit = sounding, hollow = muted). Returns its ends.
// What the place seat says, the first row that holds (hints-and-state; one table, so a page never argues with the footer):
//   0 a message (drawToast)
//   1 a held key's job for the ten lane keys 4 LOCK: the step whose knobs these are
//   2 HAND, CHORDS, MOD: a held layer        5 the place: whose · the key's page · its face (· what the keys are, when not lanes)
//   3 KNOBS, GROUNDS: what a held key makes of the knobs or keys
// then what is on beside it: SONG n/m, KEYS, LIT. REC, TEMP and FILL stand before all of it as marks and hide none of it.
static void drawPill(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int& x0, int& x1) {
    const Ground& pat = ui.pattern();
    const Place pl = ui.place();
    // The seat's words, in the order they stand. The seat is one width: rank 0 is always there, and the others come in by rank while there is room
    struct Part { const char* t; uint8_t rank; bool own, dot, glue; int8_t with; int w; };   // `own`: in its owner's colour; `dot`: a dot before it; `glue`: none after it; `with`: only beside this one
    enum Rank : uint8_t { Always, First, Whose, Count, Face, Word, SoundName, Ranks };
    constexpr int kSeatWords = 10;
    Part parts[kSeatWords];
    int n = 0;
    const auto add = [&](const char* t, Rank rank, bool own = false, bool dot = true, bool glue = false, int with = -1) {
        parts[n++] = {t, rank, own, dot, glue, (int8_t)with, Canvas::measure(F::kDisplay600_16, t, kLs02)};
    };
    Str<32> name, sound, playing, count, lit;
    Str<16> taken;
    bool what = false;   // it says what the lane keys are
    uint32_t nameC = acc;
    const auto job = [&](const char* t, const char* how = nullptr) { add(t, Always, true); if (how) add(how, First, true); };   // a held key's: what it is, and what to press
    if (ui.everybody()) { nameC = MixPages::kEverything; job("ALL", "KEYS PICK A LANE"); }
    else if (ui.muteHeld()) job("MUTE", "LANE KEYS");
    else if (ui.fxHeld()) { name.add("THROW ").add(app::sendName(ui.project(), 0)); job(name.c_str(), "LANE KEYS"); }
    else if (const char* verb = ui.verbName()) {   // the lane a tap is for, and what three bars would give it instead
        job(name.add(verb).add(" LANE ").num(ui.sel() + 1).c_str());
        if (const char* const marks = ui.verbMarks()) add(taken.add(GLYPH_OK " ").add(marks).c_str(), First, true);
        add("LANE KEYS", Word, true);
    }
    else if (ui.handHeld()) job("HAND");                       // the lane keys are the hand's cards
    else if (ui.harmonyHeld()) job("CHORDS");                  // the lane keys are chords (H04b)
    else if (ui.modHeld()) job("MOD", "TURN A KNOB");
    else if (ui.bigSteps()) job(app::SoundMode::onExcite(ui) ? "TOP LEFT: TYPE" : "KNOBS", "BIG STEPS");
    else if (ui.deckHeld()) job("GROUNDS");                    // the lane keys type Grounds into the song (design 13.1)
    else if (ui.lockOpen()) { name.add("LOCK L").num(ui.lockLane() + 1).add(" S").num(ui.lockIdx() + 1); nameC = kLock; job(name.c_str()); }
    else if (pl != Place::Count) {
        // The place, one sentence on every page (hints-and-state): whose it is, the key's page, its face. A lane's page leads with the lane and its sound,
        // the mix's half of a key with ALL in gold, HOME, WORLD and HARMONY with the Ground, the rest with SONG.
        const Place kp = ui.keyPlace();
        const ViewRow& row = viewOf(kp);
        const bool whole = ui.wholeMix();
        const bool lanes = kp == Place::Notes || kp == Place::Step || kp == Place::Excite || kp == Place::Body || kp == Place::Colour || kp == Place::Fx || kp == Place::Mix || kp == Place::Movers || kp == Place::File || ui.onLanes();
        Rank who = Whose;
        if (whole) { name.add("ALL"); nameC = MixPages::kEverything; }
        else if (lanes) { name.add("LANE ").num(ui.sel() + 1); nameC = kPartHex[ui.sel()]; }
        else if (kp == Place::Home || kp == Place::World || ui.onChords()) { name.add("GROUND ").num(f.tp.pat + 1); nameC = kCapInk; if (kp == Place::Home) who = Word; }   // (between HOME's arrows it stands again: a song's slot goes before it)
        else { name.add(ui.onWires() ? "FOLLY" : "SONG"); nameC = kCapInk; who = Word; }   // (the page's own face says more)
        const char* const face = ui.onChords() ? row.name : whole ? wholeFaceOf(kp, ui.face()).name : faceOf(kp, ui.project().sounds[ui.sel()].engine, ui.face()).name;
        if (strcmp(name.c_str(), face)) add(name.c_str(), who, true);   // (DECK · SONG, not SONG · DECK · SONG)
        if (lanes && !whole) {   // the lane's sound, as HOME's rows call it
            const Project& pj = ui.project();
            Text sn;
            if (samplerOf(pj, ui.sel())) page::sampleName(sn, ui, ui.sel());
            else sn.add(app::soundName(pj.sounds[ui.sel()].engine, pj.sounds[ui.sel()].preset, pj.sounds[ui.sel()].role));
            page::upper(sn);
            if (sn.n) { sound.ch(' ').add(sn.c_str()); add(sound.c_str(), SoundName, true, false, false, 0); }
        }
        add(row.name, Always);
        const size_t keyLen = strlen(row.name);
        const bool counts = f.tp.playing && f.tp.songPlaying && !strcmp(face, "SONG");   // (then SONG 2/5 says it)
        if (strcmp(face, row.name) && !counts) add(!strncmp(face, row.name, keyLen) && face[keyLen] == ' ' ? face + keyLen + 1 : face, Face);   // (WORLD · A, not WORLD · WORLD A)
        // what the lane keys do here, when they are not the lanes (H04c; K5: every control says what it is): DECK's HAND (design 13.2), HARMONY (its shelf
        // says whether a key writes or plays), STEPS, and NOTES on a sliced lane
        const KeysAre now = ui.keysAre();
        const char* const are = now == KeysAre::Chords ? "CHORDS" : now == KeysAre::Doors ? "DOORS" : now == KeysAre::Steps ? "STEPS" : now == KeysAre::Notes && pl == Place::Notes && !ui.keysOn() ? "SLICES" : nullptr;
        what = are != nullptr;
        if (now == KeysAre::Steps) add("KEYS: STEPS", Word);   // (never STEPS · STEPS: with no room for all of it the page's name says it)
        else if (are) { add("KEYS: ", Word, false, true, true, n + 1); add(are, First); }
    } else {
        job(kModeViews[(int)ui.mode()].name);
    }
    if (!what && f.tp.playing && f.tp.songPlaying) {   // the song is playing, which slot, and of how many: 9/9 is where it ends (design 13.1)
        count.add("SONG ").num(f.tp.playRow + 1);
        if (ui.project().rowLen) count.ch('/').num(ui.project().rowLen);   // (a song being made has no end yet)
        add(count.c_str(), Count);
    }
    const bool plays = ui.keysOn();   // KEYS: the lane and its octave, then the notes of the lane keys where the lanes stood
    if (plays) { if (pl != Place::Notes) { playing.add(ui.keysLatch() ? "LIT L" : "KEYS L").num(ui.sel() + 1); add(playing.c_str(), First); } lit.add("OCT ").num(app::floorDiv(ui.keyNote(0), 12) - 1); add(lit.c_str(), Count, false, true, false, pl != Place::Notes ? n - 1 : -1); }
    else if (ui.litLane() >= 0) { lit.add("LIT L").num(ui.litLane() + 1); add(lit.c_str(), First); }   // (they play on under every page: the dot puts them out)
    // What the arrows move, between them, closes the seat: a key's pages as dots, or how far along a line the mark is. With neither, no arrows
    const int faces = ui.faces() > 1 ? ui.faces() : 0, face = ui.face();
    constexpr int kPitch = 30, kPad = 14, kDot = 12, kArrowW = 14;
    const Ui::Line line = faces ? Ui::Line{} : ui.line();
    Str<12> along;
    const bool walks = line.n > 1 || (line.n && line.at > line.n);
    if (walks && line.at >= 0) { if (line.at > line.n) along.add("NEXT"); else { if (line.at) along.num(line.at); else along.ch('-'); along.ch('/').num(line.n); } }
    const int moves = faces ? faces * kDot : along.empty() ? 0 : Canvas::measure(F::kMono400_16, along.c_str());
    int movesW = (moves || walks) && !ui.verbName() ? moves + 2 * kArrowW : 0;   // (C, P or a dot held needs the room: what it would take)
    // before the words, a mark for what is on whatever the page: REC, and TEMP and FILL while held
    const Mark on[] = {recMark(ui), ui.breaking() ? Mark{"BREAK", kCapInk, false} : Mark{}, ui.tempHeld() ? Mark{"TEMP", kCapInk, false} : Mark{}, Mark{ui.swellHeld(), kCapInk, false},
                       plays && (ui.thrown(0) | ui.thrown(1)) ? Mark{"THROWN", kCapInk, false} : Mark{},
                       ui.lands() == core::LandGrid::Bar ? Mark{} : Mark{ui.lands() == core::LandGrid::Beat ? "LANDS BEAT" : "LANDS 16TH", kCapInk, false}};   // (the lanes' own lamps say which, where they stand)
    const auto markW = [](const Mark& m) { return m.word ? Canvas::measure(F::kDisplay600_16, m.word, 0) + 12 : 0; };
    int head = kPad;
    for (const Mark& m : on) head += m.word ? markW(m) + 6 : 0;
    for (int i = 0, least = 0; i < n; ++i) if (parts[i].rank == Always && (least += parts[i].w) > kHeadW - 8 - head - movesW - 6) movesW = 0;   // (they give way to a name)
    const int room = kHeadW - 8 - head - movesW - (movesW ? 6 : 0), dotW = Canvas::measure(F::kDisplay600_16, GLYPH_DOT, kLs02);
    const auto wide = [&](unsigned set) {
        int w = 0;
        for (int i = 0, joins = 1; i < n; ++i) if (set >> i & 1) { w += parts[i].w + (parts[i].dot && !joins ? dotW : 0); joins = parts[i].glue; }
        return w;
    };
    unsigned set = 0;
    for (int rank = Always; rank < Ranks; ++rank)
        for (int i = 0; i < n; ++i)
            if (parts[i].rank == rank && (parts[i].with < 0 || set >> parts[i].with & 1) && (rank == Always || wide(set | 1u << i) <= room)) set |= 1u << i;
    Str<48> words[2];   // whose it is, or what a held key is, in its colour; then the rest
    for (int i = 0, joins = 1; i < n; ++i) if (set >> i & 1) { words[!parts[i].own].add(parts[i].dot && !joins ? GLYPH_DOT : "").add(parts[i].t); joins = parts[i].glue; }
    // Seats (hints-and-state): the pill starts and ends at one x on every page, and the lanes stand at one x in it. The head is the place's
    // seat: its words are cut to it, never the other way round.
    const int lanes0 = kPillX + kHeadW;
    x0 = kPillX;
    x1 = kPillX + kHeadW + kLanes * kPitch + 8;
    const int w = x1 - x0;
    const int y0 = kPillY;
    capsule(cv, x0, y0, w, kPillH, 0, kPillH / 2);
    if (ui.unsaved()) cv.fill(x0 + 5, y0 + kPillH / 2 - 3, 6, 6, kWarn, 255, 3);   // the song has edits no slot holds (in the margin: nothing else moves)
    int x = x0 + kPad;
    for (const Mark& m : on) {
        if (!m.word) continue;
        const int w = markW(m);
        if (m.filled) cv.fill(x, y0 + 3, w, kPillH - 6, m.c, 255, 4);
        else cv.stroke(x, y0 + 3, w, kPillH - 6, 2, m.c, false, 255, 4);
        cv.text(F::kDisplay600_16, x + w / 2, y0 + 5, m.word, m.filled ? kScreenBg : m.c, Align::Center, 0);
        x += w + 6;
    }
    const int moves0 = x0 + kHeadW - 8 - movesW, dots0 = moves0 + kArrowW, textEnd = moves0 - (movesW ? 6 : 0);   // at one x for a page's count
    for (int i = 0; i < 2; ++i) {   // count-ok: the two colours
        if (!words[i].n || x >= textEnd) continue;
        cv.text(F::kDisplay600_16, x, y0 + 5, words[i].c_str(), i ? kCapInk : nameC, Align::Left, kLs02, textEnd - x);
        x += Canvas::measure(F::kDisplay600_16, words[i].c_str(), kLs02);
    }
    if (movesW) {
        cv.text(F::kMono400_16, moves0, y0 + 5, GLYPH_LEFT, kCapInk);
        cv.text(F::kMono400_16, moves0 + movesW, y0 + 5, GLYPH_RIGHT, kCapInk, Align::Right);
        if (!faces) cv.text(F::kMono400_16, dots0 + moves / 2, y0 + 5, along.c_str(), kCapInk, Align::Center);
    }
    for (int k = 0; movesW && k < faces; ++k) {
        const int cx = dots0 + k * kDot + kDot / 2, cy = y0 + kPillH / 2;
        if (k == face) cv.fill(cx - 4, cy - 4, 8, 8, kCapInk, 255, 4);
        else cv.stroke(cx - 4, cy - 4, 8, 8, 1, kCapMute, false, 255, 4);
    }
    if (!ui.keysLentOut() && !ui.shift() && ui.recWritesHere() && (ui.stepRecording() || ui.recWaits())) cv.stroke(lanes0 - 2, y0 + 1, kLanes * kPitch + 4, kPillH - 2, 2, kWarn, false, 255, 5);   // a press is recorded
    for (int k = 0; plays && k < kLanes; ++k) {
        const int cx = lanes0 + kPitch / 2 + k * kPitch, note = ui.keyHeard(k);
        const bool down = (ui.keysDown() | ui.keysLit()) >> k & 1, home = k == 0 || k == app::PlayKeys::kNotes - 1;
        const char* t = k == app::PlayKeys::kDown ? "\xE2\x88\x92" "8" : k == app::PlayKeys::kUp ? "+8" : note < 0 ? "" : app::spelt(note, ui.project());
        if (down) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, acc, 255, 4);
        if (ui.keysLit(true) >> k & 1) cv.fill(cx, y0 + kPillH - (down ? 7 : 5), kPitch / 2 - (down ? 6 : 2), 2, down ? kCapInk : acc);   // (lit, a semitone over it)
        cv.text(F::kDisplay600_16, cx, y0 + 5, t, down ? kScreenBg : home ? acc : k < app::PlayKeys::kNotes ? kCapInk : kCapMute, Align::Center, 0);
    }
    for (int k = 0; !plays && k < kLanes; ++k) {   // steps, chords, doors, cards, Grounds: each by its name
        Ui::KeyName t;
        if (!ui.keyName(k, t)) break;
        const int cx = lanes0 + kPitch / 2 + k * kPitch;
        if (t.on) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, acc, 255, 4);
        cv.text(F::kDisplay600_16, cx, y0 + 5, t.name.c_str(), t.on ? kScreenBg : t.there ? kCapInk : kCapMute, Align::Center, 0);
    }
    Ui::KeyName lane;
    for (int li = 0; !plays && !ui.keyName(0, lane) && li < kLanes; ++li) {
        const int cx = lanes0 + kPitch / 2 + li * kPitch, cy = y0 + kPillH / 2;
        if (li == ui.sel()) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, mix(kPartHex[li], kScreenBg, 41), 255, 4);
        laneMark(cv, cx, cy, heardFrom(pat.lanes[li]), kPartHex[li], f.voices[li] > 0, !ui.laneHeard(li));
        if (ui.onChords() && app::Harmony::followOf(pat.lanes[li], ui.project().sounds[li].role) == app::Follow::Chord) cv.fill(cx - 7, y0 + kPillH - 5, 14, 2, kCapInk);   // HARMONY: under the lanes that play its chords
        for (int s = 0; s < cap::kSendSlots; ++s) {   // thrown: its echoes trail off, over the mark into slot A, under it into slot B
            if (!(f.thrown[s] >> li & 1)) continue;
            constexpr int kSize[] = {5, 4, 3, 2};
            int tx = cx - 11;
            for (const int d : kSize) { cv.fill(tx, (s ? y0 + kPillH - 6 : y0 + 5) - d / 2, d, d, kCapInk); tx += d + 3; }
        }
        if ((f.wait.mutes | f.wait.into | f.wait.outOf) >> li & 1) waitMark(cv, f.wait, cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, 4);
    }
}

// SHIFT held alone (C2, control clarity: the screen names the keys, no sticker, L10): the panel's two key blocks as they sit,
// each key with what is printed on it, what it is now (its page, or app/KeyMap.h nameOf) and, in the page's colour, what SHIFT + it does on this page (KeyMap.h's SHIFT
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
            if (const Brief* g = shiftRow(k, here)) cv.text(F::kDisplay600_16, x + kCellW / 2, y + 37, g->brief, acc, Align::Center, kLs02, kCellW - 8);
        }
}

// The scene's picture by night, under the pages behind it: the same pixels, every colour darker, so a page's lines and words lead and the place is still the
// one its first page stands in: with KNOBS held a turn goes from the one to the other in a cut.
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
    constexpr float kLeft = 165.0f, kDark = 45.0f;   // of 256: how much of a colour is left; less of a picture that is pale by day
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
    if (ui.onCredits()) return evening(views::backdropOf(core::unit::Evening), kEveningSteps);   // the same shore, late
    if (app::PanelState::modeIsHouse(ui.mode())) return page::houseBackdrop();
    if (ui.onChords()) return views::backdropOf(core::unit::Jetty);   // HARMONY
    if (ui.onWires()) return views::backdropOf(core::unit::Cables);
    if (ui.mode() == Mode::Movers) return views::backdropOf(core::unit::Movers);
    if (ui.mode() == Mode::Record) return byNight(views::backdropOf(core::unit::Sampler));   // a take is a sample to be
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
// A message, on every page in the one place the eye already goes for words: the footer's place seat, over what it said. One longer than the seat runs on over
// the lanes. Cream on every page: a page's own colour says whose it is, and a message is nobody's.
void drawToast(Canvas& cv, const Ui& ui) {
    cv.backToUnder();
    const char* msg = ui.toast();
    if (!msg) return;
    Str<96> m;
    m.add(msg);
    upper(m);
    constexpr int kPad = 14, kWhole = kHeadW + cap::kLanes * 30 + 8;   // count-ok: a lane mark's pitch
    const int w = Canvas::measure(F::kDisplay600_16, m.c_str(), kLs02) + 2 * kPad <= kHeadW ? kHeadW : kWhole;
    cv.fill(kPillX, kPillY, w, kPillH, kCapInk, 255, kPillH / 2);
    cv.text(F::kDisplay600_16, kPillX + kPad, kPillY + 5, m.c_str(), kDark, Align::Left, kLs02, w - 2 * kPad);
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
    const int top = ui.mode() == Mode::Play ? kCapTopY + kCapH + 2 : scene || ui.mode() == Mode::World || ui.onKnock() || ui.onChords() || ui.onWires() ? 0 : kMainTop;   // HOME's embers burn between the knobs and the rows; a scene goes edge to edge, as a world's; HARMONY writes its top line there with its picture or without (a card older than its firmware)
    cv.pushClip(0, top, kWidth, kMainTop + kMainH - top);
    kModeViews[(int)ui.mode()].draw(cv, ui, f, acc);
    cv.popClip();
    if (ui.mode() == Mode::Play) drawMoments(cv, f, false);
    const Mode m = ui.mode();
    drawFrost(cv, f.moments.frost, f.moments.melt, m == Mode::World || m == Mode::Fx || m == Mode::Mixer || m == Mode::Sound, capsulesOf(ui, f));
    if (ui.mode() == Mode::World) drawWorldLanes(cv, ui, f);
    if (f.hand) drawHand(cv, ui, f, acc);
    else if (f.shiftMap) drawShiftMap(cv, ui, acc, f.shiftMap);
    drawFrame(cv, ui, f, acc);
    cv.keepUnder();
    if (f.uncoverWay) cv.hold(f.uncoverId);
    drawToast(cv, ui);
}

}  // namespace gfx
