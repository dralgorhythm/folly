#include "gfx/pages/Page.h"

#include "app/Mint.h"

namespace gfx::page {

// ---- cards, drawn as cards: cream stock with an inked border, a band in the slot's colour
// (WHEN / WHAT / WHERE; a Starter is gold), the suit's pip in the band's corner (a Dare a burst, a Move an arrow, a Starter a sun), the
// name in ink, and LIFE (bars before it lifts itself) as pips along the foot. The table's cards are big and also say what the card does.
// The suit's pip, in art pixels (3 px), centred on (x, y): a Dare an exclamation, a Move an arrow to the right, a Starter a sun.
static void suitPip(Canvas& cv, int x, int y, CardSuit s, uint32_t c) {
    constexpr int P = 3;
    if (s == CardSuit::Dare) {
        cv.fill(x - P, y - 4 * P, 2 * P, 5 * P, c);
        cv.fill(x - P, y + 2 * P, 2 * P, 2 * P, c);
    } else if (s == CardSuit::Move) {
        cv.fill(x - 4 * P, y - P / 2 - P / 2, 6 * P, 2 * P, c);
        for (int k = 0; k < 4; ++k) cv.fill(x + P - k * P, y - k * P - P, P, (2 * k + 2) * P - P + P, c);   // count-ok: the arrow head's four steps
    } else {
        cv.fill(x - 2 * P, y - 2 * P, 4 * P, 4 * P, c, 255, 3);
        cv.fill(x - P / 2, y - 4 * P, P, P, c); cv.fill(x - P / 2, y + 3 * P, P, P, c);
        cv.fill(x - 4 * P, y - P / 2, P, P, c); cv.fill(x + 3 * P, y - P / 2, P, P, c);
    }
}

// The card's sigil: a 7 x 5 pattern mirrored left to right, from its id (each card its own picture), in pixels of `px`, centred on x.
static void sigil(Canvas& cv, int x, int y, int px, uint16_t id, uint32_t c, uint32_t frame) {
    uint32_t h = 2166136261u ^ id;
    for (int k = 0; k < 4; ++k) h = (h ^ (h >> 13)) * 16777619u;   // count-ok: hash mixing rounds
    const int w = 7 * px, x0 = x - w / 2;
    cv.fill(x0 - px, y - px, w + 2 * px, 5 * px + 2 * px, frame, 255, 2);
    int bit = 0;
    for (int r = 0; r < 5; ++r)   // count-ok: the sigil's five rows
        for (int col = 0; col < 4; ++col, ++bit)   // count-ok: half of the seven columns, mirrored
            if ((h >> bit) & 1 || (col == 3 && r == 2)) {   // the middle always has a heart
                cv.fill(x0 + col * px, y + r * px, px, px, c);
                if (col < 3) cv.fill(x0 + (6 - col) * px, y + r * px, px, px, c);
            }
}

// One card at (x, y), w x h. `big`: the table's size, with what the card does. `lit`: on the table (from the hand: raised and ringed). `up`: how far over its place it still is; its shadow lies there already.
static void drawCard(Canvas& cv, int x, int y, int w, int h, const CardDef& d, bool big, bool lit, uint32_t acc, int up = 0) {
    const uint32_t band = slotColour(d.slot);
    const int bandH = big ? 30 : 22;
    cv.fill(x + 3, y + 4 + up, w, h, 0x000000, 90, 4);                  // its shadow on the table
    cv.fill(x, y, w, h, kCardInk, 255, 4);                              // the inked edge
    cv.fill(x + 3, y + 3, w - 6, h - 6, kCardStock, 255, 2);            // the stock
    cv.fill(x + 3, y + h - 9, w - 6, 6, kCardShade);                    // a worn foot
    cv.fill(x + 6, y + 6, w - 12, bandH, band, 255, 1);                 // the slot's band
    suitPip(cv, x + 6 + 14, y + 6 + bandH / 2, d.suit, kCardInk);
    const char* slot = d.slot == CardSlot::When ? "WHEN" : d.slot == CardSlot::What ? "WHAT" : d.slot == CardSlot::Where ? "WHERE" : "START";
    if (big) cv.text(F::kDisplay600_16, x + w - 12, y + 6 + (bandH - 18) / 2, slot, kCardInk, Align::Right, kLs06);
    if (big) sigil(cv, x + w / 2, y + 6 + bandH + 8, 5, d.id, band, kCardShade);
    const int ty = y + 6 + bandH + (big ? 40 : 6);
    const int nl = wrapText(cv, big ? F::kDisplay700_22 : F::kDisplay600_16, x + (big ? 8 : 7), ty, w - (big ? 16 : 14), big ? 24 : 18, big ? 2 : 3, d.name, kCardInk, Align::Center);
    const char* does = d.plain ? d.plain : d.line;
    if (big && does) wrapText(cv, F::kMono400_16, x + 10, ty + nl * 24 + 4, w - 20, 17, nl > 1 ? 3 : 4, does, kCardLine, Align::Center);
    const int lives = d.life > 8 ? 8 : d.life;                                                // LIFE as pips on the foot (none: it stays)
    for (int k = 0; k < lives; ++k) cv.fill(x + w / 2 - lives * 5 + k * 10 + 2, y + h - 17, 6, 6, kCardInk, 255, 1);
    if (lit) cv.stroke(x - 4, y - 4, w + 8, h + 8, 3, acc, false, 255, 7);
}

// What the hand's cards for an empty place would do, each under its lane key's number, those there is room for.
static bool offers(Canvas& cv, const Project& pj, CardSlot slot, int x, int y, int w, int h) {
    constexpr int kLineH = 18, kGap = 8, kNoW = 30;
    int at = y + 32;
    bool any = false;
    for (int i = 0; i < cap::kHandSlots; ++i) {
        CardDef own;
        const CardDef* d = cardOf(pj, pj.hand[i], own);
        const char* does = !d || d->slot != slot ? nullptr : d->plain ? d->plain : d->line;
        if (!does) continue;
        const int lines = wrapLines(F::kMono400_16, w - kNoW - 6, does);
        if (at + lines * kLineH > y + h - 4) continue;   // whole, or not at all
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, x + (i < 9 ? 8 : 3), at - 1, no.c_str(), slotColour(slot));   // count-ok: 10 is two digits wide
        at += wrapText(cv, F::kMono400_16, x + kNoW, at, w - kNoW - 6, kLineH, lines, does, kInk, Align::Left) * kLineH + kGap;
        any = true;
    }
    return any;
}

