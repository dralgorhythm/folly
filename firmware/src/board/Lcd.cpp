#include "board/Lcd.h"

#include <string.h>


#ifndef DBOY_LCD_FAKE_BUS
#include <initializer_list>

#include "main.h"
#include "board/Nt35510Init.h"
#include "board/Dimmer.h"
#include "perf/CycleCounter.h"
#define LCD_DTCM __attribute__((section(".dtcm_bss")))
extern uint32_t SystemCoreClock;
#else
#define LCD_DTCM
#endif

namespace board {

// the strip being rasterised: 38 KB in DTCM (single-cycle, and the CPU is the only one touching it). start() also uses it, before the first
// strip, to take the frame's tile signatures.
alignas(8) LCD_DTCM static uint16_t gStrip[gfx::kWidth * 20];
// each tile's signature, as last sent (3.2 KB, beside the strip)
LCD_DTCM static uint32_t gSig[Lcd::kStrips * Lcd::kTilesX];
static_assert(sizeof(gStrip) >= sizeof(gSig), "start() takes the new signatures in the strip");
// each tile's ink box (gfx::Canvas::signatures), as last sent and in the frame in progress: a changed tile sends only the union of the two
// (6.5 KB in AXI SRAM: read once a tile a frame)
static uint32_t gInk[Lcd::kStrips * Lcd::kTilesX], gInkNew[Lcd::kStrips * Lcd::kTilesX];

#ifndef DBOY_LCD_FAKE_BUS
// ---- the bus (the host's is tests/board/FakeLcdBus.cpp)
#define LCD_DATA_PORT GPIOB
static inline void csLow() { LCD_CS_GPIO_Port->BSRR = (uint32_t)LCD_CS_Pin << 16U; }
static inline void csHigh() { LCD_CS_GPIO_Port->BSRR = LCD_CS_Pin; }
static inline void rsCmd() { LCD_RS_GPIO_Port->BSRR = (uint32_t)LCD_RS_Pin << 16U; }
static inline void rsData() { LCD_RS_GPIO_Port->BSRR = LCD_RS_Pin; }
static inline void strobe() {
    LCD_WR_GPIO_Port->BSRR = (uint32_t)LCD_WR_Pin << 16U;   // low
    LCD_WR_GPIO_Port->BSRR = LCD_WR_Pin;                    // high: the panel latches
}

uint32_t Lcd::ticks() { return perf::cycles(); }
uint32_t Lcd::ticksToUs(uint32_t t) { return (uint32_t)((uint64_t)t * 1000000u / SystemCoreClock); }

void Lcd::command(uint16_t c) { rsCmd(); LCD_DATA_PORT->ODR = c; strobe(); }
void Lcd::data(uint16_t d) { rsData(); LCD_DATA_PORT->ODR = d; strobe(); }

#if DBOY_LCD_ID
// Slow on purpose: a microsecond a phase is far past any 8080 controller's read cycle, and it runs a few times at start-up only. The data pins are inputs before
// RD falls and until it is back up, so the panel and the port never drive the same wires.
void Lcd::read(uint16_t c, uint16_t (&out)[kReads]) {
    constexpr uint32_t kAllOutputs = 0x55555555u;   // GPIOB carries the 16 data lines and nothing else
    auto wait = [] { const uint32_t t0 = perf::cycles(); while (perf::cycles() - t0 < SystemCoreClock / 1000000u) {} };
    csLow();
    command(c);
    rsData();
    LCD_DATA_PORT->MODER = 0;
    wait();
    for (uint16_t& v : out) {
        LCD_RD_GPIO_Port->BSRR = (uint32_t)LCD_RD_Pin << 16U;
        wait();
        v = (uint16_t)LCD_DATA_PORT->IDR;
        LCD_RD_GPIO_Port->BSRR = LCD_RD_Pin;
        wait();
    }
    LCD_DATA_PORT->MODER = kAllOutputs;
    csHigh();
}
#endif

#if DBOY_LCD_SOFT_EDGES
// The 16 data lines and the strobes swing at the port's fastest edge as the stock firmware sets it, next to the codec's analogue side. One step up from the
// slowest: does the noise floor drop, and does the picture stay whole?
static void softEdges() {
    LCD_DATA_PORT->OSPEEDR = 0x55555555u;   // medium, all 16
    const uint32_t both = GPIO_OSPEEDR_OSPEED0, medium = GPIO_SPEED_FREQ_MEDIUM;
    for (uint32_t pin : {LCD_CS_Pin, LCD_RD_Pin, LCD_WR_Pin, LCD_RS_Pin}) {
        const uint32_t at = 2u * (uint32_t)__builtin_ctz(pin);   // two bits a pin
        GPIOD->OSPEEDR = (GPIOD->OSPEEDR & ~(both << at)) | medium << at;
    }
}
#endif

void Lcd::backlight(bool on) {
#if DBOY_DIM
    dimmer.backlight(on);
    return;
#endif
    if (on) LCD_BL_GPIO_Port->BSRR = LCD_BL_Pin;
    else LCD_BL_GPIO_Port->BSRR = (uint32_t)LCD_BL_Pin << 16U;
}

void Lcd::init(const Meanwhile* work, int count) {
    const auto wait = [&](uint32_t ms) {
        const uint32_t from = HAL_GetTick();
        if (count > 0) { --count; (*work++)(); }
        const uint32_t gone = HAL_GetTick() - from;
        if (gone <= ms) HAL_Delay(ms - gone);   // (at least a tick over, as HAL_Delay(ms) itself)
    };
    backlight(false);
#if DBOY_LCD_SOFT_EDGES
    softEdges();
#endif
    LCD_RD_GPIO_Port->BSRR = LCD_RD_Pin;
    LCD_WR_GPIO_Port->BSRR = LCD_WR_Pin;
    csLow();
    // the stock reset timing
    wait(250);
    HAL_GPIO_WritePin(LCD_RESET_GPIO_Port, LCD_RESET_Pin, GPIO_PIN_RESET);
    wait(100);
    HAL_GPIO_WritePin(LCD_RESET_GPIO_Port, LCD_RESET_Pin, GPIO_PIN_SET);
    wait(120);
    for (const uint16_t* p = kNt35510Init; *p != 0xFFFF;) {
        const uint16_t cmd = *p++, delay = *p++, n = *p++;
        command(cmd);
        for (int i = 0; i < n; ++i) data(*p++);
        if (delay) wait(delay);
    }
    // landscape, as the stock firmware (LANDSCAPE_1: row/column exchange, bottom to top)
    command(0x3600);
    data(0x20 | 0x80);
    command(0x2900);   // display on
#if DBOY_LCD_ID
    read(0xDA00, id.id1);
    read(0xDB00, id.id2);
    read(0xDC00, id.id3);
    read(0x0C00, id.format);
#endif
    // black, then the light
    window(0, 0, gfx::kWidth - 1, gfx::kHeight - 1);
    csLow();
    rsData();
    LCD_DATA_PORT->ODR = 0;
    for (uint32_t i = 0; i < (uint32_t)gfx::kWidth * gfx::kHeight; ++i) strobe();
    csHigh();
    backlight(true);
    first_ = true;
}

void Lcd::sendTile(const uint16_t* strip, int x0, int x1, int r0, int r1) {
    csLow();
    rsData();
    volatile uint32_t* odr = &LCD_DATA_PORT->ODR;
    volatile uint32_t* wr = &LCD_WR_GPIO_Port->BSRR;
    const uint32_t wrLow = (uint32_t)LCD_WR_Pin << 16U, wrHigh = LCD_WR_Pin;
    // The bus, not the CPU, is the limit (~3 GPIO stores a pixel, docs/HARDWARE_AUDIT.md): skip the data store when the pixel repeats
    // the last one, since ODR still holds it. Flat fills then cost 2 stores a pixel instead of 3. window() has written ODR since, so
    // the first pixel of a tile always goes out.
    uint32_t last = 0x10000;   // no RGB565 value
    for (int r = r0; r < r1; ++r) {
        const uint16_t* p = strip + r * gfx::kWidth;
        for (int i = x0; i < x1; ++i) {
            const uint32_t px = p[i];
            if (px != last) { *odr = px; last = px; }
            *wr = wrLow;
            *wr = wrHigh;
        }
    }
    csHigh();
}

// the display on or off (the screen saver): DISPON 0x2900 / DISPOFF 0x2800, and the backlight
void Lcd::power(bool on) {
    if (!on) {
        backlight(false);
        csLow();
        command(0x2800);   // display off: a self-lit panel stops emitting, a backlit one stays black
        csHigh();
    } else {
        csLow();
        command(0x2900);   // display on
        csHigh();
        backlight(true);
    }
}

void Lcd::window(int x0, int y0, int x1, int y1) {
    csLow();
    command(0x2A00); data((uint16_t)(x0 >> 8));
    command(0x2A01); data((uint16_t)(x0 & 0xFF));
    command(0x2A02); data((uint16_t)(x1 >> 8));
    command(0x2A03); data((uint16_t)(x1 & 0xFF));
    command(0x2B00); data((uint16_t)(y0 >> 8));
    command(0x2B01); data((uint16_t)(y0 & 0xFF));
    command(0x2B02); data((uint16_t)(y1 >> 8));
    command(0x2B03); data((uint16_t)(y1 & 0xFF));
    command(0x2C00);   // memory write
    rsData();
    csHigh();
}

#endif  // DBOY_LCD_FAKE_BUS

// ---- the presenter (the host builds this part too)

constexpr int kGap = 3;   // tiles: drawing this many costs about what one more walk of a full page's list does

void Lcd::sleep(bool off) {
    power(!off);
    if (off) return;
    frame_ = nullptr;   // a frame in progress is given up: the next start() sends all of its successor
    first_ = true;   // the panel kept its memory, but every tile is sent again so nothing stale can show
}

void Lcd::start(const gfx::Canvas& frame) {
    const uint32_t t0 = ticks();
    if (!owed()) { since_ = t0; from_ = 0; }
    if (frame_) first_ = true;   // the last frame is not all out: what the panel shows is a mix, so all of this one goes
    frame_ = &frame;
    strip_ = 0;
    went_ = false;
    sent_ = rastered_ = px_ = 0;
    rasterT_ = sendT_ = 0;
    // the new signatures in the strip (free until the first strip), against the last ones: the tiles to look at
    uint32_t* sig = reinterpret_cast<uint32_t*>(gStrip);
    frame.signatures(sig, kTileW, kStripRows, kTilesX, kStrips, gInkNew);
    const uint32_t base = frame.base();
    const uint32_t was = open_, all = (1u << kTilesX) - 1;
    open_ = first_ ? all : all >> (kTilesX - (frame.openTo() - frame.openFrom()) / kTileW) << frame.openFrom() / kTileW;   // (at least a tile)
    if (base != base_ || (was & open_) != all) whole_ = (1u << kStrips) - 1;   // a new background or backdrop: the pixels under the ink moved too, so a changed tile goes whole
    base_ = base;
    for (int s = 0; s < kStrips; ++s) {
        uint32_t bits = dirty_[s];   // (owed)
        for (int tx = 0; tx < kTilesX; ++tx) {
            if (!(open_ >> tx & 1)) continue;
            const int i = s * kTilesX + tx;
            if (first_ || sig[i] != gSig[i]) bits |= 1u << tx;
            gSig[i] = sig[i];
        }
        dirty_[s] = bits;
    }
    spent_ = ticks() - t0;
}

bool Lcd::resume(uint32_t budgetUs) {
    if (!frame_) return true;
    constexpr int kRest = kStrips - kFirstStrips;
    const uint32_t t0 = ticks();
    const auto over = [&] { return pictureUs && budgetUs && !first_ && ticksToUs(spent_ + (ticks() - t0)) >= pictureUs; };
    bool cut = false;
    do {
        const int s = strip_ < kFirstStrips ? strip_ : kFirstStrips + (from_ + strip_ - kFirstStrips) % kRest;
        const uint32_t bits = dirty_[s] & open_, whole = whole_ >> s & 1;
        if (bits && strip_ >= kFirstStrips) {   // (a strip with nothing to look at takes no time, and ends nothing)
            if (went_ && over()) { cut = true; break; }
            went_ = true;
        }
        ++strip_;
        dirty_[s] &= ~open_;
        whole_ &= ~(1u << s);
        if (!bits) continue;
        const int y0 = s * kStripRows;
        // the columns with a tile to look at. A gap of clean ones is left out where it is wide enough to pay for reading the list once more.
        const uint32_t r0 = ticks();
        for (uint32_t left = bits; left;) {
            const int from = __builtin_ctz(left);
            int to = from + 1;
            for (int tx = to; tx < kTilesX && tx - to < kGap; ++tx) if (left >> tx & 1) to = tx + 1;
            frame_->raster(gStrip, y0, kStripRows, from * kTileW, to * kTileW);
            left &= ~((1u << to) - 1);
        }
        rasterT_ += ticks() - r0;
        for (int tx = 0; tx < kTilesX; ++tx) {
            if (!(bits >> tx & 1)) continue;
            ++rastered_;
            // FNV-1a over the tile, a word (two pixels) at a time
            uint32_t h = 2166136261u;
            for (int r = 0; r < kStripRows; ++r) {
                const uint16_t* px = gStrip + r * gfx::kWidth + tx * kTileW;
                for (int i = 0; i < kTileW; i += 8) {
                    uint32_t w[4];   // count-ok: the loop unrolled
                    memcpy(w, px + i, sizeof w);   // two pixels a word, without an aliasing cast
                    h = (h ^ w[0]) * 16777619u;
                    h = (h ^ w[1]) * 16777619u;
                    h = (h ^ w[2]) * 16777619u;
                    h = (h ^ w[3]) * 16777619u;
                }
            }
            const int i = s * kTilesX + tx;
            const uint32_t was = gInk[i];
            gInk[i] = gInkNew[i];
            if (!first_ && h == hash_[s][tx]) continue;   // the commands moved, the pixels did not
            hash_[s][tx] = h;
            // Outside both frames' ink the tile is background in both, so only the union can differ (the whole tile when the panel's
            // content is unknown). An empty union with changed pixels cannot happen; the whole tile then, to be safe.
            const uint32_t box = first_ || whole ? 0 : gfx::Canvas::inkUnion(was, gInkNew[i]);
            const int bx0 = box ? (int)(box & 255) : 0, bx1 = box ? (int)(box >> 8 & 255) : kTileW;
            const int by0 = box ? (int)(box >> 16 & 255) : 0, by1 = box ? (int)(box >> 24) : kStripRows;
            const int x = tx * kTileW;
            const uint32_t w0 = ticks();
            window(x + bx0, y0 + by0, x + bx1 - 1, y0 + by1 - 1);
            sendTile(gStrip, x + bx0, x + bx1, by0, by1);
            sendT_ += ticks() - w0;
            ++sent_;
            px_ += (uint32_t)((bx1 - bx0) * (by1 - by0));
        }
    } while (strip_ < kStrips && (budgetUs == 0 || ticksToUs(ticks() - t0) < budgetUs));
    const uint32_t pass = ticks() - t0;
    spent_ += pass;
    if (pass > split.maxPass) split.maxPass = pass;
    if (strip_ < kStrips && !cut) return false;
    if (cut) from_ = (from_ + strip_ - kFirstStrips) % kRest;
    frame_ = nullptr;
    first_ = false;
    cut_ = cut;
    tilesSent = sent_;
    pixelsSent = px_;
    tilesRastered = rastered_;
    lastPresentUs = ticksToUs(spent_);
    split.raster += rasterT_;
    split.send += sendT_;
    split.hash += spent_ - rasterT_ - sendT_;   // the rest: the signatures, hashing and comparing the tiles
    split.tiles += sent_;
    ++split.frames;
    if (spent_ > split.maxFrame) split.maxFrame = spent_;
    if (!cut && ticks() - since_ > split.maxWhole) split.maxWhole = ticks() - since_;
    return true;
}

}  // namespace board
