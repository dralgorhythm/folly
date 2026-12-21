// Aftershock face: the corridor seen face on. Two stone walls (courses of blocks, their inner faces lit), one faint rule per roll's lane,
// the listener as a small standing figure, and each live roll as a ripple: a pixel arc bowed the way it flies (out to its wall, then back),
// with a fainter echo behind it, taller and brighter the louder the roll. Everything but the ripples is static; at most kPulses arcs move:
// the cheap drawing design L19 asks for.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Aftershock.h"
#include "worlds/Q15Sine.h"

namespace worlds {
namespace aftershock {

namespace {
namespace A = gfx::art;
constexpr uint32_t kStone = 0x2d2530, kJoint = 0x14111a, kLitFace = 0x6a5658, kRule = 0x2a2420, kFigure = 0x8a7e6e;

// A ripple at (x, y): an arc of a ring of radius r bowed toward `dir` (+1 right, -1 left), its centre behind it, and two fainter rings behind
// (the shock's echoes), each a step smaller.
void ripple(gfx::Canvas& c, int x, int y, int r, int dir, uint32_t col, int alpha) {
    const int cx = x - dir * r;   // the ring's centre, behind the front
    for (int e = 0; e < 3; ++e) {   // count-ok: the ripple and its two echoes
        const int rr = r - e * 9, ea = alpha >> e;
        if (rr < 6) break;
        for (int dy = -rr * 13 / 16; dy <= rr * 13 / 16; dy += A::kPx) {   // the arc's rows, to about 54 degrees either side
            const int dx = (int)wmath::isqrt64((uint64_t)(rr * rr - dy * dy));
            c.fill(A::snap(cx + dir * dx), A::snap(y + dy), A::kPx, A::kPx, col, ea);
        }
    }
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    constexpr int kWall = 15, kPad = 12;
    const int inner = a.w - 2 * (kPad + kWall);
    if (inner <= 0 || a.h <= 2 * kPad) return;
    const int x0 = a.x + kPad + kWall, top = a.y + kPad, hgt = a.h - 2 * kPad;
    // the walls: stone in courses, the joints staggered, the inner face catching the light
    for (int side = 0; side < 2; ++side) {   // count-ok: the corridor's two walls
        const int wx = side ? x0 + inner : a.x + kPad;
        c.fill(wx, top, kWall, hgt, kStone);
        for (int y = top + 18, k = 0; y < top + hgt; y += 18, ++k) {
            c.fill(wx, y, kWall, A::kPx, kJoint);
            c.fill(wx + (k & 1 ? 9 : 3), y - 18, A::kPx, 18, kJoint);
        }
        c.fill(side ? wx : wx + kWall - A::kPx, top, A::kPx, hgt, kLitFace);
    }
    const int lane = hgt / kPulses;
    for (int i = 0; i < kPulses; ++i) A::dots(c, x0 + 6, top + lane * i + lane / 2, x0 + inner - 6, top + lane * i + lane / 2, 15, kRule, 255);
    const int q = s.position > 128 ? 128 : s.position;   // a copy: clamp everything derived from it
    const int listen = A::snap(x0 + inner * q / 128);
    // the listener: a small figure standing on the floor, its head lit
    const int fy = top + 2 * lane - 15;   // between the middle lanes
    c.fill(listen - 3, fy + 9, 6, 18, kFigure);
    c.fill(listen - 6, fy + 27, 12, 3, kFigure);
    A::disc(c, listen, fy + 3, 5, accent);
    for (int i = 0; i < kPulses; ++i) {
        const Pulse& p = s.p[i];
        if (!p.wQ8 || !p.gap) continue;
        const int wait = p.wait > p.gap ? p.gap : p.wait;
        const int f = (p.gap - wait) * 256 / p.gap;              // 0..255 through the flight
        const int tri = f < 128 ? f * 2 : (256 - f) * 2;         // 0 at the listener, 256 at the wall
        const int wall = p.side ? x0 + inner : x0;
        const int x = listen + (wall - listen) * tri / 256;
        const int y = top + lane * i + lane / 2;
        const int v = p.vel > 127 ? 127 : p.vel;
        const int out = p.side ? 1 : -1, dir = f < 128 ? out : -out;   // out toward its wall, then home
        ripple(c, x, y, 18 + v / 6, dir, accent, 128 + v);
    }
}

}   // namespace aftershock
}   // namespace worlds
