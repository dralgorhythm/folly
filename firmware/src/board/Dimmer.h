#pragma once
#include <stdint.h>

#include "app/roles/Brightness.h"

// The screen's and the key lights' brightness (release list M25). Staged: DBOY_DIM, docs/BOARD_TESTING.md. Without it nothing here is used.
//
// The screen: PG14 is the enable pin of the backlight's driver (MP3302, through R4 and R7), which takes a 200 Hz to 1 kHz square wave as its dimming
// input (its datasheet), and PG14 is also TIM23's channel 3. So the timer makes the wave and nothing runs for it. Full is the pin held high, as without this.
// The keys and bars: their expanders only know on and off, but each pin also has a pull-up of about 100 kOhm (MCP23017, GPPU). A light whose pin is an input
// is lit through that, one whose pin is an output driven low is dark: one lower level, with no more bus traffic than before (board/Leds.cpp).
namespace board {

class Dimmer {
   public:
    void load();                        // from the card, once it is mounted
    void keep(uint32_t now, bool busy);   // main loop: to the card, when the knob has rested and nothing plays
    const app::Brightness& now() const { return now_; }
    void set(const app::Brightness& b);
    void backlight(bool on);            // the panel's light on at this brightness, or off (Lcd)

   private:
    app::Brightness now_;
    bool on_ = false, due_ = false;
    uint32_t setAt_ = 0;
};

extern Dimmer dimmer;

}  // namespace board
