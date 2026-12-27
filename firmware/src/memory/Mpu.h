#ifndef __MPU_H
#define __MPU_H

#include <stddef.h>
#include <stdint.h>

// Memory protection / cache set-up for the STM32H723 (Cortex-M7, 32 KB I-cache + 32 KB D-cache).
//
// The D-cache is on: with the default project playing the board took 877% of the audio budget without it (the GUI froze), 125-147% with it.
// Region 4 makes the SDRAM Normal memory, because the default map treats 0xC0000000 as Device memory, where an unaligned access is a
// UsageFault (first run on the board).
//
// Map, highest region number wins where regions overlap:
//   region 0  0x60000000-0xDFFFFFFF          NO ACCESS, execute-never            <- background against speculation (ES0491 2.1.1)
//   region 1  dmaBuffers (1 KB, AXI SRAM)   Normal, NON-cacheable, shareable   <- I2S DMA
//   region 2  0x38000000 (16 KB, SRAM4)     Normal, NON-cacheable, shareable   <- code (region 8 once unpacked); its first 2 KB uncached
//   region 3  0xC0000000 (256 MB)           NO ACCESS                          <- guard, see below
//   region 4  0xC0000000 (16 MB, SDRAM)     Normal; cacheable, write-back write-allocate
//   region 5  0x00000000 (256 B, ITCM)      NO ACCESS                          <- null-pointer trap; .itcm starts at 0x100
//   region 6  0x30000000 (32 KB, SRAM1/2)   Normal, NON-cacheable, shareable   <- the debug mailbox, read by the probe
//   regions 6 and 8, without the mailbox and once unpacked: SRAM1/2 and SRAM4 past its first 2 KB, cacheable, read-only <- the sound's code runs from there
//   region 7  the end of the SDRAM            Normal; cacheable, read-only        <- what was unpacked (memory/Packed.h); code runs from it
//   region 9  the eighth the heap ends in     as region 4                         <- what was only copied on from the start of region 7's part: the heap's (memory::packedGiven())
//   region 10 the start of RAM_D1             Normal; cacheable, read-only        <- what was copied there: the sound's tables, and code of it. In whole eighths of 64 or 128 KB
// Everything else uses the default map (flash and AXI SRAM cacheable, TCM uncached, peripherals device).
//
// Why the guard: the Cortex-M7 may speculatively read any address in a cacheable region's neighbourhood.
// The FMC decodes 256 MB at 0xC0000000 but only 16 MB is populated; a speculative read of the rest can
// stall or fault the bus. Region 3 makes those addresses inaccessible, region 4 re-enables the real chip.
//
// RULE for anyone adding DMA that targets SDRAM (SD card samples, display): the DMA write bypasses the cache,
// so call memory::invalidateAfterDma(ptr, len) before the CPU reads it, and memory::cleanBeforeDma(ptr, len)
// before a DMA reads data the CPU wrote.
namespace memory {

// Configure the MPU and enable the D-cache. Call after Sdram_Initialize().
void mpuConfigure();

// What memory::unpack() wrote, the last kPackedBytes of the SDRAM: out of the D-cache, then a region of its own that can't be written, but for its start (packedGiven()).
void mpuSealPacked();

void cleanBeforeDma(const void* p, size_t len);      // CPU wrote it, DMA will read it
void invalidateAfterDma(void* p, size_t len);        // DMA wrote it, CPU will read it. p and len must be 32-byte aligned (else Error_Handler)

}  // namespace memory

#endif
