// Sandpile face: the pile seen from above, one block per cell, brighter the more grains it holds; a dammed
// cell (four or more, waiting for the release) is full and swells; the last grain's cell is ringed, and a wave
// throws dust (a ring round the square) for a 16th. The square is static between grains, so a frame changes one
// cell at a time while the pile loads and all of it only on a release: the cheap drawing design L19 asks for.
// The designed desert scene is the view stream's (U04); this face keeps the kernel's state legible.
#include "gfx/Canvas.h"
#include "worlds/Sandpile.h"

namespace worlds {
namespace sandpile {

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int n = s.n < 1 ? 1 : s.n > kSide ? kSide : s.n;   // a copy: clamp what we index with
    constexpr int kPad = 12;
    const int room = (a.w < a.h ? a.w : a.h) - 2 * kPad;
    const int pitch = room / n;
    if (pitch < 4) return;
    const int x0 = a.x + (a.w - pitch * n) / 2, y0 = a.y + (a.h - pitch * n) / 2;
    if (s.dust < cap::kTicksPerStep) c.stroke(x0 - 4, y0 - 4, pitch * n + 8, pitch * n + 8, 2, accent, true, 200 - s.dust * 6, 6);
    for (int r = 0; r < n; ++r)
        for (int x = 0; x < n; ++x) {
            const int v = s.cell[r * kSide + x];
            const bool dammed = v >= 4;
            const int inset = dammed ? 1 : 4;
            const int alpha = dammed ? 255 : 40 + 52 * v;
            c.fill(x0 + x * pitch + inset, y0 + r * pitch + inset, pitch - 2 * inset, pitch - 2 * inset, accent, alpha, pitch / 6);
        }
    const int ld = s.lastDrop % kSide, lr = s.lastDrop / kSide;
    if (ld < n && lr < n) c.stroke(x0 + ld * pitch, y0 + lr * pitch, pitch, pitch, 2, accent, false, 255, pitch / 6);
}

}   // namespace sandpile
}   // namespace worlds
