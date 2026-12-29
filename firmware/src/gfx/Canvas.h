#ifndef __GFX_CANVAS_H
#define __GFX_CANVAS_H

#include <stddef.h>
#include <stdint.h>

#include "gfx/Backdrop.h"
#include "gfx/Font.h"

// A frame is recorded as a display list, then rasterised strip by strip into a small RGB565 buffer: fast RAM has no
// room for a full frame, and the board sends only the changed tiles. Colours are 0xRRGGBB.
namespace gfx {

constexpr int kWidth = 960, kHeight = 540;
// The board's arena for one frame's display list. tests/app/test_full_pages.cpp holds every page to it.
constexpr size_t kFrameArenaBytes = 48 * 1024;

// rounded: truncating tints dark greys green
inline uint16_t rgb565(uint32_t c) {
    const uint32_t r = (((c >> 16) & 255) * 31 + 127) / 255, g = (((c >> 8) & 255) * 63 + 127) / 255,
                   b = ((c & 255) * 31 + 127) / 255;
    return (uint16_t)((r << 11) | (g << 5) | b);
}
inline uint32_t mix(uint32_t a, uint32_t b, int alpha) {
    auto ch = [&](int s) {
        const int x = (a >> s) & 255, y = (b >> s) & 255;
        return (uint32_t)((x * alpha + y * (255 - alpha) + 127) / 255) << s;
    };
    return ch(16) | ch(8) | ch(0);
}

enum class Align : uint8_t { Left, Center, Right };

class Canvas {
   public:
    // The arena is aligned here (the M7 faults on unaligned 64-bit stores).
    Canvas(uint8_t* arena, size_t size);

    void begin(uint32_t background);
    // The backdrop must not change until the frame is out. An unchanged one costs no tiles.
    void begin(const Backdrop& backdrop);
    // Only columns [x0, x1), whole tiles of kOpenBy, are to be shown: whoever sends the frame must leave the others
    // out, and the panel keeps what it shows there.
    static constexpr int kOpenBy = 32;
    void open(int x0, int x1) {
        openFrom_ = (int16_t)x0;
        openTo_ = (int16_t)x1;
    }
    int openFrom() const { return openFrom_; }
    int openTo() const { return openTo_; }
    // A line `wide` columns across at the open part's edge. A recording kept with hold() can be opened further:
    // openHeld moves its columns and that line. begin() lets go of it.
    void edge(int wide, uint32_t c);
    void hold(uint32_t id) { held_ = id; }
    bool heldFor(uint32_t id) const { return id && held_ == id; }
    void openHeld(int x0, int x1);
    void fill(int x, int y, int w, int h, uint32_t c, int alpha = 255, int radius = 0);
    void stroke(int x, int y, int w, int h, int width, uint32_t c, bool dashed = false, int alpha = 255,
                int radius = 0);
    // `y`: the top of the LINE BOX (ascent + descent). `spacing16`: letter-spacing in 1/16 px. `clipW` > 0 cuts it at
    // that width with an ellipsis. Returns the advance in px.
    int text(const Font& f, int x, int y, const char* s, uint32_t c, Align a = Align::Left, int spacing16 = 0,
             int clipW = 0, int alpha = 255);
    // One y per column from x0 (at most kWidth + 1), optionally filled down to `fillTo`.
    void curve(int x0, const int16_t* ys, int n, int thickness, uint32_t c, int fillTo = -1, uint32_t fillColor = 0,
               int fillAlpha = 0) {
        trace(false, x0, ys, n, thickness, c, fillTo, fillColor, fillAlpha);
    }
    // The same with `ys` in 1/kFine px and soft edges, one width however steep. Filled, it must be at least 2 px wide,
    // to cover the seam.
    static constexpr int kFine = 16;
    void line(int x0, const int16_t* ys, int n, int thickness, uint32_t c, int fillTo = -1, uint32_t fillColor = 0,
              int fillAlpha = 0) {
        trace(true, x0, ys, n, thickness, c, fillTo, fillColor, fillAlpha);
    }
    // Vertical bars, `wide` pixels each, from x0: rows [lo, hi) in colour a (pick 0) or b (pick 1). With kLeads in its
    // pick a bar's ends slope to the next one's, so two sheets with a common side meet; hi under lo: they have crossed.
    static constexpr uint8_t kLeads = 2;
    void columns(int x0, const int16_t* lo, const int16_t* hi, const uint8_t* pick, int n, uint32_t a, uint32_t b,
                 int wide = 1, int alpha = 255);
    // stripes at 135 degrees, 9 px in every 18
    void hatch(int x, int y, int w, int h, uint32_t c, int alpha);
    // w by h stored pixels of a backdrop from (sx, sy), at `art` screen pixels each (on the page kPageArt).
    void picture(int x, int y, int w, int h, const Backdrop& b, int sx, int sy, int art = 1);
    // A figure off a cast sheet (gfx/Cast.h), at the sheet's art pixel. The sheet's first four stored pixels are its
    // keys: see-through, and the three that take `c`, `lit` and c's shade. kUpset: as mirrored in water, rows swung up
    // to `swing` px to the side. `size`: of 256, in whole art pixels.
    static constexpr int kMirror = 1, kUpset = 2;
    void figure(int x, int y, int w, int h, const Backdrop& sheet, int sx, int sy, uint32_t c, uint32_t lit,
                int flip = 0, int alpha = 255, int swing = 0, int phase = 0, int size = 256);
    static constexpr int kPageArt = 3;
    // Intersected with the current clip.
    void pushClip(int x, int y, int w, int h);
    void popClip();
    static int measure(const Font& f, const char* s, int spacing16 = 0);   // px, rounded up

