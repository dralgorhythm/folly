// board::Lcd's bus on the host: what the panel would receive, recorded (tests/board/FakeLcdBus.h).
#include "FakeLcdBus.h"

#include <chrono>

#include "board/Lcd.h"

FakeLcdBus gLcdBus;

namespace board {

uint32_t Lcd::ticks() {
    return (uint32_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
uint32_t Lcd::ticksToUs(uint32_t t) { return t / 1000u; }

void Lcd::init() { gLcdBus.writes.clear(); gLcdBus.on = true; first_ = true; frame_ = nullptr; }
void Lcd::backlight(bool on) { gLcdBus.on = on; }
void Lcd::power(bool on) { gLcdBus.on = on; }

void Lcd::window(int x0, int y0, int x1, int y1) {
    gLcdBus.writes.push_back({x0, y0, x1, y1, {}});
    ++gLcdBus.windowOpen;
}

void Lcd::sendTile(const uint16_t* strip, int tx, int rows) {
    LcdWrite& w = gLcdBus.writes.back();
    --gLcdBus.windowOpen;
    for (int r = 0; r < rows; ++r) {
        const uint16_t* p = strip + r * gfx::kWidth + tx * kTileW;
        w.px.insert(w.px.end(), p, p + kTileW);
    }
}

}  // namespace board
