#ifndef __PACKED_H
#define __PACKED_H

#include <stddef.h>
#include <stdint.h>

// What is packed in flash and used from SDRAM: every text, tables read when something is chosen or loaded, the pages
// and scenes. The linker places it where it is used (.packed in platform/STM32H723ZGTX_FLASH.ld says what), so a
// pointer to it is an ordinary pointer. Packed with it, and copied: the code that runs from ITCM, and to RAM_D1 the
// tables that the sound's interrupt reads (.tables) and more of its code (platform/d1_code.ld, d1_more.ld).
namespace memory {

constexpr uint32_t kPackedBytes = DBOY_PACKED_BYTES;   // the end of the SDRAM (firmware/CMakeLists.txt)

// Call once, after mpuConfigure() and before sdramHeapEnable(): ITCM is its scratch memory until the code comes there,
// and so is lent(). Nothing before it may read a text or a packed table, or call a function that runs from ITCM
// (tools/pack_image.py --check).
void unpack();

// Runs the constructors of board/MadeLate.cpp's objects and of what the pages remember (.sdram_bss). Call once, right
// after sdramHeapEnable().
void makeLate();
// the room of the largest of them, for unpack() alone, which must leave it all zero again as a constructor expects it
// (MadeLate.cpp has it)
void* lent();

// The start of the packed part is what unpack() copied to ITCM and the internal RAMs: nothing reads it again, so it is
// the heap's. In whole steps, because the memory protection unit lets the heap write there (mpuSealPacked).
constexpr size_t kGivenStep = 16 * 1024;
size_t packedGiven();   // bytes

}   // namespace memory

#endif
