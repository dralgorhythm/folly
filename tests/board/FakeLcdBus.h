#pragma once
// The host's panel bus for board::Lcd (built with DBOY_LCD_FAKE_BUS): every tile that reaches the panel, as its window
// and its pixels, in order.
#include <stdint.h>

#include <vector>

struct LcdWrite {
    int x0, y0, x1, y1;
    std::vector<uint16_t> px;
    bool operator==(const LcdWrite& o) const {
        return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1 && px == o.px;
    }
};

struct FakeLcdBus {
    std::vector<LcdWrite> writes;
    int windowOpen = 0;   // a window() not yet followed by its pixels
    bool on = true;
    uint64_t clockNs = 0;   // ticks(): the host's steady clock, in ns
};

extern FakeLcdBus gLcdBus;
