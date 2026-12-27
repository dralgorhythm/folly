#ifndef __BOARD_LCD_H
#define __BOARD_LCD_H

#include <stdint.h>

#include "gfx/Canvas.h"

// The 960 x 540 NT35510 panel on its 16-bit parallel bus (port B = data; RS/WR/CS/RD/RESET/BL on their own pins). A presenter rasterises a frame strip by strip into internal RAM and sends only the 32 x 20 tiles whose pixels changed.
// A tile whose display-list signature (gfx::Canvas::signatures) did not move is neither rasterised nor hashed. A changed tile goes as the window around its ink in this frame and the last.
// The host builds this file with DBOY_LCD_FAKE_BUS (tests/board/FakeLcdBus.cpp is the bus).
namespace board {

class Lcd {
   public:
    // The controller asks for waits: `work[i]` runs in the i-th of them, and only what is left is waited. The first counts from begin(), so what the caller runs between the two is not waited for again.
    using Meanwhile = void (*)();
    void begin();
    void init(const Meanwhile* work = nullptr, int count = 0);
    // In one go. The frame must not change until it is out.
    void present(const gfx::Canvas& frame) { start(frame); while (!resume(0)) {} }
    // Over several main-loop passes: each resume() sends whole strips until budgetUs is spent (at least one; 0 = no limit) and says whether the frame is out. The canvas must stay as it is until then. A start() over a frame not yet out sends every tile of the new one.
    // pictureUs (0 = no limit): a frame that takes longer, from its drawing() on, ends before the strip that would not fit, with the rest still owed(). The caller must then draw the next one at once: it goes on where this one ended. The first kFirstStrips (the top knobs and the Worlds' names) and one more always go, so a turned knob is seen in the next picture.
    // Over a new base() (another World's backdrop) nearly every tile goes: 75 to 99 ms on the board. A knob that recolours a whole scene takes up to 45, by estimate.
    // Of a frame open in part (gfx::Canvas::open) only those tiles are looked at.
    void start(const gfx::Canvas& frame);
    // Call when work on the next frame begins: it counts in its pictureUs and its time.
    void drawing() { drawingAt_ = ticks(); drawing_ = true; }
    bool resume(uint32_t budgetUs);
    bool busy() const { return frame_ != nullptr; }
    bool owed() const { return !frame_ && cut_; }
    uint32_t pictureUs = 0;
    void backlight(bool on);
    // The panel's own display-off and the backlight. Waking sends the whole next frame.
    void sleep(bool off);

    // Of the last whole frame. lastPresentUs: working it out, and its passes, added up.
    uint32_t tilesSent = 0;       // windows sent, one a changed tile
    uint32_t pixelsSent = 0;      // the bus cost (a whole tile is 640)
    uint32_t lastPresentUs = 0;
    uint32_t tilesRastered = 0;   // tiles whose signature moved
    // In cycles, summed over frames since resetSplit(): list: drawing() to start(); hash: signatures and hashing; send: the bus.
    struct Split { uint64_t list = 0, raster = 0, hash = 0, send = 0; uint32_t frames = 0, tiles = 0, maxFrame = 0, maxPass = 0, maxWhole = 0, mostList = 0, lost = 0; };   // maxPass: the longest resume(); maxWhole: from a start() until nothing is owed(), by the clock; mostList: the longest display list, bytes; lost: pictures that did not fit it, what is drawn last left out
    Split split;
    void resetSplit() { split = Split{}; }

    static constexpr int kStripRows = 20, kTileW = 32;
    static constexpr int kFirstStrips = 5;
    static constexpr int kTilesX = gfx::kWidth / kTileW, kStrips = gfx::kHeight / kStripRows;

   private:
    void command(uint16_t c);
    void data(uint16_t d);
    void power(bool on);                          // the display and the backlight
    void window(int x0, int y0, int x1, int y1);
    void sendTile(const uint16_t* strip, int x0, int x1, int r0, int r1);   // columns [x0, x1), rows [r0, r1) of the strip: the open window
    static uint32_t ticks();                      // free-running: the DWT cycle counter on the board
    static uint32_t ticksToUs(uint32_t t);
    uint32_t hash_[kStrips][kTilesX];             // as last sent
    uint32_t dirty_[kStrips] = {};                // the tiles (bit tx) still to look at, of this frame or owed by one before
    uint32_t begunMs_ = 0;
    uint32_t begun_ = 0;                          // the frame in progress, or its drawing() (ticks)
    uint32_t strip1_ = 0;                         // how long the last strip took (ticks)
    const gfx::Canvas* frame_ = nullptr;          // in progress
    int strip_ = 0;                               // strips done
    uint32_t drawingAt_ = 0;                      // ticks
    bool drawing_ = false;
    bool went_ = false;                           // a strip past the first ones went out in it: a frame always gets that far
    int from_ = 0;                                // which strip past the first ones it goes on with
    uint32_t base_ = 0;                           // the last frame's
    uint32_t open_ = ~0u;                         // the tiles of a strip that the frame shows
    uint32_t under_[kStrips] = {};                // the tiles the panel still shows over another base(): they go whole
    uint32_t since_ = 0;                          // when the first of the frames that owe each other started (ticks)
    uint32_t sent_ = 0, rastered_ = 0, px_ = 0, spent_ = 0, listT_ = 0, rasterT_ = 0, sendT_ = 0;   // so far (time in ticks)
    bool cut_ = false;                            // ended early: dirty_ has what it left
    bool first_ = true;                           // the panel shows something the hashes do not know: send every tile
};

static_assert(Lcd::kTilesX <= 32 && Lcd::kStrips < 32, "a strip's dirty tiles are the bits of one word, and so are the strips");
static_assert(gfx::Canvas::kOpenBy == Lcd::kTileW, "a frame opens by whole tiles");

}  // namespace board

#endif
