#pragma once

#include <stddef.h>
#include <stdint.h>

namespace gfx {

// Room for a live Backdrop, one a scene. Must be at namespace scope: the first Canvas takes it at start-up, before the
// board's heap is sealed (memory/SdramHeap.h).
class SheetRoom {
   public:
    // inline: it runs in a static constructor, before the packed code (a scene's own) is there
    [[gnu::always_inline]] explicit SheetRoom(size_t bytes) : bytes_(bytes), next_(first()) { first() = this; }
    SheetRoom(const SheetRoom&) = delete;
    SheetRoom& operator=(const SheetRoom&) = delete;
    uint8_t* px() const { return px_; }
    static void takeAll() {
        for (SheetRoom* r = first(); r; r = r->next_)
            if (!r->px_) r->px_ = new uint8_t[r->bytes_]();
    }

   private:
    static SheetRoom*& first() {
        static SheetRoom* f = nullptr;
        return f;
    }
    size_t bytes_;
    SheetRoom* next_;
    uint8_t* px_ = nullptr;
};

}   // namespace gfx
