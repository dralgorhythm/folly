#include "app/KeyMap.h"
#include "app/Row.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// ROW (design 13.1): the song. On top, the row as blocks along one line, each as wide as its bars times over, with its Ground; the slot
// playing is lit and a mark moves through it; a change placed in a slot is a tick on its block. Under it the list: slot, Ground, times,
// bars. Nothing moves but the mark (one block's tiles a step).
void drawRow(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int n = pj.rowLen, cur = ui.rowCursor();
    const bool live = f.tp.playing && f.tp.songPlaying;
    cv.text(F::kDisplay600_16, 32, 102, "SONG", kDim, Align::Left, kLs04);
    Text t;
    if (!n) {   // an empty state names, in normal ink, the key that fixes it
        t.add(app::keymap::capOf(Key::Ok)).add(" adds the Ground on show" GLYPH_DOT "hold ").add(app::keymap::capOf(Key::Glob)).add(" and tap lane keys to type Grounds");
        cv.text(F::kMono400_16, 224, 101, "NO SONG YET", kInk);
        cv.text(F::kMono400_16, 32, 150, t.c_str(), kInk);
        cv.text(F::kMono400_16, 32, 180, "PLAY here plays the song" GLYPH_DOT "PLAY anywhere else loops the Ground on show", kDim);
        t.clear();
        t.add(app::keymap::capOf(Key::Shift)).add(" + ").add(app::keymap::capOf(Key::Ok)).add(" deals the STARTER onto the Ground on show");
        cv.text(F::kMono400_16, 32, 210, t.c_str(), kDim);
        return;
    }
    uint32_t total = 0;
    for (int s = 0; s < n; ++s) total += app::rowSlotSteps(pj, s);
    t.num(n).add(n == 1 ? " SLOT" : " SLOTS").add(GLYPH_DOT).num((int)(total / cap::kStepsPerBar)).add(" BARS").add(GLYPH_DOT).add(pj.rowLoop ? "LOOPS" : "PLAYS ONCE");
    if (live) t.add(GLYPH_DOT "PLAYING");
    cv.text(F::kMono400_16, 224, 101, t.c_str(), kInk);
    // the blocks: 896 px for the whole song, a block at least 6 px wide
    constexpr int kX = 32, kW = 896, kY = 132, kH = 44;
    uint32_t at = 0;
    int ev = 0;
    for (int s = 0; s < n; ++s) {
        const uint32_t steps = app::rowSlotSteps(pj, s);
        const int x0 = kX + (int)((uint64_t)at * kW / total), x1 = kX + (int)((uint64_t)(at + steps) * kW / total);
        const int w = x1 - x0 - 2 > 6 ? x1 - x0 - 2 : 6;   // count-ok: pixels
        const bool on = live && f.tp.playRow == s;
        cv.fill(x0, kY, w, kH, on ? acc : 0x1b1713, 255, 4);
        if (s == cur) cv.stroke(x0, kY, w, kH, 2, on ? kInk : acc, false, 255, 4);
        if (w >= 34) {   // count-ok: pixels, room for "G16"
            Str<8> g;
            g.ch('G').num(pj.row[s].ground + 1);
            cv.text(F::kMono400_16, x0 + 6, kY + 6, g.c_str(), on ? kDark : kInk);
        }
        for (; ev < pj.nRowEvents && pj.rowEvents[ev].slot <= s; ++ev) {   // its changes, as ticks along its foot
            if (pj.rowEvents[ev].slot != s || pj.rowEvents[ev].step >= steps) continue;
            cv.fill(x0 + (int)((uint64_t)pj.rowEvents[ev].step * (uint32_t)w / steps), kY + kH - 8, 2, 8, on ? kDark : kAmber);
        }
        if (on) {   // the mark: where the song is inside the slot
            const uint32_t pass = (uint32_t)(pj.row[s].times - f.tp.repLeft), gl = steps / pj.row[s].times;
            const uint32_t in = pass * gl + (f.tp.shownStep >= 0 ? (uint32_t)f.tp.shownStep : 0);
            cv.fill(x0 + (int)((uint64_t)(in < steps ? in : steps - 1) * (uint32_t)w / steps), kY - 6, 3, 4, kInk);
        }
        at += steps;
    }
    // the list: six rows, scrolled to keep the cursor in sight
    constexpr int kRows = 6, kRowH = 30, kTop = 196;
    const int first = cur < kRows ? 0 : cur - kRows + 1;
    for (int r = 0; r < kRows && first + r < n; ++r) {
        const int s = first + r, y = kTop + r * kRowH;
        const app::RowSlot& sl = pj.row[s];
        const bool sel = s == cur, on = live && f.tp.playRow == s;
        if (sel) cv.fill(0, y - 4, 5, kRowH - 4, acc);
        Str<12> num, g, times, bars;
        num.num(s + 1);
        g.add("GROUND ").num(sl.ground + 1);
        times.ch('x').num(sl.times);
        bars.num(pj.grounds[sl.ground].bars * sl.times).add(pj.grounds[sl.ground].bars * sl.times == 1 ? " BAR" : " BARS");
        const uint32_t ink = on ? acc : sel ? kInk : kDim;
        cv.text(F::kMono400_16, 32, y, num.c_str(), ink);
        cv.text(F::kMono400_16, 96, y, g.c_str(), ink);
        cv.text(F::kMono400_16, 280, y, times.c_str(), ink);
        cv.text(F::kMono400_16, 380, y, bars.c_str(), ink);
        if (on) cv.text(F::kMono400_16, 520, y, "PLAYING", acc);
        else if (sel) cv.text(F::kMono400_16, 520, y, "PLAY STARTS HERE", kDim);
    }
    t.clear();
    t.add(app::keymap::capOf(Key::Up)).ch(' ').add(app::keymap::capOf(Key::Down)).add(" pick a slot" GLYPH_DOT).add(app::keymap::capOf(Key::Ok)).add(" copies it" GLYPH_DOT);
    t.add(app::keymap::capOf(Key::Clear)).add(" removes it");
    cv.text(F::kMono400_16, 32, kTop + kRows * kRowH + 8, t.c_str(), kDim);
    t.clear();
    t.add(app::keymap::capOf(Key::Shift)).add(" + ").add(app::keymap::capOf(Key::Ok)).add(" deals the STARTER onto the picked slot's Ground");
    cv.text(F::kMono400_16, 32, kTop + kRows * kRowH + 30, t.c_str(), kDim);
}

}  // namespace gfx::page
