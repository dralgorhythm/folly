#ifndef __BOARD_LCD_H
#define __BOARD_LCD_H

#include <stdint.h>

#include "gfx/Canvas.h"

// The 960 x 540 NT35510 panel on its 16-bit parallel bus (port B = data, RS/WR/CS/RD/RESET/BL on their own pins), driven the way the
// stock firmware drives it: the start-up sequence and the bus strobes are the stock ones. On top: a presenter that rasterises a frame
// strip by strip into internal RAM and sends only the 32 x 20 tiles whose contents changed since the last frame. A tile whose display-list
// signature (gfx::Canvas::signatures) did not move is neither rasterised nor hashed; the others are hashed by their pixels as before, so the
// tiles sent are exactly those whose pixels changed. Each goes as the window around its ink in this frame and the last (W16): a small mark
// moving over a backdrop sends its own few pixels, not the whole tile.
//
// The host builds this file with DBOY_LCD_FAKE_BUS (tests/board/FakeLcdBus.cpp supplies the bus): the tests record what reaches the panel.
namespace board {

class Lcd {
   public:
    // Reset, start-up sequence, landscape, black, backlight on. The controller asks for waits: `work[i]` runs in the i-th of them, and only what is left is waited.
    // The first wait begins with begin(): what runs between the two (the unpacking, main.cpp) is not waited for again.
    using Meanwhile = void (*)();
    void begin();
    void init(const Meanwhile* work = nullptr, int count = 0);
    // A frame, in one go (start + resume to the end). The frame must not change until it is out.
    void present(const gfx::Canvas& frame) { start(frame); while (!resume(0)) {} }
    // A frame over several main-loop passes: start() takes its signatures, each resume() sends whole strips until budgetUs is spent (at
    // least one strip a pass; 0 = no limit) and says whether the frame is out. The canvas must stay as it is until then. A start() over a
    // frame not yet out sends every tile of the new one.
    // A frame that takes longer, by the clock from its drawing() on, ends before the strip that would not fit in pictureUs (0 = never), with the rest still owed(): draw the next one at once, which goes on where this one
    // ended and sends what is owed along with what changed meanwhile. Its first kFirstStrips (the top knobs and the Worlds' names under them) and one
    // more always go, so a knob turned meanwhile is seen in the next picture, not after it all. Over a new base() (another World's backdrop) nearly every
    // tile goes, 75 to 99 ms on the board; over the same one a knob that recolours a whole scene takes up to 45, by estimate (#1100).
    // Of a frame that is open in part (gfx::Canvas::open) only those tiles are looked at; the panel keeps the others until a frame opens them.
    void start(const gfx::Canvas& frame);
    // The frame that start() gets next is being worked out from here on: that is part of its pictureUs and of its time.
    void drawing() { drawingAt_ = ticks(); drawing_ = true; }
    bool resume(uint32_t budgetUs);
    bool busy() const { return frame_ != nullptr; }
    bool owed() const { return !frame_ && cut_; }
    uint32_t pictureUs = 0;
    void backlight(bool on);
    // Screen saver: the panel's own display-off command (DISPOFF 0x2800 / DISPON 0x2900) and the backlight. Waking forces the whole next frame out again.
    void sleep(bool off);

    // what the last whole frame did, for the CPU meter and tuning (lastPresentUs: the time it took to work out, and its passes, added up)
    uint32_t tilesSent = 0;       // windows sent: one a changed tile, cut to the part of it that changed (W16)
    uint32_t pixelsSent = 0;      // their pixels: the bus cost (a whole tile is 640)
    uint32_t lastPresentUs = 0;
    uint32_t tilesRastered = 0;   // tiles whose signature moved (the rest were skipped unrasterised)
    // Where present()'s time goes, in cycles, summed over frames since the last resetSplit() (docs/BOARD_TESTING.md, board session):
    // working the frame out (drawing() to start()), rastering the strips, the rest (signatures, hashing the tiles), sending the changed tiles over the bus
    struct Split { uint64_t list = 0, raster = 0, hash = 0, send = 0; uint32_t frames = 0, tiles = 0, maxFrame = 0, maxPass = 0, maxWhole = 0, mostList = 0, lost = 0; };   // maxPass: the longest resume(); maxWhole: from a start() until nothing is owed(), by the clock; mostList: the longest display list, in bytes; lost: pictures that did not fit it, what is drawn last left out
    Split split;
    void resetSplit() { split = Split{}; }

    static constexpr int kStripRows = 20, kTileW = 32;
    static constexpr int kFirstStrips = 5;
    static constexpr int kTilesX = gfx::kWidth / kTileW, kStrips = gfx::kHeight / kStripRows;

   private:
    void command(uint16_t c);
    void data(uint16_t d);
    void power(bool on);                          // DISPON / DISPOFF and the backlight
    void window(int x0, int y0, int x1, int y1);
    void sendTile(const uint16_t* strip, int x0, int x1, int r0, int r1);   // the strip's columns [x0, x1), rows [r0, r1): the open window
    static uint32_t ticks();                      // a free-running clock (the DWT cycle counter on the board)
    static uint32_t ticksToUs(uint32_t t);
    uint32_t hash_[kStrips][kTilesX];             // each tile's pixels, as last sent
    uint32_t dirty_[kStrips] = {};                // the tiles (bit tx) still to look at: their signature moved in the frame in progress, or in one before that left them owed
    uint32_t begunMs_ = 0;                        // when begin() was called
    uint32_t begun_ = 0;                          // when the frame in progress was begun, or its drawing() (ticks)
    uint32_t strip1_ = 0;                         // how long its last strip took (ticks)
    const gfx::Canvas* frame_ = nullptr;          // the frame in progress
    int strip_ = 0;                               // how many of its strips are done
    uint32_t drawingAt_ = 0;                      // drawing(): when (ticks)
    bool drawing_ = false;
    bool went_ = false;                           // one of the others went out in it: a frame always gets that far
    int from_ = 0;                                // which of the others it goes on with after the first ones: where the last one ended
    uint32_t base_ = 0;                           // the last frame's gfx::Canvas::base()
    uint32_t open_ = ~0u;                         // the tiles of a strip the frame in progress shows
    uint32_t under_[kStrips] = {};                // the tiles (bit tx) the panel still shows over another base(): they go whole
    uint32_t since_ = 0;                          // when the first of the frames that owe each other started (ticks)
    uint32_t sent_ = 0, rastered_ = 0, px_ = 0, spent_ = 0, listT_ = 0, rasterT_ = 0, sendT_ = 0;   // the frame in progress so far (time in ticks)
    bool cut_ = false;                            // the last frame ended early: dirty_ has what it left
    bool first_ = true;                           // the panel shows something the hashes do not know: send every tile
};

static_assert(Lcd::kTilesX <= 32 && Lcd::kStrips < 32, "a strip's dirty tiles are the bits of one word, and so are the strips");
static_assert(gfx::Canvas::kOpenBy == Lcd::kTileW, "a frame opens by whole tiles");

}  // namespace board

#endif
