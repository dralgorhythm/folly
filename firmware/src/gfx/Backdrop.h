#ifndef __GFX_BACKDROP_H
#define __GFX_BACKDROP_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/capacity/Screen.h"
#include "core/Capacity.h"
#include "core/Id.h"

// A palette-indexed picture drawn under the live Canvas marks. It is stored on the card as it is kept in memory, so
// loading it is one read:
//
//   offset  size  what (little-endian)
//   0       4     "NBD1"
//   4       1     art pixel: screen pixels per stored pixel, each way
//   5       1     colours used, 1..kBackdropColours
//   6       2     rows left out at the end, each the same as the last one stored (gfx/Cast.h; 0 in every other picture)
//   8       2+2   width, height in stored pixels: width * art pixel = kWidth, height * art pixel = kHeight
//   12      2*16  the palette, RGB565 (unused entries 0)
//   44      ...   the pixels, two a byte, row-major, the left one in the low nibble: w/2 bytes for each row that is
//   stored
//
// A whole one is 28,844 bytes, and the raster reads about 1 KB of SDRAM a strip. tools/bake_backdrop.py writes the file
// from a PNG.
namespace gfx {

constexpr int kBackdropColours = 16;
constexpr size_t kBackdropHeader = 44;
constexpr size_t kBackdropFileMax = 40 * 1024;   // the package's limit for a stored backdrop

struct Backdrop {
    // all zero from the start: one at namespace scope then has no constructor to run before the code it is in is
    // unpacked
    uint16_t pal[kBackdropColours] = {};
    // into the file's bytes, which must outlive this. Read by stored(): the last rows may not be there
    const uint8_t* px = nullptr;
    int16_t w = 0, h = 0;
    uint8_t art = 0;
    // worked out picture by picture: a tile then goes by the pixels it shows (Canvas::signatures), not by `hash`
    bool live = false;
    // rows at the end that are not stored: each is as the last stored one. A copy that gets pixels of its own (px) must
    // have 0 here
    int16_t left = 0;
    // of the palette, size and pixels: equal hashes mean equal pictures (Canvas::signatures)
    uint32_t hash = 0;

    // False: not one, or damaged; `out` is left empty.
    static bool parse(const uint8_t* file, size_t n, Backdrop& out);
    const uint8_t* stored(int sy) const {
        return px + (size_t)(left && sy >= h - left ? h - left - 1 : sy) * (size_t)(w / 2);
    }
    // Screen row y into `row` (row[x] for each x). Inline: Canvas::raster's first pass.
    void fillRow(uint16_t* row, int y, int x0, int x1) const { fill(row, y / art, x0, x1, art); }
    // Stored row sy, at `art` screen pixels a stored one (Op::Picture).
    void fill(uint16_t* row, int sy, int x0, int x1, int art) const {
        const uint8_t* src = stored(sy);
        int sx = x0 / art, k = x0 - sx * art;
        int x = x0;
        const auto one = [&] {
            row[x++] = pal[(src[sx >> 1] >> ((sx & 1) * 4)) & 15];
            if (++k == art) {
                k = 0;
                ++sx;
            }
        };
        if (art == 3) {   // a page's own size: a stored byte is six pixels, three words
            while (x < x1 && (k || (sx & 1))) one();
            for (; x + 6 <= x1; x += 6, sx += 2) {
                const uint32_t a = pal[src[sx >> 1] & 15], b = pal[src[sx >> 1] >> 4],
                               six[3] = {a | a << 16, a | b << 16, b | b << 16};
                memcpy(row + x, six, sizeof six);
            }
        }
        while (x < x1) one();
    }
    bool sameRow(int y, int other) const { return y / art == other / art; }
};

// Loaded at boot (board::Card::loadBackdrops) and never during play.
struct BackdropShelf {
    int count = 0;
    int skipped = 0;   // files on the card not on the shelf: damaged, or past cap::kBackdrops
    core::UnitId world[cap::kBackdrops] = {};
    Backdrop bd[cap::kBackdrops];
    const Backdrop* find(core::UnitId id) const {
        for (int i = 0; i < count; ++i)
            if (world[i] == id) return &bd[i];
        return nullptr;
    }
    size_t bytes() const {   // in SDRAM (the files)
        size_t n = 0;
        for (int i = 0; i < count; ++i) n += kBackdropHeader + (size_t)bd[i].w * (size_t)(bd[i].h - bd[i].left) / 2;
        return n;
    }
};

}   // namespace gfx

#endif
