#ifndef __APP_ROLES_BRIGHTNESS_H
#define __APP_ROLES_BRIGHTNESS_H

#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"

namespace app {

// The instrument's own, not a song's: how bright it is and how loud its headphones are. Kept in MY FOLLY/LIGHT.TXT, and
// no load changes it.
struct Brightness {
    static constexpr int kSteps = 10;   // the last is full
    static constexpr int kText = 40;   // the file's longest, with its end
    uint8_t screen = kSteps;   // 1..kSteps: never dark, or the knob can't be found
    bool dimKeys = false;   // the lane lights and the two bars, at their one lower level
    // The headphones alone, in dB: MAIN turns them and LINE OUT together. The top is for a MAIN turned down for the PA.
    static constexpr int kPhonesLow = -40, kPhonesTop = 6;
    int8_t phones = 0;
    bool operator==(const Brightness& o) const {
        return screen == o.screen && dimKeys == o.dimKeys && phones == o.phones;
    }

    // The backlight's on time: small steps at the bottom, as the eye wants
    int permille() const {
        static constexpr int16_t kOn[kSteps] = {50, 80, 120, 180, 260, 360, 480, 620, 800, 1000};
        return kOn[screen - 1];
    }
    void print(Str<kText>& o) const {
        o.clear();
        o.add("SCREEN ").num(screen).add("\nKEYS ").num(dimKeys ? 1 : 0).ch('\n');
        if (phones) o.add("PHONES ").num(phones - kPhonesLow).ch('\n');   // steps up from the lowest
    }
    void parse(const char* t) {   // a bad line or number changes nothing
        const int s = number(t, "SCREEN "), k = number(t, "KEYS "), p = number(t, "PHONES ");
        if (s >= 1 && s <= kSteps) screen = (uint8_t)s;
        if (k == 0 || k == 1) dimKeys = k == 1;
        if (p >= 0 && p <= kPhonesTop - kPhonesLow) phones = (int8_t)(p + kPhonesLow);
    }

   private:
    static int number(const char* t, const char* name) {
        const char* p = strstr(t, name);
        if (!p) return -1;
        p += strlen(name);
        constexpr int kMost = 99;   // so a run of digits can't overflow
        int v = -1;
        for (; *p >= '0' && *p <= '9' && v <= kMost; ++p) v = (v < 0 ? 0 : v * 10) + (*p - '0');
        return v;
    }
};

class Lights {
   public:
    virtual ~Lights() {}
    virtual const Brightness* brightness() { return nullptr; }   // nullptr: can't be dimmed, no knob offers it
    virtual void setBrightness(const Brightness& b) {}   // at once; kept on the card when nothing plays
    virtual bool hasPhones() const { return false; }   // true: Brightness::phones is heard, and a knob offers it
};

}   // namespace app

#endif
