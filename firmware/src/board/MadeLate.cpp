// What is made after the unpacking and not before main(): the two largest objects, whose constructors are 8 KB of code that runs once. The linker script packs
// those (.packed) and keeps this file out of the constructors that run first; memory::makeLate() runs them. Nothing may use one of these before startAndLoop().
#include "board/Device.h"

namespace device {
audio::Instrument instrument;
app::Transport transport;
}  // namespace device
