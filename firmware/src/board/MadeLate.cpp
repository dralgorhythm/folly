// The two largest objects, made after the unpacking and not before main(): the linker script packs their constructors
// (.packed), and memory::makeLate() runs them. Nothing may use either before startAndLoop().
#include "board/Device.h"
#include "memory/Packed.h"
#include "memory/PackedForm.h"

namespace device {
audio::Instrument instrument;
// both the sound and the main loop read it all the time: DTCM never waits
__attribute__((section(".dtcm_bss"))) app::Transport transport;
}   // namespace device

void* memory::lent() {
    static_assert(sizeof(device::instrument) >= sizeof(packed::Second), "the unpacking learns in its room");
    return &device::instrument;
}
