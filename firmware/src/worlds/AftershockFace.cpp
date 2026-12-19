// Aftershock face: the corridor as two walls, the listener as a tick between them, and one dot per live
// roll flying out to a wall and back, its size the roll's loudness. Rolls stack top to bottom. A static
// frame and at most kPulses moving marks: the cheap drawing design L19 asks for.
#include "gfx/Canvas.h"
#include "worlds/Aftershock.h"

namespace worlds {
namespace aftershock {

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    constexpr int kWall = 4, kPad = 12;
    const int inner = a.w - 2 * (kPad + kWall);
    if (inner <= 0 || a.h <= 2 * kPad) return;
    const int x0 = a.x + kPad + kWall;
    c.fill(a.x + kPad, a.y + kPad, kWall, a.h - 2 * kPad, accent, 160);
    c.fill(x0 + inner, a.y + kPad, kWall, a.h - 2 * kPad, accent, 160);
    const int lane = (a.h - 2 * kPad) / kPulses;
    const int q = s.position > 128 ? 128 : s.position;   // a copy: clamp everything derived from it
    const int listen = x0 + inner * q / 128;
    for (int i = 0; i < kPulses; ++i) {
        const Pulse& p = s.p[i];
        if (!p.wQ8 || !p.gap) continue;
        const int wait = p.wait > p.gap ? p.gap : p.wait;
        const int f = (p.gap - wait) * 256 / p.gap;              // 0..255 through the flight
        const int tri = f < 128 ? f * 2 : (256 - f) * 2;         // 0 at the listener, 256 at the wall
        const int wall = p.side ? x0 + inner : x0;
        const int x = listen + (wall - listen) * tri / 256;
        const int y = a.y + kPad + lane * i + lane / 2;
        const int d = 6 + (p.vel > 127 ? 127 : p.vel) / 8;
        c.fill(listen - 1, y - lane / 4, 2, lane / 2, accent, 64);
        c.fill(x - d / 2, y - d / 2, d, d, accent, 96 + (p.vel > 127 ? 127 : p.vel), d / 2);
    }
}

}   // namespace aftershock
}   // namespace worlds
