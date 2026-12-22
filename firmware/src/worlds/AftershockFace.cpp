// Aftershock face: the corridor seen face on. Two stone walls (courses of blocks, their inner faces lit), one faint rule per roll's lane,
// the listener standing between them, and each live roll as a ripple: a pixel arc bowed the way it flies (out to its wall, then back), with
// fainter echoes behind it, taller and brighter the louder the roll. A roll sounds when it is back at the listener.
// On the WORLD page the corridor is larger, a ripple wears the colour of the lane it will play when it gets back, the listener lights in that
// colour as it lands, and the wall lights where a ripple turns. Everything but the ripples is static; at most kPulses arcs move: the cheap
// drawing design L19 asks for.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Aftershock.h"
#include "worlds/Q15Sine.h"

namespace worlds {
namespace aftershock {

namespace {
namespace A = gfx::art;
constexpr uint32_t kStone = 0x2d2530, kJoint = 0x14111a, kLitFace = 0x6a5658, kRule = 0x2a2420, kFigure = 0x8a7e6e, kUnheard = 0x7a6e62, kSkin = 0xd8b08c, kScarf = 0xc0563c;
constexpr int kHeardTicks = 14;   // how long the listener shows an echo, and a wall a turn

// A ripple at (x, y): an arc of a ring of radius r bowed toward `dir` (+1 right, -1 left), its centre behind it, and two fainter rings behind
// (the shock's echoes), each a step smaller. `px`: the size of its marks.
void ripple(gfx::Canvas& c, int x, int y, int r, int dir, uint32_t col, int alpha, int px) {
    const int cx = x - dir * r;   // the ring's centre, behind the front
    for (int e = 0; e < 3; ++e) {   // count-ok: the ripple and its two echoes
        const int rr = r - e * 3 * px, ea = alpha >> e;
        if (rr < 2 * px) break;
        for (int k = -(rr * 13 / 16) / px; k <= (rr * 13 / 16) / px; ++k) {   // the arc's rows, to about 54 degrees either side
            const int dy = k * px, dx = (int)wmath::isqrt64((uint64_t)(rr * rr - dy * dy));
            c.fill(cx + dir * A::snap(dx), y + dy, px, px, col, ea);
        }
    }
}

// The listener on the floor of the corridor, art-pixel legs, coat and scarf, facing us; the head is drawn apart, as it lights.
void listener(gfx::Canvas& c, int x, int y, int k) {   // k: the size of its marks; (x, y): the middle of its feet
    c.fill(x - 5 * k, y, 10 * k, k, kStone);           // its shadow
    c.fill(x - 2 * k, y - 4 * k, k, 4 * k, kFigure);
    c.fill(x + k, y - 4 * k, k, 4 * k, kFigure);
    c.fill(x - 3 * k, y - 12 * k, 6 * k, 9 * k, kFigure);
    c.fill(x - 3 * k, y - 12 * k, k, 9 * k, kLitFace);
    c.fill(x - 2 * k, y - 13 * k, 4 * k, k, kScarf);
}

// `lanes`: a colour a channel (0: no lane plays it), or none for the small face, which is all accent.
void scene(const State& s, gfx::Canvas& c, WorldRect a, uint32_t accent, const uint32_t* lanes) {
    const bool big = lanes;
    const int wall = big ? 48 : 15, course = big ? 36 : 18, pad = 12, px = big ? 2 * A::kPx : A::kPx;
    const int inner = a.w - 2 * (pad + wall);
    if (inner <= 0 || a.h <= 2 * pad) return;
    const int x0 = a.x + pad + wall, top = a.y + pad, hgt = a.h - 2 * pad;
    const int laneH = hgt / kPulses;
    // the walls: stone in courses, the joints staggered, the inner face catching the light
    for (int side = 0; side < 2; ++side) {   // count-ok: the corridor's two walls
        const int wx = side ? x0 + inner : a.x + pad;
        c.fill(wx, top, wall, hgt, kStone);
        for (int y = top + course, k = 0; y <= top + hgt; y += course, ++k) {
            c.fill(wx, y, wall, A::kPx, kJoint);
            c.fill(wx + (k & 1 ? wall * 3 / 5 : wall / 5), y - course, A::kPx, course, kJoint);
        }
        c.fill(side ? wx : wx + wall - A::kPx, top, A::kPx, hgt, kLitFace);
    }
    for (int i = 0; i < kPulses; ++i) A::dots(c, x0 + 6, top + laneH * i + laneH / 2, x0 + inner - 6, top + laneH * i + laneH / 2, 15, kRule, 255);
    const int q = s.position > 128 ? 128 : s.position;   // a copy: clamp everything derived from it
    const int listen = A::snap(x0 + inner * q / 128);

    // the listener; a roll that crosses their line sounds
    uint32_t heard = 0;
    int since = kHeardTicks;
    for (int ch = 0; big && ch < kChannels; ++ch)
        if (lanes[ch] && s.quiet[ch] < since) { since = s.quiet[ch]; heard = lanes[ch]; }
    const int k = big ? 2 * A::kPx : A::kPx / 2 + 1, feet = big ? top + hgt - 6 : top + 2 * laneH + 15, headY = feet - 16 * k;
    if (big) A::dots(c, listen, top, listen, headY - 6 * k, 12, heard ? heard : kLitFace, heard ? 255 : 150);
    if (heard) A::disc(c, listen, headY, 54 - since, heard, 90);
    listener(c, listen, feet, k);
    A::disc(c, listen, headY, 3 * k, heard ? heard : big ? kSkin : accent);

    for (int i = 0; i < kPulses; ++i) {
        const Pulse& p = s.p[i];
        if (!p.wQ8 || !p.gap) continue;
        const int wait = p.wait > p.gap ? p.gap : p.wait;
        const int f = (int)((uint32_t)(p.gap - wait) * 1024 / p.gap);   // 0..1023 through the flight
        const int tri = f < 512 ? f * 2 : (1024 - f) * 2;               // 0 at the listener, 1024 at the wall
        const int far = p.side ? x0 + inner : x0;
        const int x = listen + (far - listen) * tri / 1024;
        const int y = top + laneH * i + laneH / 2;
        const int v = p.vel > 127 ? 127 : p.vel;
        const int out = p.side ? 1 : -1, dir = f < 512 ? out : -out;   // out toward its wall, then home
        const int ch = p.bounce < kTail ? p.bounce : (int)kTail;       // the channel it sounds on when it is back
        const uint32_t col = !big ? accent : lanes[ch] ? lanes[ch] : kUnheard;
        const int turned = p.gap / 2 - wait;                           // ticks since it left its wall
        if (big && turned >= 0 && turned < kHeardTicks) c.fill(p.side ? far : far - 2 * A::kPx, y - laneH / 4, 2 * A::kPx, laneH / 2, col, 255 - 12 * turned);
        ripple(c, x, y, big ? 24 + v / 5 : 18 + v / 6, dir, col, 128 + v, px);
    }
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) { scene(*static_cast<const State*>(st), c, a, accent, nullptr); }

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    scene(*static_cast<const State*>(in.st), c, WorldRect{0, 78, gfx::kWidth, 366}, in.accent, in.lane);   // between the page's two rows of capsules
}

}   // namespace aftershock
}   // namespace worlds
