// Constellation face: the sky's stars that LIMIT lets through, in the strip TILT holds under the line, laid out as the cycle (one
// sector after another, left to right) with the line moving across them: the sky never moves, only the line, so a frame changes
// the line's column and the stars it lights (audit 04: "move the line, not the sky"). The line glides through each step. A star sounds on the step
// that holds it, so the line runs half a step ahead: it is never further than that from the star it sounds. A thread runs from the line to each
// star it has just sounded, in the lane's colour.
// Every index from the copy is clamped.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "worlds/Constellation.h"

namespace worlds {
namespace constellation {
namespace {
namespace A = gfx::art;
constexpr Tick kFlashTicks = kTicksPerBeat;   // how long a sounded star glows, less and less
constexpr int kEnds = 3;                         // art pixels a line of the figure stays off its stars
constexpr uint32_t kFigureC = 0xa8b4e0;
constexpr int kTrail = 5;                        // a shooting star's dashes, its head last
constexpr uint32_t kStarC = 0xd8dce8, kCream = 0xf2ecd2, kRust = 0xd0603c, kEmber = 0xe88a50, kLineC = 0xf0e0b0, kRule = 0x8890c0, kInk = 0x1c2444;
constexpr uint8_t kBright = 60, kMid = 85;   // magnitude bytes: V 1 and V 2.25

struct Layout { int x0, w, y0, h; };   // the sky's rect: sectors left to right, the strip's north edge at y0

int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// One sky as `area` draws it: where each heard star sits; f(x, y, star index, star) for each.
template <class F>
void eachStar(const State& s, const uint8_t* knobs, const Layout& l, F f) {
    const int sky = s.sky < skies() ? s.sky : 0, n = skyRow(sky).sectors;
    const int centre = tiltCentre(knobs[kTilt]);
    const uint8_t limit = limitMag(knobs[kLimit]);
    for (int sec = 0; sec < n; ++sec) {
        int m, first;
        const Star* st = sectorStars(sky, sec, m, &first);
        for (int j = 0; j < m; ++j) {
            if (st[j].mag > limit || channelOf(st[j].lat, centre) < 0) continue;
            const int x = l.x0 + (int)((int64_t)(sec * 256 + st[j].place) * l.w / (n * 256));
            const int y = l.y0 + (centre + 45 - st[j].lat) * l.h / 90;
            f(x, y, first + j, st[j]);
        }
    }
}

// The line's column: the step it is on and how far through it, over the cycle.
int lineX(const State& s, const Layout& l) {
    const int sky = s.sky < skies() ? s.sky : 0;
    const int cycle = skyRow(sky).sectors * (s.sps < 1 ? 1 : s.sps > 8 ? 8 : s.sps);
    return l.x0 + (int)(((int64_t)(s.at % cycle) * cap::kTicksPerStep + s.t % cap::kTicksPerStep + cap::kTicksPerStep / 2) * l.w / (cycle * cap::kTicksPerStep));
}

int litBy(const State& s, int index, int rest = 0) {   // the channel this star has just sounded on, or -1
    for (int ch = 0; ch < cap::kWorldChannels; ++ch)
        if (s.lit[ch] == index && s.age[ch] + rest < (int)kFlashTicks) return ch;
    return -1;
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {   // the small face: the line's sector, its stars, the line crossing it
    const State& s = *static_cast<const State*>(st);
    constexpr int kPad = 8;
    if (a.w < 4 * kPad || a.h < 4 * kPad) return;
    const int sky = s.sky < skies() ? s.sky : 0, sps = s.sps < 1 ? 1 : s.sps > 8 ? 8 : s.sps;
    const int at = s.at % (skyRow(sky).sectors * sps);
    const Layout l{a.x + kPad, a.w - 2 * kPad, a.y + kPad, a.h - 2 * kPad};
    int n, first;
    const Star* stars = sectorStars(sky, at / sps, n, &first);
    for (int j = 0; j < n; ++j) {
        if (channelOf(stars[j].lat, 0) < 0) continue;   // the middle strip (the small face has no knobs)
        const int x = l.x0 + stars[j].place * l.w / 256, y = l.y0 + (45 - stars[j].lat) * l.h / 90;
        const int d = stars[j].mag <= kMid ? 4 : 2;
        c.fill(x - d / 2, y - d / 2, d, d, accent, litBy(s, first + j) >= 0 ? 255 : 90);
    }
    c.fill(l.x0 + (at % sps) * l.w / sps, l.y0, 2, l.h, accent, 160);
}

// ---- the WORLD page's scene: the visual package's block-print night (worlds/constellation), over its backdrop. Sector ticks along the
// top (the line's sector in rust), the strip's edges as dotted rules, the lane's strip between finer dotted rules, the stars by brightness, a sounded star
// a glow in its lane's colour that fades, the line with its lantern, a shooting star when Mischief throws one. The farmhouse has one
// window lit, in the backdrop: somebody is up.
void face(const FaceIn& in, gfx::Canvas& c, WorldRect area) {
    const State& s = *static_cast<const State*>(in.st);
    (void)area;   // the scene is laid out on the full screen, as its backdrop is
    constexpr Layout l{48, 888, 84, 180};
    const int sky = s.sky < skies() ? s.sky : 0, sectors = skyRow(sky).sectors;
    const int sps = s.sps < 1 ? 1 : s.sps > 8 ? 8 : s.sps;
    const int lx = lineX(s, l);
    const int here = (s.at % (sectors * sps)) / sps;

    for (int k = 0; k <= sectors; ++k) {   // sector ticks
        const int x = A::snap(l.x0 + k * l.w / sectors);
        const bool on = k == here;
        c.fill(x, on ? 60 : 63, 3, on ? 12 : 6, on ? kRust : kCream, on ? 255 : 110);
    }
    A::dots(c, l.x0, l.y0 - 6, l.x0 + l.w, l.y0 - 6, 18, kRule, 120);
    A::dots(c, l.x0, l.y0 + l.h + 6, l.x0 + l.w, l.y0 + l.h + 6, 18, kRule, 120);
    if (in.channel < cap::kWorldChannels) {   // the lane's strip (channel 0 = the north edge, at the top)
        const int y = l.y0 + in.channel * l.h / cap::kWorldChannels, h = l.h / cap::kWorldChannels;   // its edges as dotted rules, a
        A::dots(c, l.x0, y, l.x0 + l.w, y, 12, kCream, 90);                                                   // flat shaded band read as a glitch
        A::dots(c, l.x0 + 6, y + h - 3, l.x0 + l.w, y + h - 3, 12, kCream, 90);
    }
    // the figure the song draws: the last stars to sound, joined in dashes, each older line dimmer
    int fx[kFigure], fy[kFigure];
    for (int& x : fx) x = -1;
    const int nFigure = s.nFigure < kFigure ? s.nFigure : kFigure;
    eachStar(s, in.knobs, l, [&](int x, int y, int i, const Star&) {
        for (int k = 0; k < nFigure; ++k) if (s.figure[k] == i) fx[k] = x, fy[k] = y;
    });
    for (int k = 1; k < nFigure; ++k) {
        if (fx[k] < 0 || fx[k - 1] < 0) continue;   // LIMIT or TILT has let go of it
        const int dx = fx[k] - fx[k - 1], dy = fy[k] - fy[k - 1], wide = dx < 0 ? -dx : dx, tall = dy < 0 ? -dy : dy;
        if (wide > l.w / 4) continue;   // (not across the sky, when the line has gone round)
        const int n = (wide > tall ? wide : tall) / A::kPx;
        for (int i = kEnds; i <= n - kEnds; ++i)
            if ((i - kEnds) % 5 < 3) c.fill(A::snap(fx[k - 1] + dx * i / n), A::snap(fy[k - 1] + dy * i / n), A::kPx, A::kPx, kFigureC, 240 - 36 * (k - 1));   // three on, two off
    }
    eachStar(s, in.knobs, l, [&](int x, int y, int i, const Star& st) {
        x = A::snap(x); y = A::snap(y);
        const int ch = litBy(s, i, in.rest);
        if (ch >= 0) {
            const uint32_t col = in.lane[ch] ? in.lane[ch] : kStarC;   // the lane that plays it; starlight when none does
            const int left = 256 - (s.age[ch] + in.rest) * 256 / (int)kFlashTicks, k = left * left >> 8;   // of 256: how much of its light is left, going fast at first as a struck sound does
            // a sparkle, not a disc (a disc read as a balloon): long arms that draw in as it fades, short diagonal glints, a cream heart
            const int arm = (2 + (7 * k >> 8)) * A::kPx;
            if (in.lane[ch] && k > 40) {   // the thread from the line
                const int from = x < lx ? x : lx, to = x < lx ? lx : x;
                if (to - from < l.w / 2) c.fill(from, y, to - from, A::kPx, col, 200 * k >> 8);   // (not across the sky, when the line has gone round)
            }
            c.fill(x - arm, y, 2 * arm + A::kPx, A::kPx, col, 110 + (145 * k >> 8));
            c.fill(x, y - arm, A::kPx, 2 * arm + A::kPx, col, 110 + (145 * k >> 8));
            c.fill(x - 3, y - 3, 9, 9, col, 110 + (145 * k >> 8));
            for (int q = 0; q < 4; ++q)   // count-ok: the four diagonal glints
                c.fill(x + (q & 1 ? 6 : -6), y + (q & 2 ? 6 : -6), A::kPx, A::kPx, col, 220 * k >> 8);
            c.fill(x, y, 3, 3, kCream);
        } else if (st.mag <= kBright) {   // a printed star: a cross of glints on a sky-ink pad
            c.fill(x - 3, y - 3, 9, 9, kInk, 200);
            c.fill(x - 6, y, 15, 3, kStarC, 220);
            c.fill(x, y - 6, 3, 15, kStarC, 220);
            c.fill(x, y, 3, 3, kCream);
        } else if (st.mag <= kMid) {
            c.fill(x - 3, y - 3, 9, 9, kInk, 160);
            c.fill(x, y, 3, 3, kCream);
        } else {
            c.fill(x, y, 3, 3, kStarC, 235);
        }
    });
    constexpr int kFalls = 5;
    for (int i = 0; i < kFalls; ++i) c.fill(lx, l.y0 - 12 + (l.h + 36) * i / kFalls, 3, (l.h + 36) / kFalls + 1, kLineC, 200 - 32 * i);   // the line, a light that falls from the sky, and its lantern at the foot
    for (int q = 0; q < 4; ++q)   // count-ok: the lantern's four glints (a soft disc read as a bubble)
        c.fill(lx + (q & 1 ? 12 : -12), l.y0 + l.h + 33 + (q & 2 ? 12 : -12), A::kPx, A::kPx, kEmber, 140);
    c.fill(lx - 6, l.y0 + l.h + 27, 15, 15, 0x3a2a20);
    c.fill(lx - 3, l.y0 + l.h + 30, 9, 9, 0xf0b060);
    if (const int age = s.meteorAge + in.rest; age < (int)kTicksPerBeat) {   // a shooting star, falling through the strips as they sound
        const int fallen = age * 3 / 2;   // it falls as it fades
        const int y = l.y0 + age * l.h / (int)kTicksPerBeat, x = clampi(lx - 120, l.x0, l.x0 + l.w - 240) + fallen;
        const int fade = 255 - age * 2;
        for (int k = 0; k < kTrail; ++k) c.fill(x + 18 * k, y + 9 * k, 12, 3, k == kTrail - 1 ? kCream : kLineC, fade * (k + 1) / kTrail);
    }
    if (in.pets) {   // Milo and Tiny on the farmhouse roof, watching the line go over
        constexpr int kRidgeY = 282, kMiloX = 135, kTinyX = 174, kNight = 215;
        const int look = lx < kMiloX ? 0 : lx > kTinyX + 42 ? 2 : 1;   // its frame: left, ahead, right
        in.pets->draw(c, gfx::pets::kMiloBack, look + 3 * in.pets->wags(0, 2), kMiloX, kRidgeY, 0, kNight);
        in.pets->draw(c, gfx::pets::kTinyBack, 2 - look + 3 * in.pets->wags(1, 2), kTinyX, kRidgeY, gfx::Canvas::kMirror, kNight);
    }
}

}   // namespace constellation
}   // namespace worlds
