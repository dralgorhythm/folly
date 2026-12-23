#ifndef __APP_ROLES_BRIGHTNESS_H
#define __APP_ROLES_BRIGHTNESS_H

#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"

namespace app {

// How bright the instrument is: its own, not a song's, so it is kept in a file of its own on the card (MY FOLLY/LIGHT.TXT) and no load changes it.
struct Brightness {
    static constexpr int kSteps = 10;    // SCREEN's steps, the last is full
    static constexpr int kText = 24;     // the file's longest text, with its end
    uint8_t screen = kSteps;             // 1..kSteps: never dark, the knob that brings it back has to be seen
    bool dimKeys = false;                // the lane lights and the two bars at their one lower level
    bool operator==(const Brightness& o) const { return screen == o.screen && dimKeys == o.dimKeys; }

    // How long the backlight is on, in thousandths: the eye wants small steps at the bottom
    int permille() const {
        static constexpr int16_t kOn[kSteps] = {50, 80, 120, 180, 260, 360, 480, 620, 800, 1000};
        return kOn[screen - 1];
    }
    void print(Str<kText>& o) const { o.clear(); o.add("SCREEN ").num(screen).add("\nKEYS ").num(dimKeys ? 1 : 0).ch('\n'); }
    void parse(const char* t) {   // a line that is not one, or a number out of range, changes nothing
        const int s = number(t, "SCREEN "), k = number(t, "KEYS ");
        if (s >= 1 && s <= kSteps) screen = (uint8_t)s;
        if (k == 0 || k == 1) dimKeys = k == 1;
    }

   private:
    static int number(const char* t, const char* name) {
        const char* p = strstr(t, name);
        if (!p) return -1;
        p += strlen(name);
        constexpr int kMost = 99;   // (no value is longer: a run of digits can't overflow)
        int v = -1;
        for (; *p >= '0' && *p <= '9' && v <= kMost; ++p) v = (v < 0 ? 0 : v * 10) + (*p - '0');
        return v;
    }
};

// The lights, where the hardware can dim them.
class Lights {
   public:
    virtual ~Lights() {}
    virtual const Brightness* brightness() { return nullptr; }   // as it is now; nullptr: this one can't be dimmed, so no knob offers it
    virtual void setBrightness(const Brightness& b) {}           // at once; kept on the card when nothing plays
};

}  // namespace app

#endif
