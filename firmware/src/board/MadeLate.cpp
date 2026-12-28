// The two largest objects, made after the unpacking and not before main(): the linker script packs their constructors
// (.packed), and memory::makeLate() runs them. Nothing may use either before startAndLoop().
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
