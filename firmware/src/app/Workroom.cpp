#include "app/Workroom.h"

namespace app {

uint8_t* workroom() {
    static uint8_t* const room = new uint8_t[kWorkroom];
    return room;
}

}   // namespace app
