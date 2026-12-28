#ifndef __GFX_ARTPIXEL_H
#define __GFX_ARTPIXEL_H

#include "core/Capacity.h"
#include "gfx/Canvas.h"

// What stands still snaps to the art grid; what moves snaps only its shape and sits on whole screen pixels (3 px steps
// at 30 frames a second stutter). Integer only, and as few Canvas commands as it can be: a face's commands share the
// frame's arena.
namespace gfx {
namespace art {

constexpr int kPx = 3;   // screen pixels a side of an art pixel (gfx/Backdrop.h)

inline int snap(int v) { return (v >= 0 ? (v + kPx / 2) : (v - kPx / 2)) / kPx * kPx; }

// Radius r in screen px: the art pixels whose centres lie in it. `moving`: its centre is not snapped to the art grid.
inline void disc(Canvas& c, int cx, int cy, int r, uint32_t col, int alpha = 255, bool moving = false) {
    int n = (r + kPx / 2) / kPx;
    if (n < 1) n = 1;
    const int x0 = moving ? cx : snap(cx), y0 = (moving ? cy : snap(cy)) - n * kPx;
    const int lim2 = 4 * n * n + 2;   // (2y+1)^2 + (2x+1)^2 <= 4 n^2 + 2: (x+.5)^2 + (y+.5)^2 <= n^2 + .5, doubled
    int runY = 0, runW = -1;
    for (int y = -n; y <= n; ++y) {
        int w = 0;
        if (y < n) {
            const int dy = 2 * y + 1;
            while (w < n && (2 * w + 1) * (2 * w + 1) + dy * dy <= lim2) ++w;
        }
        if (w != runW) {
            if (runW > 0) c.fill(x0 - runW * kPx, y0 + (runY + n) * kPx, 2 * runW * kPx, (y - runY) * kPx, col, alpha);
            runY = y;
            runW = w;
        }
    }
}

inline void dots(Canvas& c, int xa, int ya, int xb, int yb, int gap, uint32_t col, int alpha = 255, int size = kPx) {
    const int dx = xb - xa, dy = yb - ya;
    const int len = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    const int n = len / gap > 1 ? len / gap : 1;
    for (int i = 0; i <= n; ++i) c.fill(snap(xa + dx * i / n), snap(ya + dy * i / n), size, size, col, alpha);
}

// The smear behind a thing that moves fast, over the `len` px it has just come, from its tail at (x, y middle); `dir`
// is the way it goes, +1 right. Without it such a thing is seen in two places.
constexpr int kSmearTicks = cap::kTicksPerStep / 3;   // how far back it reaches: about one picture at 130 BPM
inline void smear(Canvas& c, int x, int y, int dir, int len, int h, uint32_t col) {
    constexpr int kFades = 3;
    if (len < 3 * kPx) return;   // slow enough to follow without one
    for (int k = 0; k < kFades; ++k) {
        const int from = len * k / kFades, w = len * (k + 1) / kFades - from;
        c.fill(dir > 0 ? x - from - w : x + from, y - h / 2, w, h, col, 170 - 55 * k);
    }
}

}   // namespace art
}   // namespace gfx

#endif
