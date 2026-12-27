#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// CRUSH's place. The set and the room are the backdrop. The game on its screen is a sheet of its own, worked out a picture at a time in fifteen numbers, and the
// colours they stand for are what BITS changes; so the crushed picture and the clean one are the same sheet, shown with two palettes.
namespace gfx::scenes {
namespace {

constexpr int kSX = 78, kSY = 34, kSW = 148, kSH = 100;             // the screen, art pixels: as tools/art/television.py has it
constexpr int kLargest = 7, kSteps = 8, kFernX = 40, kEach = 42;    // the largest block, BITS' steps; where Fern runs; a flower every so far
constexpr int kSeams[] = {24, 46};                                  // the last rows of the sky's bands: over them three rows of dots
constexpr int kKept = 256;                                          // columns of the ground
constexpr float kPace = 0.072f;                                     // columns a ms
constexpr Figure kFern[] = {{150, 1, 67, 43}, {218, 1, 67, 43}, {150, 45, 67, 43}, {218, 45, 67, 43}};
constexpr int kCatW = 32, kCatH = 36, kCatsAt = 106, kCatEach = 34, kCatDown = 37;

enum Ink : uint8_t { CLEAR, SK0, SK1, SK2, SUN, M0, M1, G0, G1, G2, F0, F1, F2, F3, VEST, INK, kInks };
static_assert(kInks == kBackdropColours, "the game has a colour for each");

// BITS: every step by hand, so that Fern stands off the sky and the ground in each. At last a hand-held's two greens
constexpr uint32_t kColours[kSteps][kInks] = {
    {0, 0x3c3c78, 0x7c5c9c, 0xe89c88, 0xffe0a0, 0x504880, 0x6c5c98, 0x1c4048, 0x2c6450, 0x6c9c58, 0xb04c1c, 0xe07c30, 0xf8bc6c, 0x702c1c, 0x38b0a4, 0x18101c},
    {0, 0x3c3c78, 0x7c5c9c, 0xe89c88, 0xffe0a0, 0x5c5090, 0x5c5090, 0x1c4048, 0x2c6450, 0x6c9c58, 0xb04c1c, 0xe07c30, 0xf8bc6c, 0x702c1c, 0x38b0a4, 0x18101c},
    {0, 0x484084, 0x8c64a0, 0xf0a88c, 0xffe0a0, 0x54488c, 0x54488c, 0x24584c, 0x24584c, 0x6c9c58, 0xc85c24, 0xc85c24, 0xf0a88c, 0x501c18, 0x6c9c58, 0x501c18},
    {0, 0x5c5090, 0xa878a4, 0xffd49c, 0xffd49c, 0x5c5090, 0x5c5090, 0x24584c, 0x24584c, 0x6c9c58, 0xd06428, 0xd06428, 0xffd49c, 0x381418, 0x6c9c58, 0x381418},
    {0, 0x9c84b4, 0x9c84b4, 0xffe0b0, 0xffe0b0, 0x6c6098, 0x6c6098, 0x3c7858, 0x3c7858, 0x3c7858, 0x401c20, 0x401c20, 0xffe0b0, 0x401c20, 0x3c7858, 0x401c20},
    {0, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xa8bc74, 0xa8bc74, 0x64945c, 0x64945c, 0x64945c, 0x1c3430, 0x1c3430, 0xd8dc9c, 0x1c3430, 0x64945c, 0x1c3430},
    {0, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0x7ca464, 0x7ca464, 0x7ca464, 0x1c3430, 0x1c3430, 0x1c3430, 0x1c3430, 0x7ca464, 0x1c3430},
    {0, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0xd8dc9c, 0x1c3430, 0x1c3430, 0x1c3430, 0x1c3430, 0x1c3430, 0x1c3430, 0x1c3430, 0xd8dc9c, 0x1c3430},
};

struct State {
    float coarse, rate, drive, dull, cut, wet, lean, grain;   // the knobs, 0..1, on their way
    float loud, whole, jump, rises;              // how loud it is of the loudest it has been, and that; Fern in the air, art pixels
    uint32_t column, ranMs;                      // the ground's column at the right edge
    uint8_t ground[kKept];                       // 0..255 high
    float light;
};
State gState;
Backdrop gCrushed, gClean, gCats;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

struct Sheet {
    uint8_t* px;
    static constexpr int kHalf = kSW / 2;
    void put(int x, int y, uint8_t c) const { uint8_t& b = px[(y + 1) * kHalf + (x >> 1)]; b = (uint8_t)(x & 1 ? (b & 15) | c << 4 : (b & 240) | c); }
};
SheetRoom gSheet((size_t)Sheet::kHalf * (kSH + 1));
uint8_t inkAt(const Backdrop& b, int x, int y) { return (uint8_t)(b.stored(y)[x >> 1] >> ((x & 1) * 4) & 15); }   // count-ok: a nibble

// The columns [x0, x1) of the game in blocks of `size`. The sky's blocks stand, the ground's go with the ground and Fern's with Fern: so nothing shimmers.
// `plain`: the sky's bands meet in a line, as a seam of single dots would be battlements in blocks
void game(const Sheet& to, const Backdrop& cast, const int8_t* tops, uint32_t scroll, int x0, int x1, int size, bool plain) {
    const int off = (int)(scroll % (uint32_t)size), petal = size > 2 ? size : 2, petals = size < 4 ? 3 : 1;   // count-ok: three petals across, or one block
    const int mid = petals / 2 * petal;
    for (int x = x0; x < x1; ++x) {
        const int bx = (x + off) / size * size - off, in = bx + size / 2;
        const auto topAt = [&](int at) { return nearest((float)tops[at < 0 ? 0 : at < kSW ? at : kSW - 1] / (float)size) * size; };
        const int top = topAt(in);
        const int sx = x / size * size + size / 2, sky = 1, c = (int)(((uint32_t)x + scroll) % (uint32_t)kEach), tuft = (int)(((uint32_t)(bx + size) + scroll) % 46u);   // count-ok: how often the grass comes again
        const int stands = c < petals * petal ? topAt(x - c + petals * petal / 2) : top;   // a flower stands upright on a slope
        for (int y = 0; y < kSH; ++y) {
            uint8_t ink;
            if (y >= top) {
                ink = y < top + (size > 3 ? size : 3) ? G2 : y >= top + (2 * size > 14 ? 2 * size : 14) ? G0 : G1;
                if (ink == G1 && size < 4 && tuft > 3 && tuft < 20 && y >= top + 4 && (y - top) % 4 < 2) ink = G0;
            } else {
                const int up = stands - y;
                if (up > petal && up <= petal * (1 + petals) && c < petals * petal) ink = petals > 1 && c >= mid && c < mid + petal && up > 2 * petal && up <= 3 * petal ? F1 : SUN;
                else if (up <= petal && c >= mid && c < mid + petal) ink = G2;
                else {
                    int sy = y / size * size + size / 2;
                    for (const int seam : kSeams) if (plain && sy > seam - 3 && sy <= seam) sy = seam - 3;
                    ink = inkAt(cast, sx < kSW ? sx : kSW - 1, sky + (sy < kSH ? sy : kSH - 1));
                }
            }
            to.put(x, y, ink);
        }
    }
}
void fern(const Sheet& to, const Backdrop& cast, int pose, int foot, int x0, int x1, int size) {
    const Figure& f = kFern[pose];
    for (int by = 0; by < f.h; by += size)
        for (int bx = 0; bx < f.w; bx += size) {   // blocks from her feet up, each the colour most of it has
            if (kFernX + bx >= x1 || kFernX + bx + size <= x0) continue;
            uint8_t n[kInks] = {};
            int on = 0;
            for (int v = 0; v < size && by + v < f.h; ++v)
                for (int u = 0; u < size && bx + u < f.w; ++u) {
                    const uint8_t c = inkAt(cast, f.x + bx + u, f.y + f.h - 1 - by - v);
                    ++n[c];
                    on += c != CLEAR;
                }
            if (on * 5 <= size * size * 2) continue;   // count-ok: two fifths of it, or it is not hers
            int most = SK0;
            for (int c = SK0; c < kInks; ++c) if (n[c] > n[most]) most = c;
            for (int v = 0; v < size; ++v)
                for (int u = 0; u < size; ++u) {
                    const int x = kFernX + bx + u, y = foot - 1 - by - v;
                    if (x >= x0 && x < x1 && y >= 0 && y < kSH) to.put(x, y, (uint8_t)most);
                }
        }
}
}  // namespace

void television(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const Crush& to, const Moves& moves) {
    State& s = gState;
    uint8_t* const px = gSheet.px();
    const bool opened = heard.opened();
    const float frames = heard.dtMs() * 0.03f, way = opened ? 1.0f : 1.0f - powf(0.62f, frames);
    const auto go = [&](float& v, float where) { v += (where - v) * way; };
    const float dull = log2f(20000.0f / fmaxf(to.corner, 100.0f)) * (1.0f / 4.8f);
    go(s.coarse, to.coarse);
    go(s.rate, log2f(fmaxf(to.held, 1.0f)) * (1.0f / 6.0f));
    go(s.drive, to.drive);
    go(s.dull, unit(dull));
    go(s.cut, unit(log2f(fmaxf(to.lowCut, 20.0f) * (1.0f / 20.0f)) * (1.0f / 5.9f)));
    go(s.wet, to.wet);
    go(s.lean, to.lean);
    go(s.grain, to.grain);

    // the ground: how loud the lane is comes in at the right and goes by. It comes up under what has just come in, too, so a hit is a hill and not a wall
    float db = -90.0f;
    for (int i = 0; i < 2 * Heard::kSpan; ++i) db = fmaxf(db, heard.now(i));
    s.whole = opened ? -30.0f : fmaxf(fmaxf(db, s.whole - 0.02f * frames), -44.0f);
    const float want = unit((db - s.whole + 30.0f) * (1.0f / 30.0f));   // a quiet lane has hills as well
    if (opened) {
        s.loud = 0.4f;
        s.jump = s.rises = 0.0f;
        s.column = kKept;
        s.ranMs = moves.runMs;
        for (int i = 0; i < kKept; ++i) s.ground[i] = (uint8_t)(110.0f + 60.0f * sinf((float)i * 0.09f));   // nothing heard yet: low hills
    }
    s.loud = want > s.loud ? fminf(want, s.loud + 0.13f * frames) : fmaxf(want, s.loud - 0.045f * frames);
    const uint32_t now = kKept + (uint32_t)((float)(moves.runMs % 3600000u) * kPace);
    for (uint32_t gone = now - s.column < (uint32_t)kKept ? now - s.column : 0; gone > 0; --gone) s.ground[(now - gone + 1) % kKept] = (uint8_t)(255.0f * s.loud);
    s.column = now;
    if (moves.running)
        for (int back = 0; back < kKept / 4; ++back) {
            const float under = 255.0f * (s.loud - 0.028f * (float)back);
            uint8_t& g = s.ground[(now - (uint32_t)back) % kKept];
            if (under > (float)g) g = (uint8_t)under;
        }
    const uint32_t scroll = now - kSW + 1;
    int8_t tops[kSW];
    for (int x = 0; x < kSW; ++x) {
        int sum = 0;
        constexpr int kReach = 5;
        for (int k = -kReach; k <= kReach; ++k) sum += s.ground[(x + k < kSW ? scroll + (uint32_t)(x + k) : now) % kKept];
        const float top = 88.0f - 34.0f * (float)sum * (1.0f / (255.0f * (2 * kReach + 1)));
        tops[x] = (int8_t)nearest(top + (float)(kSH - 5 - top) * s.cut);
    }
    // Fern: she jumps on a hit once she is down again
    if (s.jump <= 0.0f && moves.past[0] < 90u && moves.running) s.rises = 3.1f;
    s.jump += s.rises * frames;
    s.rises -= 0.72f * frames;
    if (s.jump <= 0.0f) s.jump = s.rises = 0.0f;
    int under = 0;
    for (int x = 14; x < 44; ++x) under += tops[kFernX + x];   // count-ok: from her hind legs to her fore legs
    const int ground = nearest((float)under * (1.0f / 30.0f)) + 3, foot = ground - nearest(s.jump), pose = (int)(moves.runMs / 100u % 4u);

    // the game: the crushed part from the left, the next size of block over it from the left again, then the clean part
    const Sheet sheet{px};
    const int wet = nearest((float)kSW * s.wet);
    if (cast) {
        const float at = unit(s.rate) * (float)(kLargest - 1);
        const int size = 1 + (at < (float)(kLargest - 2) ? (int)at : kLargest - 2), next = nearest((float)kSW * (at - (float)(size - 1)));
        const auto part = [&](int x0, int x1, int block) {
            if (x0 >= x1) return;
            game(sheet, *cast, tops, scroll, x0, x1, block, at > 0.05f && x0 < wet);
            fern(sheet, *cast, pose, foot, x0, x1, block);
        };
        part(0, next < wet ? next : wet, size + 1);
        part(next < wet ? next : wet, wet, size);
        part(wet, kSW, 1);
    }

    // its colours
    const float step = s.coarse * (float)(kSteps - 1) * 0.9999f;
    const int k = (int)step;
    for (int i = 0; i < kInks; ++i) {
        const auto own = [&](int row) { return i == VEST && row < 4 ? lane : kColours[row][i]; };   // count-ok: while there are colours enough, her vest is the lane's
        uint32_t c = mix(own(k + 1), own(k), nearest(255.0f * (step - (float)k)));
        c = mix(0x54486c, c, nearest(100.0f * s.dull));   // TONE: a dull picture has lost its lights and its darks
        const float up = (1.0f + 0.30f * s.drive) * (1.0f - 0.38f * s.dull), warm = 26.0f * s.drive;   // DRIVE: the tube runs hot
        const auto lit = [](float v) { return (uint32_t)(v < 255.0f ? v : 255.0f); };
        c = lit((float)(c >> 16) * up + warm) << 16 | lit((float)(c >> 8 & 255) * up + 0.3f * warm) << 8 | lit((float)(c & 255) * up);
        gCrushed.pal[i] = rgb565(c);
        gClean.pal[i] = rgb565(own(0));
    }
    gCrushed.px = px;
    gCrushed.w = kSW;
    gCrushed.h = kSH + 1;
    gCrushed.art = kPx;
    gCrushed.live = true;
    ++gCrushed.hash;   // another picture
    // ... and the light runs to the right out of the sun, the clouds and the flowers: a tail as long as they are wide, which ends in a point and grows paler
    if (const int runs = nearest(26.0f * s.drive)) {
        constexpr int kRows = 5, kMid = 2;   // the row at hand and two on each side of it, as they were
        uint8_t* const was = gColumns.pick;
        const auto rowOf = [&](int y) { return was + (y + kRows) % kRows * kSW; };
        const auto keep = [&](int y) { for (int x = 0; x < kSW; ++x) rowOf(y)[x] = y < kSH && x < wet ? inkAt(gCrushed, x, y + 1) : (uint8_t)CLEAR; };
        memset(was, CLEAR, (size_t)kRows * kSW);
        for (int y = 0; y < kMid; ++y) keep(y);
        for (int y = 0; y < kSH; ++y) {
            keep(y + kMid);
            const uint8_t* const row = rowOf(y);
            const auto burns = [&](int at, int x) { const uint8_t c = rowOf(at)[x]; return c == SUN || (c == SK2 && y < kSeams[0]); };
            int wide = 0, tail = 0, left = 0;
            for (int x = 0; x < wet; ++x) {
                if (burns(y, x)) { ++wide; continue; }
                if (wide) {   // it ends here: the nearer to its upper or lower edge, the shorter
                    int in = 0;
                    const int from = x - 1 - wide / 2;
                    while (in < kMid && burns(y - in - 1, from) && burns(y + in + 1, from)) ++in;
                    tail = left = (runs < wide ? runs : wide) * (in + 1) / (kMid + 1);
                    wide = 0;
                }
                if (left <= 0) continue;
                if (row[x] >= F0) { left = 0; continue; }   // not over Fern
                sheet.put(x, y, left * 2 > tail ? SUN : SK2);
                --left;
            }
        }
    }
    // COMPAND: its steps are coarse where it is loud and fine where it is quiet: a hit brings snow into the dark parts, and it clears as the sound dies
    if (const uint32_t many = (uint32_t)nearest(76.0f * s.grain * (0.2f + 0.8f * s.loud))) {
        uint32_t dice = moves.runMs / 90u * 2654435761u + 1u;   // count-ok: Knuth's
        for (int y = 0; y < kSH; ++y)
            for (int x = 0; x < wet; ++x) {
                dice = dice * 1664525u + 1013904223u;
                if (dice >> 24 >= many) continue;
                const int c = inkAt(gCrushed, x, y + 1);
                if (c == SK0 || c == M0 || c == G0 || c == G1) sheet.put(x, y, (uint8_t)(c + 1));
            }
    }
    // DRIFT: the picture tips, one side down and the other up
    if (fabsf(s.lean) > 0.01f) {
        constexpr float kTips = 4.0f;   // art pixels, at its edges
        uint8_t* const was = gColumns.pick;
        for (int x = 0; x < wet; ++x) {
            const int by = nearest(kTips * s.lean * ((float)x * (2.0f / (float)(kSW - 1)) - 1.0f));
            if (!by) continue;
            for (int y = 0; y < kSH; ++y) was[y] = inkAt(gCrushed, x, y + 1);
            for (int y = 0; y < kSH; ++y) sheet.put(x, y, was[y - by < 0 ? 0 : y - by < kSH ? y - by : kSH - 1]);
        }
    }
    static constexpr struct { uint8_t in, down; } kCorner[] = {{5, 0}, {4, 1}, {3, 2}, {2, 3}, {1, 4}};
    for (const auto& c : kCorner)
        for (int x = 0; x < c.in; ++x)
            for (int y = c.down; y < kSH; y += kSH - 1 - 2 * c.down) sheet.put(x, y, CLEAR), sheet.put(kSW - 1 - x, y, CLEAR);
    px[0] = CLEAR | VEST << 4;   // the sheet's keys (gfx/Cast.h): see-through, and the two a figure is given: they get their own colours again
    px[1] = SUN | CLEAR << 4;
    uint16_t was[kInks];
    memcpy(was, gClean.pal, sizeof was);
    gClean = gCrushed;
    ++gCrushed.hash;
    memcpy(gClean.pal, was, sizeof was);
    const auto full = [](uint16_t c) { return (uint32_t)((c >> 11) * 255 / 31) << 16 | (uint32_t)((c >> 5 & 63) * 255 / 63) << 8 | (uint32_t)((c & 31) * 255 / 31); };
    if (cast) {
        if (wet > 0) cv.figure(kSX * kPx, kSY * kPx, wet, kSH, gCrushed, 0, 1, full(gCrushed.pal[VEST]), full(gCrushed.pal[SUN]));
        if (wet < kSW) cv.figure((kSX + wet) * kPx, kSY * kPx, kSW - wet, kSH, gClean, wet, 1, full(gClean.pal[VEST]), full(gClean.pal[SUN]));
    }
    if (wet > 0 && wet < kSW)   // where the two meet, a soft bar, as when a set loses hold
        for (int i = 3; i > 0; --i) {   // count-ok: three widths of it, one in the other
            const int x0 = wet - 2 * i > 0 ? wet - 2 * i : 0, x1 = wet + 2 * i < kSW ? wet + 2 * i : kSW;
            cv.fill((kSX + x0) * kPx, (kSY + 3) * kPx, (x1 - x0) * kPx, (kSH - 6) * kPx, 0xe6d6dc, 60);
        }
    // the glass is darker at its edge
    for (int i = 0; i < 2; ++i) {   // count-ok: two rows of it
        const int a = i ? 32 : 72;
        cv.fill((kSX + 5) * kPx, (kSY + i) * kPx, (kSW - 10) * kPx, kPx, 0, a);
        cv.fill((kSX + 5) * kPx, (kSY + kSH - 1 - i) * kPx, (kSW - 10) * kPx, kPx, 0, a);
        cv.fill((kSX + i) * kPx, (kSY + 5) * kPx, kPx, (kSH - 10) * kPx, 0, a);
        cv.fill((kSX + kSW - 1 - i) * kPx, (kSY + 5) * kPx, kPx, (kSH - 10) * kPx, 0, a);
    }
    // its light on the frame and on the shelf under it, in three steps
    s.light += (s.loud - s.light) * (opened ? 1.0f : 1.0f - powf(0.8f, frames));
    const int lit = 40 + 36 * nearest(2.0f * s.light);
    const uint32_t c = mix(full(gCrushed.pal[SK1]), full(gCrushed.pal[G2]), 150);
    cv.fill((kSX - 1) * kPx, (kSY - 4) * kPx, (kSW + 2) * kPx, 2 * kPx, c, lit);
    cv.fill((kSX - 1) * kPx, (kSY + kSH + 2) * kPx, (kSW + 2) * kPx, 2 * kPx, c, lit);
    cv.fill((kSX - 6) * kPx, (kSY + 1) * kPx, 2 * kPx, (kSH - 2) * kPx, c, lit);
    cv.fill((kSX + kSW + 4) * kPx, (kSY + 1) * kPx, 2 * kPx, (kSH - 2) * kPx, c, lit);
    cv.fill(90 * kPx, 139 * kPx, 124 * kPx, 3 * kPx, c, lit);
    // the set's own knobs
    static constexpr struct { uint8_t x, y; } kKnobs[] = {{244, 48}, {244, 67}};
    for (const auto& knob : kKnobs) {
        const float turn = (-225.0f + 270.0f * (&knob == kKnobs ? s.coarse : s.rate)) * (kPi / 180.0f), cx = cosf(turn), sy = sinf(turn);
        for (int i = 0; i < 6; ++i)   // count-ok: its mark
            cv.fill(nearest(((float)knob.x + (1.2f + 0.8f * (float)i) * cx) * kPx) - kPx, nearest(((float)knob.y + (1.2f + 0.8f * (float)i) * sy) * kPx) - kPx, 2 * kPx, 2 * kPx, 0x1a1216);
    }
    // the cats: a tail that goes to and fro, and now and then a look at each other
    if (!cast) return;
    static constexpr uint32_t kCoats[] = {0, 0, 0, 0, 0x9c6a48, 0x80502c, 0xa88064, 0xb0a090, 0xd89860, 0x16121c, 0x322e40, 0xac9c9c, 0x807884, 0x5c5478, 0, 0};
    static_assert(sizeof(kCoats) / sizeof(kCoats[0]) == kBackdropColours, "a colour each");
    if (gCats.px != cast->px) {
        gCats = *cast;
        for (int i = 0; i < kBackdropColours; ++i) gCats.pal[i] = rgb565(kCoats[i]);
    }
    for (int i = 0; i < 2; ++i) {   // count-ok: Tiny and Milo
        const uint32_t at = moves.runMs + (uint32_t)i * 2300u, turn = at % 7000u;
        const int tail = nearest(1.0f + swaying(at, i ? 1900u : 2500u)), look = turn > 5200u;
        cv.figure((i ? 266 : 22) * kPx, 111 * kPx, kCatW, kCatH, gCats, kCatEach * (3 * look + tail), kCatsAt + kCatDown * i, 0, 0);   // count-ok: a row of three tails, twice
    }
}

}  // namespace gfx::scenes
