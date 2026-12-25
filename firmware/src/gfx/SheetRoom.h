#pragma once

#include <stddef.h>
#include <stdint.h>

namespace gfx {

// Room for a picture a scene works out as it plays (a live Backdrop), one a scene, at namespace scope: `SheetRoom gSheet(bytes);`. The first Canvas takes
// it, at start-up, as it unpacks the fonts: after that the board's heap is sealed (memory/SdramHeap.h), and a scene that took its own when it was
// first seen took it then. The constructor runs before the panel's packed code is there (tools/pack_image.py), so it is never a function of its own.
class SheetRoom {
   public:
    __attribute__((always_inline)) explicit SheetRoom(size_t bytes) : bytes_(bytes), next_(first()) { first() = this; }
    SheetRoom(const SheetRoom&) = delete;
    SheetRoom& operator=(const SheetRoom&) = delete;
    uint8_t* px() const { return px_; }
    static void takeAll() {
        for (SheetRoom* r = first(); r; r = r->next_) if (!r->px_) r->px_ = new uint8_t[r->bytes_]();
    }

   private:
    __attribute__((always_inline)) static SheetRoom*& first() { static SheetRoom* f = nullptr; return f; }
    size_t bytes_;
    SheetRoom* next_;
    uint8_t* px_ = nullptr;
};

}  // namespace gfx
