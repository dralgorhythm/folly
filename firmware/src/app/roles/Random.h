#ifndef __APP_ROLES_RANDOM_H
#define __APP_ROLES_RANDOM_H

#include <stdint.h>

namespace app {

// The host tests seed it, so a screen state is the same every run.
class Random {
   public:
    virtual ~Random() {}
    virtual uint32_t random() = 0;                       // uniform 32 bits
};

}  // namespace app

#endif
