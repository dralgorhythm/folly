#include "app/Workroom.h"

#include <new>

namespace app {

uint8_t* workroom() {
    static uint8_t* const room = new uint8_t[kWorkroom];
    return room;
}

void* sideroom() {
    static void* const room = ::operator new(kSideroom);
    return room;
}

}   // namespace app
