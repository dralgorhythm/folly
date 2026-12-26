/* ST's DMA driver, for DMA1's streams alone: the audio's two are all we use. The driver asks which kind of channel it has at every turn, in the audio
   interrupt too, and carries the code for the other kind (BDMA) in the same functions; answering here takes 2.8 KB of flash out and leaves its file as ST wrote it. */
#include "stm32h7xx_hal.h"

#undef IS_DMA_STREAM_INSTANCE
#undef IS_DMA_DMAMUX_ALL_INSTANCE
#undef IS_BDMA_CHANNEL_INSTANCE
#undef IS_BDMA_CHANNEL_DMAMUX_INSTANCE
#define IS_DMA_STREAM_INSTANCE(INSTANCE) 1U
#define IS_DMA_DMAMUX_ALL_INSTANCE(INSTANCE) 1U
#define IS_BDMA_CHANNEL_INSTANCE(INSTANCE) 0U
#define IS_BDMA_CHANNEL_DMAMUX_INSTANCE(INSTANCE) 0U

#include "../Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma.c"
