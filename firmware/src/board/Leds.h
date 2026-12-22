#ifndef __BOARD_LEDS_H
#define __BOARD_LEDS_H

#include <stdint.h>

#include "app/Ui.h"
#include "board/Recovery.h"

// The ten lane-key LEDs (one colour each, one MCP23017 on I2C4) and the two 12-segment bars (two more). What they show is app/LedRules.h
// (shared with the web page); this only writes it. Expander set-up as the stock firmware (led_initialize).
namespace board {

class Leds {
   public:
    void init();
    // Main loop; writes only what changed, at most every 20 ms. True when it took the peaks (the caller then clears them).
    bool update(app::Ui& ui, float peakL, float peakR);

   private:
    bool setup(int dev);
    bool write(int dev, uint16_t bits);
#if DBOY_DIM
    void dimTo(bool dim);
#endif
    bool dim_ = false;   // lit through the pins' pull-ups (board/Dimmer.h)
    uint16_t layer_ = 0xFFFF, barL_ = 0xFFFF, barR_ = 0xFFFF;
    float level_ = 0;   // the left bar's falling peak
    uint32_t last_ = 0;
    bool ok_ = false;
    int failures_ = 0;
#if DBOY_I2C_RECOVERY
    bool up_[kLedChips] = {};   // each chip on its own: one that stopped answering is set up again, every kReviveMs until it takes it
    uint32_t lostAt_[kLedChips] = {};
#endif
};

extern Leds leds;

}  // namespace board

#endif
