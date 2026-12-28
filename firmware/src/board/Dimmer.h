#pragma once
#include <stdint.h>

#include "app/roles/Brightness.h"

// The screen's and the key lights' brightness. The screen: PG14, the enable pin of the backlight's driver (MP3302),
// takes a 200 Hz to 1 kHz square wave as its dimming input, made by TIM23's channel 3. The keys and bars: their
// expanders only know on and off, but an input pin with its pull-up (MCP23017, GPPU) lights dimly: the one lower level
// (Leds.cpp).
namespace board {

class Dimmer {
   public:
    void load();   // call once the card is mounted
    void keep(uint32_t now, bool busy);   // main loop: to the card, once the knob has rested and nothing plays
    const app::Brightness& now() const { return now_; }
    void set(const app::Brightness& b);
    void backlight(bool on);   // the panel's light, at this brightness (Lcd)

   private:
    app::Brightness now_;
    bool on_ = false, due_ = false;
    uint32_t setAt_ = 0;
};

extern Dimmer dimmer;

}   // namespace board
