// TAUGHT (nine dots and the information key): the controllers that have learned a knob, a row each: which it is, where it stands, whose knob it turns. One
// that is moved comes to its row by itself, so "what does this knob on my keyboard do?" is asked by turning it. The list is the instrument's (app/Learned.h).
#include "app/KnobWords.h"
#include "app/Learned.h"
#include "gfx/pages/Page.h"

namespace gfx::page {
namespace {

constexpr int kRowTop = 100, kRowH = 36, kRows = 8, kEdge = 104, kBarX = 254, kBarW = 128, kChipX = 400, kKnobX = 446;
constexpr int kWallX = 88;   // from pole to pole
constexpr uint32_t kWallColour = 0x241a34, kMoonEdge = 0x6a6290;
constexpr uint32_t kMovesMs = 350;
constexpr uint32_t kQuiet = 0xb8a890, kTrack = 0x4a4468, kStands = 0xb8b2cc;

struct Turns { Text knob, where; int lane = -1; };   // the knob's name, whose it is, and its lane

Turns turnsWhat(const Project& pj, int ground, const app::KnobRef& r) {
    using app::KnobRef;
    const app::KnobWords w = app::knobWords(pj, ground, r);
    Turns t;
    t.knob = w.knob;
    if (r.kind == KnobRef::World) t.where.add("WORLD ").ch((char)('A' + r.at)).add(": ");
    t.where.add(w.page.c_str());
    if (app::ofAll(r)) t.where.add(", WHOLE MIX");
    else if (r.kind != KnobRef::World && r.kind != KnobRef::Master && r.kind != KnobRef::Morph && r.at < kLanes) t.lane = r.at;
    return t;
}

}  // namespace

void drawTaught(Canvas& cv, const Ui& ui) {
    const app::LearnedList& list = ui.controllers();
    const int n = list.count(), row = ui.taughtRow(), ground = ui.transport().pat;
    const Ui::MovedCc& moved = ui.movedCc();
    cv.fill(kWallX, 0, kWidth - 2 * kWallX, kHeight, kWallColour);   // the house's wall, a step closer than LANES: nothing stands behind a row
    cv.fill(kWallX, 0, 3, kHeight, kMoonEdge);
    const int head = kRowTop - 28;
    if (n) {
        cv.text(F::kDisplay600_16, kEdge, head, "CONTROLLER", kQuiet, Align::Left, kLs04);
        cv.text(F::kDisplay600_16, kChipX, head, "TURNS", kQuiet, Align::Left, kLs04);
        Text of;
        of.num(n).add(" of ").num(cap::kLearned);
        cv.text(F::kMono400_16, kWidth - kEdge, head, of.c_str(), kQuiet, Align::Right);
    }
    const int first = n <= kRows ? 0 : clampi(row - kRows / 2, 0, n - kRows);   // (the row stays in the middle of a long list)
    for (int i = first; i < n && i < first + kRows; ++i) {
        const app::Learned& l = list.at(i);
        const int y = kRowTop + (i - first) * kRowH, ty = y + 6;
        const bool me = i == row;
        const Font& font = me ? F::kMono600_18 : F::kMono400_16;
        app::LearnedSpot spot;
        const bool here = l.knob.kind == app::KnobRef::Morph || app::knobSpot(const_cast<Project&>(ui.project()), ground, l.knob, spot);   // (it only looks)
        const Turns t = turnsWhat(ui.project(), ground, l.knob);
        const uint32_t ink = here ? kInk : kQuiet;
        if (me) {
            cv.fill(0, y, kWidth, kRowH - 1, kRowNow);
            cv.fill(0, y, 5, kRowH - 1, t.lane >= 0 ? kPartHex[t.lane] : kStands);
        }
        Text cc, ch;
        cc.add("CC ").num(l.cc);
        ch.add("CH ").num(l.channel + 1);
        cv.text(font, kEdge, ty, cc.c_str(), kInk);
        cv.text(F::kMono400_16, kEdge + 80, ty, ch.c_str(), kCellText);
        cv.fill(kBarX, y + 15, kBarW, 5, kTrack);
        const bool moves = moved.cc == l.cc && moved.channel == l.channel && ui.nowMs() - moved.at < kMovesMs;
        if (l.last >= 0) cv.fill(kBarX, y + (moves ? 13 : 15), kBarW * l.last / app::kCcTop, moves ? 9 : 5, moves ? kInk : me && t.lane >= 0 ? kPartHex[t.lane] : kStands);
        if (here && spot.at) {   // where the knob itself stands: apart from the bar's end, it waits for the controller to come by
            const int cc = app::ccOf(spot, app::spotValue(spot));
            cv.fill(kBarX + (kBarW - 3) * cc / app::kCcTop, y + 9, 3, 17, kInk);
        }
        if (t.lane >= 0) {
            Str<4> no;
            no.num(t.lane + 1);
            cv.fill(kChipX, y + 5, 32, 24, kPartHex[t.lane], here ? 255 : kOpacityOff, 3);
            cv.text(F::kMono600_18, kChipX + 16, ty - 1, no.c_str(), kDark, Align::Center);
        }
        cv.text(font, kKnobX, ty, t.knob.c_str(), ink);
        cv.text(F::kMono400_16, kWidth - kEdge, ty, here ? t.where.c_str() : "NOT IN THIS SONG", kQuiet, Align::Right);
    }
    if (n > kRows) {   // how much of the list this is
        cv.fill(kWidth - kWallX - 10, kRowTop, 4, kRows * kRowH, kTrack);
        cv.fill(kWidth - kWallX - 10, kRowTop + kRows * kRowH * first / n, 4, kRows * kRowH * kRows / n, kStands);
    }
    constexpr int kFoot = kRowTop + kRows * kRowH + 14;
    Text foot;
    if (moved.cc >= 0 && list.find(moved.cc, moved.channel) < 0) app::untaught(ui.project(), moved.cc, moved.channel, foot);
    else if (n) foot.add(GLYPH_RING " + " GLYPH_OK " forgets the row.  Move a controller to find its row");
    if (foot.n) cv.text(F::kMono400_16, n ? kEdge : kWidth / 2, kFoot, foot.c_str(), kQuiet, n ? Align::Left : Align::Center);
    if (!n) {   // what the page is for, while it is empty
        cv.text(F::kMono600_18, kWidth / 2, 200, "On any other page: hold I, turn a knob, then move a controller", kInk, Align::Center);
        cv.text(F::kMono400_16, kWidth / 2, 234, "From then on it turns that knob, in every song", kQuiet, Align::Center);
    }
}

}  // namespace gfx::page
