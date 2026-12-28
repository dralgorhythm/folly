// The two largest objects, made after the unpacking and not before main(): their constructors are 8 KB of code that
// runs once, which the linker script packs (.packed) and keeps out of the constructors that run first;
// memory::makeLate() runs them. Nothing may use one of these before startAndLoop().
#include "board/Device.h"
#include "memory/Packed.h"
#include "memory/PackedForm.h"

namespace device {
audio::Instrument instrument;
app::Transport transport;
}   // namespace device

void* memory::lent() {
    static_assert(sizeof(device::instrument) >= sizeof(packed::Second), "the unpacking learns in its room");
    return &device::instrument;
}
