#ifndef __PACKED_H
#define __PACKED_H

#include <stddef.h>
#include <stdint.h>

// What is packed in flash and used from SDRAM: texts, tables read when something is chosen or loaded, the pages and
// scenes (.packed in platform/STM32H723ZGTX_FLASH.ld), linked for the place where they are used. Packed with it, and
// copied on: ITCM's code, and to RAM_D1 the audio interrupt's tables (.tables) and more of its code
// (platform/d1_code.ld, d1_more.ld).
namespace memory {

constexpr uint32_t kPackedBytes = DBOY_PACKED_BYTES;   // at the end of the SDRAM (firmware/CMakeLists.txt)

// Call once, after mpuConfigure() and before sdramHeapEnable(): it uses ITCM and lent() as scratch memory. Nothing
// before it may read a text or a packed table, or call a function in ITCM (tools/pack_image.py --check).
void unpack();

// Runs the constructors of board/MadeLate.cpp's objects and of .sdram_bss. Call once, right after sdramHeapEnable().
void makeLate();
// the room of the largest of them, for unpack() alone, which must leave it all zero again
void* lent();

// The start of the packed part, which unpack() copied on: never read again, so the heap gets it. In whole steps, for
// the MPU (mpuSealPacked).
constexpr size_t kGivenStep = 16 * 1024;
size_t packedGiven();   // bytes

}   // namespace memory

#endif
