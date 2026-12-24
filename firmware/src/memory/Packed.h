#ifndef __PACKED_H
#define __PACKED_H

#include <stdint.h>

// What is packed in flash and used from SDRAM: every text, tables that are read when something is chosen or loaded, and
// the pages and scenes and what the keys do on them. A pointer to it is an ordinary pointer: the linker places it where it is used
// (.packed in platform/STM32H723ZGTX_FLASH.ld says what), and it is unpacked there once. The code that runs from ITCM is packed with it, and copied,
// and so are the tables that the sound's interrupt reads (.tables), to RAM_D1.
namespace memory {

constexpr uint32_t kPackedBytes = DBOY_PACKED_BYTES;   // the end of the SDRAM (firmware/CMakeLists.txt)

// Call once, after mpuConfigure() and before sdramHeapEnable(): the start of the heap is its scratch memory. Nothing before it may read a text or a packed table, or call
// a function that runs from ITCM (tools/pack_image.py --check).
void unpack();

}  // namespace memory

#endif
