// Loom faces. `draw` (any rect): the drawdown of this bar of picks, one column a warp, woven rows filled and the
// coming ones faint, the pick being thrown outlined. `face` (the WORLD page): the visual package's cottage loom
// (research/aesthetics/final/nemesis-visual-package/worlds/loom/render.py) over its backdrop. The cloth grows up
// from the breast beam one weft row a pick, and the full cloth winds down behind the beam at each bar of picks; each
// warp band's run of raised picks is one float, full colour with a bright cap at the fell and muted once settled; the
// heddles of the lifted bands stand up. The shuttle flies across the shed laying the weft behind it, and reaches each
// lifted band on the tick it sounds: there the band's float rises and its threads light in the colour of the lane that
// plays it. A pencil draft shows the next four picks above the fell (WEAVE, SHIFT and FLOAT redraw it before they
// land); a chalk tally on the post counts the picks of the repeat (PHASE, REPEAT); the longest float is ringed in
// pencil (TENSION); a thread error rolls a yarn ball off the basket (Mischief). The warp hangs to the beam behind the
// cloth and never changes, so a pick redraws a row, the heddles, the draft and the shuttle: the cheap drawing L19 asks for.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Loom.h"

namespace worlds {
namespace loom {
namespace {
Draft safe(Draft d) {   // a copy of the state may be anything: clamp what the draft functions index and divide with
    if (d.weave >= kWeaves) d.weave = kTwill4;
    if (d.repeat && d.repeat < kRepeatMin) d.repeat = kRepeatMin;
    if (d.repeat > kRepeatMax) d.repeat = kRepeatMax;
    return d;
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    constexpr int kPad = 8;
    const int cw = (a.w - 2 * kPad) / kWarps, rh = (a.h - 2 * kPad) / kRowsShown;
    if (cw < 2 || rh < 2) return;
    const int x0 = a.x + (a.w - cw * kWarps) / 2, y0 = a.y + (a.h - rh * kRowsShown) / 2;
    const int now = s.begun ? (int)(s.pick % kRowsShown) : -1;
    const Draft d = safe(s.d);
    const uint32_t barStart = s.pick - (uint32_t)(now < 0 ? 0 : now);
    for (int r = 0; r < kRowsShown; ++r) {
        const bool woven = r <= now;
        const uint8_t row = woven ? s.cloth[r] : liftedAt(d, barStart + (uint32_t)r);
        const int y = y0 + (kRowsShown - 1 - r) * rh;   // the cloth grows upward from the beam
        for (int w = 0; w < kWarps; ++w)
            if (row >> w & 1) c.fill(x0 + w * cw + 1, y + 1, cw - 2, rh - 2, accent, woven ? 230 : 60);
    }
    if (now >= 0) c.stroke(x0 - 2, y0 + (kRowsShown - 1 - now) * rh - 1, cw * kWarps + 4, rh + 2, 2, accent, false, 255, 2);
}

namespace {
namespace A = gfx::art;
constexpr int kLx0 = 153, kLx1 = 633;   // render.py LX0, LX1: the cloth's edges
constexpr int kBand = (kLx1 - kLx0) / kWarps;   // 60 px: every band edge on the 3 px grid
constexpr int kBeamY = 432, kRowH = 9, kHedY = 129, kWarpTop = 105;
constexpr int kDraftRows = 4;
constexpr int kThreads = 3;              // unwoven threads drawn a band
constexpr int kChannelBits = 24;        // a 0xRRGGBB colour's channels, 8 bits apart
constexpr int kTallyMax = 30;           // chalk marks the post has room for (six groups of five)
constexpr uint32_t kWarpC[kWarps] = {0xb04e3e, 0x4e6a9a, 0xc89a3e, 0x5e8450, 0x84608a, 0xc4744a, 0x4a8e8e, 0x6a5c50};   // madder, woad, weld, sage, heather, rust, teal, walnut
constexpr uint32_t kCream = 0xf2e8d0, kCreamSh = 0xd2c29c, kSettle = 0xe8dcc0, kPencil = 0x3a2a1e, kDraftC = 0x4a3828;
constexpr uint32_t kWoodDk = 0x4e321e, kWood = 0x7e5430, kWoodLit = 0xa8783f, kWoodPale = 0xc8a070, kWoodHi = 0xe8c890, kDeep = 0x3a2616;
constexpr uint32_t kChalk = 0xf6f0e0, kYarn = 0xb4483a, kYarnDk = 0x7a2a20, kYarnLit = 0xd06a50;

// render.py shade(): k256 < 256 darkens toward black, > 256 lightens toward white by (k - 1).
uint32_t shade(uint32_t c, int k256) {
    uint32_t o = 0;
    for (int sh = 0; sh < kChannelBits; sh += 8) {
        const int v = (int)(c >> sh & 255);
        const int r = k256 < 256 ? v * k256 / 256 : v + (255 - v) * (k256 - 256) / 256;
        o |= (uint32_t)(r > 255 ? 255 : r) << sh;
    }
    return o;
}
// render.py mix(): c toward t by k256 / 256.
uint32_t mix(uint32_t c, uint32_t t, int k256) {
    uint32_t o = 0;
    for (int sh = 0; sh < kChannelBits; sh += 8) {
        const int a = (int)(c >> sh & 255), b = (int)(t >> sh & 255);
        o |= (uint32_t)(a + (b - a) * k256 / 256) << sh;
    }
    return o;
}

// A pixel sprite from strings, one char an art pixel; each run of one colour in a row is one fill.
struct Ink { char ch; uint32_t c; };
void sprite(gfx::Canvas& c, int x, int y, const char* const* rows, int nRows, const Ink* ink, int nInk) {
    for (int r = 0; r < nRows; ++r) {
        const char* s = rows[r];
        for (int i = 0; s[i];) {
            int j = i;
            while (s[j] == s[i]) ++j;
            for (int k = 0; k < nInk; ++k)
                if (ink[k].ch == s[i]) c.fill(x + i * A::kPx, y + r * A::kPx, (j - i) * A::kPx, A::kPx, ink[k].c);
            i = j;
        }
    }
}

void spools(gfx::Canvas& c) {   // eight spools on the shelf, one a band, wound in its colour
    for (int w = 0; w < kWarps; ++w) {
        const int x = 735 + w * 21;
        c.fill(x - 3, 306, 18, 27, kDeep, 70);
        c.fill(x, 300, 18, 6, kWoodLit);
        c.fill(x, 327, 18, 6, kWoodLit);
        c.fill(x + 12, 300, 6, 3, 0xd4a468);
        c.fill(x + 3, 306, 12, 21, kWarpC[w]);
        c.fill(x + 9, 306, 3, 21, shade(kWarpC[w], 333));
        c.fill(x + 3, 306, 3, 21, shade(kWarpC[w], 179));
    }
}

// the warp: three threads a band, shaded away from the window, hung to the beam (the cloth covers what is woven)
void warpThreads(gfx::Canvas& c) {
    for (int w = 0; w < kWarps; ++w)
        for (int t = 0; t < kThreads; ++t) {
            const int x = kLx0 + w * kBand + kBand / 2 - 12 + t * 9;
            c.fill(x, kWarpTop, 3, kBeamY - kWarpTop, shade(kWarpC[w], 184));
            c.fill(x + 3, kWarpTop, 3, kBeamY - kWarpTop, kWarpC[w]);
        }
}

// A band the shuttle has just sounded: its threads ring above the fell in the colour of the lane that plays it, and the light runs down them.
constexpr int kRingTicks = 16;
void ring(gfx::Canvas& c, int w, int fell, uint32_t lane, int since) {
    const int lit = A::snap(72 * (kRingTicks - since) / kRingTicks);   // px above the fell
    const int x = kLx0 + w * kBand + 9, y = fell - lit > kWarpTop ? fell - lit : kWarpTop;
    if (fell <= y) return;
    c.fill(x, y, kBand - 18, fell - y, lane, 255, 3);
    for (int t = 0; t < kThreads; ++t) c.fill(x + 9 + t * 9, y, 6, fell - y, mix(lane, 0xffffff, 170));
}

void heddles(gfx::Canvas& c, uint8_t lifted) {   // a heddle frame a band; a lifted band's stands 9 px higher
    for (int w = 0; w < kWarps; ++w) {
        const int x = kLx0 + w * kBand + 9, dy = lifted >> w & 1 ? -9 : 0, wd = kBand - 18;
        c.fill(x - 3, kHedY + dy + 3, wd, 18, kWoodDk, 110);
        c.fill(x, kHedY + dy, wd, 18, kWood, 255, 3);
        c.fill(x + 3, kHedY + dy + 3, wd - 6, 12, kWoodPale);
        c.fill(x + wd - 6, kHedY + dy + 3, 3, 12, kWoodHi);
        c.fill(x + 9, kHedY + dy + 6, wd - 18, 6, kWarpC[w]);
    }
}

// The cloth: a cream weft row a pick, then each band's runs of raised picks as one float (shadow, dark rim, body,
// lit stripe on the window side, the thread line). Rings the longest float when `ringed`. The whole is wound `down` px
// behind the beam; the newest row's weft is laid only from x0 to x1, where the shuttle has been.
void cloth(gfx::Canvas& c, const uint8_t* rows, int n, int down, int weft0, int weft1, bool ringed) {
    const auto above = [](int y) { return y < kBeamY ? y : kBeamY; };
    for (int k = 0; k < n; ++k) {
        const int y = kBeamY + down - (k + 1) * kRowH, x0 = k == n - 1 ? weft0 : kLx0, x1 = k == n - 1 ? weft1 : kLx1;
        if (y >= kBeamY || x1 <= x0) continue;
        c.fill(x0, y, x1 - x0, above(y + kRowH) - y, kCream);
        if (y + kRowH <= kBeamY) c.fill(x0, y + kRowH - 3, x1 - x0, 3, kCreamSh);
    }
    int best = 0, bx = 0, by = 0, bh = 0;
    const int wd = kBand - 18;
    for (int w = 0; w < kWarps; ++w)
        for (int k = 0; k < n;) {
            if (!(rows[k] >> w & 1)) { ++k; continue; }
            int j = k;
            while (j < n && rows[j] >> w & 1) ++j;
            const int x = kLx0 + w * kBand + 9, y1 = above(kBeamY + down - k * kRowH), y0 = kBeamY + down - j * kRowH, h = y1 - y0;
            if (h <= 0) { k = j; continue; }
            const bool fresh = j == n;
            const uint32_t col = fresh ? kWarpC[w] : mix(kWarpC[w], kSettle, 102);
            c.fill(x - 3, y0 + 3, wd, h, 0x5a4630, 70);
            c.fill(x, y0, wd, h, shade(col, 159), 255, 3);
            if (h > 6) {
                c.fill(x + 3, y0 + 3, wd - 6, h - 6, col);
                c.fill(x + wd - 9, y0 + 3, 3, h - 6, shade(col, 333));
            }
            if (h > 12) c.fill(x + wd / 2 - 3, y0 + 6, 3, h - 12, shade(col, 210));
            if (fresh) c.fill(x + 3, y0, wd - 6, 3, shade(col, 397));
            if (j - k > best) { best = j - k; bx = x; by = y0; bh = h; }
            k = j;
        }
    if (ringed && best >= 2) c.stroke(bx - 6, by - 6, wd + 12, bh + 12, 3, kPencil, false, 255, 3);
}

void pencilDraft(gfx::Canvas& c, const Draft& d, uint32_t from, int fell) {   // the next picks, pencil hatching fading upward
    for (int k = 0; k < kDraftRows; ++k) {
        const int y = fell - (k + 1) * kRowH;
        if (y < kHedY + 24) return;
        const uint8_t up = liftedAt(d, from + (uint32_t)k);
        for (int w = 0; w < kWarps; ++w)
            if (up >> w & 1) {
                c.hatch(kLx0 + w * kBand + 9, y, kBand - 18, kRowH, kDraftC, 110 - 22 * k);
                c.stroke(kLx0 + w * kBand + 9, y, kBand - 18, kRowH, 3, kDraftC, false, 150 - 30 * k);
            }
    }
}

void shuttle(gfx::Canvas& c, int x, int y) {   // a 96 x 21 px pixel sprite: dark rim, lit top, a hollow with a cream bobbin
    static const char* const kRows[] = {
        "...kkkkkkkkkkkkkkkkkkkkkkkkk...", ".kkLLLLLLLLLLLLLLLLLLLLLLLLLLkk.", "kWWWWWWWkkkkkkkkkkkkkkkWWWWWWWk", "kWWWWWWWkCCCCCCCCCCCCCkWWWWWWWk",
        "kWWWWWWWkrrrrrrrrrrrrrkWWWWWWWk", ".kkWWWWWkkkkkkkkkkkkkkkWWWWWkk.", "...kkkkkkkkkkkkkkkkkkkkkkkkk..."};
    static const Ink kInk[] = {{'k', kWoodDk}, {'L', 0xd4a468}, {'W', kWoodLit}, {'C', kCream}, {'r', kWarpC[0]}};
    c.fill(x - 6, y + 6, 96, 15, kDeep, 100);
    sprite(c, x, y, kRows, sizeof kRows / sizeof kRows[0], kInk, sizeof kInk / sizeof kInk[0]);
}

void tally(gfx::Canvas& c, int done, int total) {   // REPEAT and PHASE: chalk on the left post, the picks done bold
    for (int i = 0; i < total; ++i) {
        const int g = i / 5, k = i % 5, x = 114 + k * 6, y = 150 + g * 33;
        if (k == 4) {
            if (i < done) A::dots(c, 111, y + 18, 138, y + 3, 3, kChalk);
            continue;
        }
        c.fill(x, y, 3, 21, kChalk, i < done ? 255 : 80);
    }
}

// Jordan's two cats asleep in the yarn basket, peeking over its rim (backdrop: rim at y 401, x 753..888): the tuxedo,
// black over its ears and one eye, and the long-haired ginger, eyes shut. When a thread error rolls a ball off the basket the
// tuxedo's eyes follow it. Still otherwise (no idle motion), so they cost nothing between thread errors.
void cats(gfx::Canvas& c, bool watching) {
    static const char* const kTux[] = {
        "...k.......k........", "..kBk.....kBk.......", ".kBBBkkkkkBBBk......", ".kBBBBBBBBBBBk......", "kBBBBBBBBBWWBBkkkk..",
        "kBBgeBBBWgeWWBkBBBk.", "kBBBBBBWWWWWWBBBBBBk", "kBBBBBWWWpWWWWBBBBBk", ".kBBBWWWWWWWWBBBBBBk", "..kWWWWWWWWWWBBWWBBk",
        ".kWWWWWWWWWWBBWWWWBk"};
    static const char* const kTuxEyes[] = {"kBBgeBBBWgeWWBkBBBk.", "kBBegBBBWegWWBkBBBk."};   // row 5: ahead, or to the left
    static const char* const kGinger[] = {
        ".....k........k.......", "....kOk......kOk......", "...kOOOkkkkkkOOOk.....", "...kOcOOOoOoOOcOk.....",
        "..kOOOOOoOoOOOOOOkkk..", ".kOOOOkkOOOOkkOOOOook.", "kcOOOOOOCCpCCOOOOOOoOk", "kCcOOOOCCCCCCCOOOOcOOk",
        ".kCcOCCCCCCCCCCOcOoOok", "kCCCCCCCCCCCCCCcOOOOOk", ".kCCCCCCCCCCCCCCOOoOOk"};
    static const Ink kFur[] = {{'k', 0x2a2018}, {'B', 0x2e2c34}, {'W', 0xf2eee4}, {'g', 0xa8c86a}, {'e', 0x1a1a1a}, {'p', 0xe89898},
                               {'O', 0xe2a462}, {'o', 0xc08046}, {'c', 0xf0c890}, {'C', 0xf6e4c4}};
    constexpr int kRimY = 399, kTuxRows = sizeof kTux / sizeof kTux[0], kGinRows = sizeof kGinger / sizeof kGinger[0];
    const char* tux[kTuxRows];
    for (int r = 0; r < kTuxRows; ++r) tux[r] = kTux[r];
    tux[5] = kTuxEyes[watching ? 1 : 0];
    sprite(c, 756, kRimY - kTuxRows * A::kPx, tux, kTuxRows, kFur, sizeof kFur / sizeof kFur[0]);
    sprite(c, 819, kRimY - kGinRows * A::kPx, kGinger, kGinRows, kFur, sizeof kFur / sizeof kFur[0]);
}

void yarnBall(gfx::Canvas& c, int roll) {   // a thread error: a yarn ball rolls off the basket, trailing its thread
    const int x = A::snap(696 - roll * 3), y = 447;
    A::dots(c, x, y - 6, 777, 410, 6, kYarn);
    c.fill(x - 9, y + 12, 33, 6, kDeep, 90);
    A::disc(c, x, y, 15, kYarnDk);
    A::disc(c, x - 1, y - 1, 12, kYarn);
    A::disc(c, x + 3, y - 3, 6, kYarnLit);
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect a) {
    const State& s = *static_cast<const State*>(in.st);
    (void)a;   // the scene is laid out on the full screen, as its backdrop is
    const Draft d = safe(s.d);
    const int row = (int)(s.pick % kRowsShown), u = s.sub < cap::kTicksPerStep ? s.sub : cap::kTicksPerStep - 1;
    const int flown = !s.begun ? 0 : u < kFlight ? u : kFlight;   // of kFlight: the shuttle's way across the shed

    // the cloth as woven; on the first pick of a bar the last bar's cloth winds down behind the beam, that pick on top of it
    uint8_t rows[kRowsShown];
    int n = s.begun ? row + 1 : 0, down = 0;
    if (s.begun && !row && s.pick) {
        n = kRowsShown;
        for (int k = 0; k < n; ++k) rows[k] = s.cloth[(k + 1) % kRowsShown];
        const int go = (u + 1) * 256 / cap::kTicksPerStep, soft = go * go * (768 - 2 * go) >> 16;   // eased both ends
        down = (kRowsShown - 1) * kRowH * soft / 256;
    } else {
        for (int k = 0; k < n; ++k) rows[k] = s.cloth[k];
    }
    const int fell = kBeamY + down - n * kRowH;
    const bool back = s.pick & 1;   // odd picks fly right to left (crossAt)
    constexpr int kShuttleW = 96;
    const int left = kLx0 + 6, right = kLx1 - kShuttleW - 6, way = (right - left) * flown / kFlight;
    const int x = !s.begun ? left : back ? right - way : left + way, mid = x + kShuttleW / 2;
    const bool landed = flown >= kFlight;
    if (n) rows[n - 1] &= s.sounded;   // a float rises as the shuttle sounds it

    spools(c);
    warpThreads(c);
    heddles(c, s.lifted);
    for (int w = 0; w < kWarps; ++w) {
        const int since = u - (int)crossAt(s.pick, w);
        if (in.lane[w] && (s.sounded >> w & 1) && since >= 0 && since < kRingTicks) ring(c, w, fell, in.lane[w], since);
    }
    cloth(c, rows, n, down, back && !landed ? mid : kLx0, back || landed ? kLx1 : mid, in.readings[0] >= 65535 / 4 * 3);   // ring it from three picks over (TENSION reads a beat-long float as full)
    pencilDraft(c, d, s.pick + (s.begun ? 1u : 0u), fell);
    const int from = u - A::kSmearTicks, wasWay = from <= 0 ? 0 : (right - left) * (from < (int)kFlight ? from : (int)kFlight) / (int)kFlight;
    A::smear(c, back ? x + kShuttleW - 6 : x + 6, fell + 1, back ? -1 : 1, way - wasWay, 15, kWoodDk);
    shuttle(c, x, fell - 9);
    const int per = period(d);
    const int total = per < kTallyMax ? per : kTallyMax;
    tally(c, s.begun ? (int)(s.pick % (uint32_t)per) % total + 1 : 0, total);
    const bool rolling = s.sinceSlip < kTicksPerBeat;
    cats(c, rolling);
    if (rolling) yarnBall(c, s.sinceSlip / cap::kTicksPerStep);
}

}   // namespace loom
}   // namespace worlds
