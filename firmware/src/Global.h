#ifndef __GLOBAL_H
#define __GLOBAL_H

// Minimal replacement for the stock app's Global.h: only what the platform code and the SGTL5000
// driver need. Audio rate and block size match the stock firmware so the I2S/codec setup is unchanged.

#include <stdint.h>

#include "main.h"

#define APPLICATION_ADDRESS     0x08020000U

#define AUDIO_SAMPLE_RATE       44100.0f
#ifndef I2S_BLOCK_SIZE
#define I2S_BLOCK_SIZE          32                                  // samples per DMA half-buffer (0.7 ms); CMake option DBOY_AUDIO_BLOCK
#endif
#define I2S_CHANNEL_COUNT       2
#define I2S_TOTAL_BUFFER_SIZE   (I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT * 2)  // two half-buffers

const uint8_t kHpBase = 0x15;                                       // headphone volume at start-up

// SDRAM mode-register fields used by Sdram_Initialize (board.cpp).
#define SDRAM_TIMEOUT                               ((uint32_t)0xFFFF)
#define SDRAM_MODEREG_BURST_LENGTH_1                ((uint16_t)0x0000)
#define SDRAM_MODEREG_BURST_LENGTH_2                ((uint16_t)0x0001)
#define SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL         ((uint16_t)0x0000)
#define SDRAM_MODEREG_CAS_LATENCY_2                 ((uint16_t)0x0020)
#define SDRAM_MODEREG_OPERATING_MODE_STANDARD       ((uint16_t)0x0000)
#define SDRAM_MODEREG_WRITEBURST_MODE_SINGLE        ((uint16_t)0x0200)

#define LED0_ON      HAL_GPIO_WritePin(LED0_GPIO_Port, LED0_Pin, GPIO_PIN_SET)
#define LED1_ON      HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_SET)
#define LED2_ON      HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_SET)
#define LED0_OFF     HAL_GPIO_WritePin(LED0_GPIO_Port, LED0_Pin, GPIO_PIN_RESET)
#define LED1_OFF     HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_RESET)
#define LED2_OFF     HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_RESET)
#define LED0_TOGGLE  HAL_GPIO_TogglePin(LED0_GPIO_Port, LED0_Pin)
#define LED1_TOGGLE  HAL_GPIO_TogglePin(LED1_GPIO_Port, LED1_Pin)
#define LED2_TOGGLE  HAL_GPIO_TogglePin(LED2_GPIO_Port, LED2_Pin)

#endif
