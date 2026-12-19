// Fireflies face: the swarm as dots on a ring, each at its phase (top = flashing), lit for a beat's
// worth of ticks after it flashes. N small fills a frame: the cheap drawing the audit asks for.
#include "gfx/Canvas.h"
#include "worlds/Fireflies.h"
#include "worlds/Q15Sine.h"

namespace worlds {
namespace fireflies {

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int n = s.n > cap::kWorldChannels ? cap::kWorldChannels : s.n;   // a copy: clamp what we index with
    const int cx = a.x + a.w / 2, cy = a.y + a.h / 2;
    const int rad = (a.w < a.h ? a.w : a.h) / 2 - 12;
    if (rad <= 0) return;
    c.stroke(cx - rad, cy - rad, 2 * rad, 2 * rad, 1, accent, true, 96, rad);
    for (int i = 0; i < n; ++i) {
        const uint32_t ph = s.phase[i] - 0x40000000u;   // a flash at the top
        const int x = cx + (int)((int64_t)wmath::cosQ15(ph) * rad >> 15), y = cy + (int)((int64_t)wmath::sinQ15(ph) * rad >> 15);
        const int lit = s.lastFlash[i] < kTicksPerBeat ? 255 - s.lastFlash[i] * 2 : 64;
        const int d = s.lastFlash[i] < kTicksPerBeat / 4 ? 14 : 10;
        c.fill(x - d / 2, y - d / 2, d, d, accent, lit, d / 2);
    }
}

}   // namespace fireflies
}   // namespace worlds