    // Rows [y0, y0+rows), kWidth stride; writes only columns [x0, x1), each pixel the same whatever the range.
    void raster(uint16_t* strip, int y0, int rows, int x0 = 0, int x1 = kWidth) const;
    // One signature per tile (row-major, tilesX a row): a hash of the background and of every command that can put ink
    // in it. Equal signatures mean equal pixels (up to a collision). A command's footprint here must never be smaller
    // than what raster() draws. `ink`, when given: each tile's ink box (tile-local). Between two frames with the same
    // base() a tile can differ only inside the union of its two boxes.
    // Also notes which rows each part of the list reaches, so that raster() after it reads less.
    void signatures(uint32_t* sig, int tileW, int tileH, int tilesX, int tilesY, uint32_t* ink = nullptr) const;
    uint32_t base() const;
    // columns [x0, x1) and rows [y0, y1) of a tile, a byte each; 0: empty
    static constexpr uint32_t inkBox(int x0, int x1, int y0, int y1) {
        return (uint32_t)x0 | (uint32_t)x1 << 8 | (uint32_t)y0 << 16 | (uint32_t)y1 << 24;
    }
    static uint32_t inkUnion(uint32_t a, uint32_t b) {
        if (!a) return b;
        if (!b) return a;
        auto lo = [](uint32_t x, uint32_t y) { return x < y ? x : y; };
        auto hi = [](uint32_t x, uint32_t y) { return x > y ? x : y; };
        return lo(a & 255, b & 255) | hi(a >> 8 & 255, b >> 8 & 255) << 8 | lo(a >> 16 & 255, b >> 16 & 255) << 16 |
            hi(a >> 24, b >> 24) << 24;
    }
    // keepUnder() before an overlay is drawn; backToUnder() removes it, to draw another over the same frame.
    void keepUnder() { under_ = fills_ = len_; }
    void backToUnder() {
        if (under_ < len_) len_ = fills_ = under_;
        marked_ = 0;
    }
    bool overflowed() const { return overflow_; }
    // texts cut with an ellipsis since begin()
    int cuts() const { return cuts_; }
    size_t used() const { return len_; }
    template <class Fn>
    void eachText(size_t to, Fn&& fn) const {   // the box of each text in the first `to` bytes
        for (size_t at = 0; at < to; at += reinterpret_cast<const Cmd*>(arena_ + at)->size)
            if (const Cmd& c = *reinterpret_cast<const Cmd*>(arena_ + at); c.op == Op::Text) fn(c.x, c.y, c.w, c.h);
    }