// An empty place: a dashed outline (and its slot's name, on the table).
static void cardPlace(Canvas& cv, int x, int y, int w, int h, const char* name, uint32_t c) {
    cv.stroke(x, y, w, h, 2, c, true, 150, 4);
    if (name) cv.text(F::kDisplay600_16, x + w / 2, y + h / 2 - 9, name, c, Align::Center, kLs06);
}

// DECK's key held (design L15, section 11 rule 5: a hold is a peek): the table's three cards big on top, the hand fanned below, one card per lane
// key (its number under it). A card on its way to the table is there already, faint in its waiting mark, and one that lifts has the mark. A card on
// the table is raised and ringed in the hand (its key lifts it).
// `cursor`: the hand slot DECK's HAND face has picked (-1: the held peek has none).
static void hand(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int cursor) {
    const Project& pj = ui.project();
    const CardTable& table = ui.transport().cards;
    constexpr int kTop = 92, kBigW = 216, kBigH = 196, kBigGap = 24;
    constexpr uint32_t kFalls = 18, kRaised = 12;
    constexpr int kHandTop = 304, kCardW = 90, kCardH = 108, kPitch = 95;
    static constexpr const char* kSlotName[] = {"WHEN", "WHAT", "WHERE"};
    static_assert(sizeof(kSlotName) / sizeof(kSlotName[0]) == kTableSlots, "a name per table slot");
    constexpr int kUnder = kCapTopY + kCapH + 2;
    coverWithShore(cv, kUnder, kPillY - 6);   // (the page's own name goes with it)
    const int sx0 = (kWidth - kTableSlots * kBigW - (kTableSlots - 1) * kBigGap) / 2;
    for (int s = 0; s < kTableSlots; ++s) {
        const uint16_t comes = f.wait.card[s];
        CardDef own;
        const CardDef* d = cardOf(pj, comes ? comes : table.idAt((CardSlot)s), own);
        const int x = sx0 + s * (kBigW + kBigGap);
        const uint32_t ms = ui.laid(s);   // one that has just come falls the last of its way
        const int up = comes ? 0 : (int)(kFalls - kFalls * ms * ms / (Ui::kLayMs * Ui::kLayMs));   // (one that waits lies still, whole under its veil)
        if (d) drawCard(cv, x, kTop - up, kBigW, kBigH, *d, true, false, acc, up);
        else {
            const bool any = offers(cv, pj, (CardSlot)s, x, kTop, kBigW, kBigH);
            cardPlace(cv, x, kTop, kBigW, kBigH, any ? nullptr : kSlotName[s], kDim);
            if (any) cv.text(F::kDisplay600_16, x + kBigW / 2, kTop + 7, kSlotName[s], kDim, Align::Center, kLs06);
        }
        if (comes) cv.fill(x, kTop, kBigW + 3, kBigH + 4, kScreenBg, 150, 4);
        if (comes || f.wait.lifts >> s & 1) waitMark(cv, f.wait, x - 5, kTop - 5, kBigW + 10, kBigH + 10, 7);
    }
    const int hx0 = (kWidth - (cap::kHandSlots - 1) * kPitch - kCardW) / 2;
    for (int i = 0; i < cap::kHandSlots; ++i) {
        const uint16_t id = pj.hand[i];
        CardDef own;
        const CardDef* d = cardOf(pj, id, own);
        const int centre2 = 2 * i - (cap::kHandSlots - 1);                    // the fan: cards drop toward the ends
        const int x = hx0 + i * kPitch, y = kHandTop + centre2 * centre2 / 16;
        const bool down = d && d->slot != CardSlot::None && table.idAt(d->slot) == id;
        const int top = down ? y - (int)(kRaised * ui.laid((int)d->slot) / Ui::kLayMs) : y;
        if (d) drawCard(cv, x, top, kCardW, kCardH, *d, false, down, acc);
        else cardPlace(cv, x, y, kCardW, kCardH, nullptr, kOffText);
        if (i == cursor) cv.stroke(x - 5, top - 5, kCardW + 10, kCardH + 10, 2, kInk, true, 255, 6);   // the slot picked: a dashed frame round it
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, x + kCardW / 2, kPillY - 27, no.c_str(), d ? kCapInk : kDim, Align::Center);
    }
}

