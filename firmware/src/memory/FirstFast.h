#pragma once
#include <stddef.h>
#include <stdint.h>

#include <new>

#include "core/Cold.h"

// A class's operator new for the one object the audio reads in every block: the first one made (the instrument's) gets the room its .cpp set aside
// in DTCM, any other (a bench's second instrument) the heap, which is SDRAM on the board. Main loop only.
//
//     alignas(T) NEMESIS_FORK_FAST_DATA static uint8_t room[sizeof(T)];   (T.cpp, where NEMESIS_FORK_FAST_DATA is defined: the board)
//     static memory::FirstFast first{room, sizeof(room), alignof(T)};
namespace memory {

struct FirstFast {
    uint8_t* room;   // nullptr: none set aside, always the heap
    size_t size, align;
    bool taken = false;

    DBOY_COLD void* take(size_t bytes) {
        if (!room || taken || bytes != size) return ::operator new(bytes, std::align_val_t(align));
        taken = true;
        return room;
    }
    DBOY_COLD void give(void* p) {
        if (p && p == room) taken = false;
        else ::operator delete(p, std::align_val_t(align));
    }
};

}  // namespace memory