   private:
    friend struct TextFit;   // tests/app/TextFit.h reads the list
    enum class Op : uint8_t { Nop, Fill, Stroke, Text, Curve, Clip, Hatch, Columns, Picture, Fills, Figure };
    struct Cmd {
        Op op;
        uint8_t alpha, flag, radius;   // flag: dashed; a curve: from line()
        int16_t x, y, w, h;   // bounds (curve and columns: x0, top, n, height)
        uint16_t c, c2;
        // a1: stroke width, spacing16, curve thickness or columns' width; a2: a curve's fillTo. A picture or a figure:
        // sx, sy (a picture's `radius`: its art)
        int16_t a1, a2;
        uint32_t size;
        union {
            const Font* font;
            const Backdrop* bd;
            // the same size on ARM and the host: every byte of a command is set, and hashed
            uint64_t fontBits;
        };
    };
    static_assert(sizeof(Cmd) == 32, "a command is 32 bytes on every target (signatures hash all of it)");
    static const uint8_t* payloadOf(const Cmd& c) {
        return reinterpret_cast<const uint8_t*>(&c) + ((sizeof(Cmd) + 7) & ~(size_t)7);
    }
    void* alloc(size_t n);
    Cmd* push(Op op);
    void* payload(Cmd* c, size_t n);
    void trace(bool fine, int x0, const int16_t* ys, int n, int thickness, uint32_t c, int fillTo, uint32_t fillColor,
               int fillAlpha);
    static void rasterLine(const Cmd& c, uint16_t* strip, int base, int y0, int y1, int from, int to);
    void rasterText(const Cmd& c, uint16_t* strip, int base, int y0, int y1, int cx0, int cx1) const;
    // The hash of some columns of a curve or of columns(), and the rows [top, bot) they reach. Rows [in0, in1) are only
    // fill: a tile in there hashes as `within`, so it stays when the edge moves.
    struct Piece {
        uint32_t hash, within;
        int top, bot, in0, in1;
    };
    static Piece pieceOf(const Cmd& c, int x0, int x1);
    static uint32_t shownOf(const Cmd& c, int x0, int y0, int x1, int y1);
    static bool textInk(const Cmd& c, int& x0, int& x1);   // the columns its glyphs cover

    uint8_t* arena_;
    size_t cap_, len_ = 0, under_ = 0;
    bool overflow_ = false;
    uint16_t cuts_ = 0;
    uint16_t bg_ = 0;
    const Backdrop* bd_ = nullptr;   // drawn instead of bg_ when set
    int16_t clips_[8][4];
    int clipDepth_ = 0;
    int16_t openFrom_ = 0, openTo_ = kWidth;
    int32_t edge_ = -1;   // edge()'s command in the arena, -1: none
    uint32_t held_ = 0;
    // A run of small fills is one command and 8 bytes each: counted from the run's (a1, a2), inside its box.
    struct Small {
        uint8_t x, y, w, h, alpha, radius;
        uint16_t c;
    };
    struct Fill {
        int x, y, w, h, alpha, radius;
        uint16_t c;
    };
    static int fillsIn(const Cmd& c) { return c.op == Op::Fill ? 1 : (int)((c.size - sizeof(Cmd)) / sizeof(Small)); }
    static Fill fillAt(const Cmd& c, int i) {
        if (c.op == Op::Fill) return {c.x, c.y, c.w, c.h, c.alpha, c.radius, c.c};
        const Small& s = reinterpret_cast<const Small*>(payloadOf(c))[i];
        return {c.a1 + s.x, c.a2 + s.y, s.w, s.h, s.alpha, s.radius, s.c};
    }
    bool join(const Fill& f);
    size_t fills_ = 0;
    // Which bands of kBand rows each part of the list draws in, and its first command (in 8 bytes): signatures() notes
    // it, so that raster() reads only the parts that reach its rows. Good while the list is marked_ long.
    static constexpr int kPart = 256, kBand = 20;
    struct Part {
        uint32_t bands;
        uint16_t first;
    };
    static_assert(kHeight <= 32 * kBand);
    static uint32_t bandsOf(int y0, int y1) {   // rows [y0, y1), of which some are on the screen
        return ~0u >> (31 - (y1 - 1) / kBand) & ~0u << y0 / kBand;
    }
    mutable Part parts_[kFrameArenaBytes / kPart];
    mutable size_t marked_ = 0;
};

}   // namespace gfx

#endif
