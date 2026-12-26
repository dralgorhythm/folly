// What is made after the unpacking and not before main(): the two largest objects, whose constructors are 8 KB of code that runs once. The linker script packs
// those (.packed) and keeps this file out of the constructors that run first; memory::makeLate() runs them. Nothing may use one of these before startAndLoop().
#include "board/Device.h"
#include "memory/Packed.h"
#include "memory/PackedForm.h"

namespace device {
audio::Instrument instrument;
app::Transport transport;
}  // namespace device

void* memory::lent() {
    static_assert(sizeof(device::instrument) >= sizeof(packed::Second), "the unpacking learns in its room");
    return &device::instrument;
}