void drawHand(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) { hand(cv, ui, f, acc, -1); }

// DECK's HAND face (design 13.2): the same table and hand, with the slot the CARD knob fills marked, and over the table in the margin beside the table the
// state of that slot: its number, its card and the card's own line.
void drawTable(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    hand(cv, ui, f, acc, ui.handCursor());
    CardDef own;
    const CardDef* d = cardOf(ui.project(), ui.project().hand[ui.handCursor()], own);
    constexpr int kX = 840, kW = 108;   // the margin right of the table's three places
    if (!ui.handHeld()) wrapText(cv, F::kDisplay600_16, 24, 100, 100, 20, 4, "HOLD TOP M: KEYS ARE CARDS", kInk, Align::Left);
    Str<12> no;
    no.add("CARD ").num(ui.handCursor() + 1);
    cv.text(F::kDisplay600_16, kX, 100, no.c_str(), kDim, Align::Left, kLs04);
    if (!d) { cv.text(F::kMono400_16, kX, 126, "EMPTY", kDim); return; }
    const int y = wrapText(cv, F::kDisplay600_16, kX, 126, kW, 18, 3, d->name, kInk, Align::Left);
    Str<96> says;   // count-ok: six lines of the margin
    if (const MintedCard* m = mintedById(ui.project(), d->id)) mintSays(*m, says);   // (one of the player's own: what it changes, not only its name)
    const char* line = says.size() ? says.c_str() : d->line;
    if (line) wrapText(cv, F::kMono400_16, kX, 126 + y * 18 + 8, kW, 18, 6, line, kDim, Align::Left);
}

// DECK: HAND, then the song.
void drawDeck(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.onSong()) drawRow(cv, ui, f, acc);
    else drawTable(cv, ui, f, acc);
}

}  // namespace gfx::page