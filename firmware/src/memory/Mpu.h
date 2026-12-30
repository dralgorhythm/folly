#ifndef __MPU_H
#define __MPU_H

#include <stddef.h>
#include <stdint.h>

// The STM32H723's MPU regions and caches. The highest region number wins where regions overlap.
//   region 0   0x60000000-0xDFFFFFFF       no access, against speculation (erratum ES0491 2.1.1)
//   region 1   dmaBuffers (AXI SRAM)       uncached: I2S DMA
//   region 2   0x38000000 (16 KB, SRAM4)   uncached; past its first 2 KB region 8 takes over once code is unpacked
//              there
//   region 3   0xC0000000 (256 MB)         no access: the FMC decodes it all, but only 16 MB exists, and a speculative
//              read of the rest can stall the bus
//   region 4   0xC0000000 (16 MB, SDRAM)   cached, write-back, write-allocate. By default it would be Device memory,
//              where an unaligned access faults
//   region 5   0x00000000 (256 B, ITCM)    no access: traps null pointers (.itcm starts at 0x100)
//   region 6   0x30000000 (32 KB, SRAM1/2) uncached with the debug mailbox; else cached, read-only code
//   region 7   the end of the SDRAM        cached, read-only: what was unpacked (memory/Packed.h)
//   region 8   SRAM4 past its first 2 KB   cached, read-only: code
//   region 9   part of region 7            as region 4: given back to the heap (memory::packedGiven())
//   region 10  the start of RAM_D1         cached, read-only: the sound's tables and code, in eighths of 64 or 128 KB
//   region 11  the 128 KB before region 7  as region 7, as far as what was unpacked reaches
// The rest uses the default map: flash and AXI SRAM cached, TCM uncached, peripherals device.
// DMA to or from SDRAM bypasses the cache: call invalidateAfterDma() before the CPU reads, cleanBeforeDma() before the
// DMA does.
namespace memory {

// Configures the MPU and enables the D-cache. Call after Sdram_Initialize().
void mpuConfigure();

// What memory::unpack() wrote, the last kPackedBytes of the SDRAM: flushed from the D-cache, then made read-only, but
// for its start (packedGiven()).
void mpuSealPacked();

void cleanBeforeDma(const void* p, size_t len);   // before the DMA reads what the CPU wrote
// before the CPU reads what the DMA wrote. p and len must be 32-byte aligned (else Error_Handler)
void invalidateAfterDma(void* p, size_t len);

}   // namespace memory

#endif
