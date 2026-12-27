#ifndef __PACKED_H
#define __PACKED_H

#include <stddef.h>
#include <stdint.h>

// What is packed in flash and used from SDRAM: every text, tables that are read when something is chosen or loaded, and
// the pages and scenes and what the keys do on them. A pointer to it is an ordinary pointer: the linker places it where it is used
// (.packed in platform/STM32H723ZGTX_FLASH.ld says what), and it is unpacked there once. The code that runs from ITCM is packed with it, and copied,
// and so are the tables that the sound's interrupt reads (.tables) and more of the sound's code (platform/d1_code.ld, d1_more.ld), to RAM_D1.
namespace memory {

constexpr uint32_t kPackedBytes = DBOY_PACKED_BYTES;   // the end of the SDRAM (firmware/CMakeLists.txt)

// Call once, after mpuConfigure() and before sdramHeapEnable(): ITCM is its scratch memory until the code comes there, and so is lent(). Nothing before it may read a text or a packed table, or call
// a function that runs from ITCM (tools/pack_image.py --check).
void unpack();

// The objects of board/MadeLate.cpp, and what the pages remember (.sdram_bss), get their constructors run: once, right after sdramHeapEnable().
void makeLate();
void* lent();   // the room of the largest of them, for unpack() alone, which leaves it all zero again as a constructor expects it (MadeLate.cpp has it)

// The start of the packed part is what unpack() copied to ITCM and the internal RAMs: nothing reads it again, so the heap ends behind it and not before it.
// In whole steps, because the memory protection unit lets the heap write there (mpuSealPacked).
constexpr size_t kGivenStep = 16 * 1024;
size_t packedGiven();   // bytes

}  // namespace memory

#endif
