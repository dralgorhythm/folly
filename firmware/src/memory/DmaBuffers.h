#ifndef __DMA_BUFFERS_H
#define __DMA_BUFFERS_H

#include <stdint.h>

#include "Global.h"

// The I2S DMA buffers, in ONE block aligned to its size, as one MPU region needs (a power-of-two size, aligned to it):
// memory::mpuConfigure() maps it non-cacheable. In cacheable memory the CPU would read stale audio and the DMA stale
// output, so this block of AXI SRAM must stay uncached. 2 buffers x I2S_TOTAL_BUFFER_SIZE words x 4 B: 1 KB at a
// 32-frame block, 2 KB at 64, 4 KB at 128.
constexpr unsigned kDmaBufferBytes = 2u * I2S_TOTAL_BUFFER_SIZE * 4u;
struct alignas(kDmaBufferBytes) DmaBuffers {
    uint32_t rx[I2S_TOTAL_BUFFER_SIZE];
    uint32_t tx[I2S_TOTAL_BUFFER_SIZE];
};
static_assert(
    sizeof(DmaBuffers) == kDmaBufferBytes && (kDmaBufferBytes & (kDmaBufferBytes - 1)) == 0,
    "DmaBuffers must be exactly one MPU region: a power-of-two size, aligned to its size (memory::mpuConfigure sizes the region from it)");

extern DmaBuffers dmaBuffers;

#define i2s_rxBuffer (dmaBuffers.rx)
#define i2s_txBuffer (dmaBuffers.tx)

#endif
