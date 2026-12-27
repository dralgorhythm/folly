#ifndef __APP_ROLES_CLOCK_H
#define __APP_ROLES_CLOCK_H

#include <stdint.h>

namespace app {

// Time, in ms (wrap-safe: compare with a signed difference). The board reads the HAL tick; the host tests set it.
class Clock {
   public:
    virtual ~Clock() {}
    virtual uint32_t nowMs() = 0;
};

}   // namespace app

#endif
