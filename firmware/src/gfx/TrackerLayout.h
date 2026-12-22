#ifndef __GFX_TRACKERLAYOUT_H
#define __GFX_TRACKERLAYOUT_H

// Where the tracker's cells are, and where a popover goes. Rows are 20 px on a 20 px grid because the board sends the screen in tiles 32 x 20: a row on the grid is one row of tiles, so the
// playhead moving costs two rows of them, not three.
namespace gfx {

constexpr int kTrackX = 44, kTrackColW = 90, kTrackY = 120, kTrackRowH = 20;
constexpr int kPopW = 4 * kTrackColW - 6, kPopH = 10 * kTrackRowH, kPopGap = 3;   // four columns and ten rows: its edges never cut a text in two

struct Box { int x, y, w, h; };

inline Box trackerCell(int lane, int row) { return {kTrackX + lane * kTrackColW, kTrackY + row * kTrackRowH, kTrackColW, kTrackRowH}; }   // `row`: on the page, 0..15

// Beside the cell, on the side it fits: it never covers the cell being edited.
inline Box popoverBox(const Box& cell) {
    constexpr int bottom = kTrackY + 16 * kTrackRowH, right = 952;
    const int x = cell.x + cell.w + kPopGap + kPopW <= right ? cell.x + cell.w + kPopGap : cell.x - kPopGap - kPopW;
    return {x, cell.y + kPopH > bottom ? bottom - kPopH : cell.y, kPopW, kPopH};
}

}  // namespace gfx

#endif
