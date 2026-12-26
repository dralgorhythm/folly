/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    dma.c
  * @brief   This file provides code for the configuration
  *          of all the requested memory to memory DMA transfers.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "dma.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*----------------------------------------------------------------------------*/
/* Configure DMA                                                              */
/*----------------------------------------------------------------------------*/

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

/**
  * Enable DMA controller clock
  */
void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* FIREFORK (dboy): only the audio uses DMA here. A stream or channel the bootloader left running would go on writing into our RAM, so stop them all
     (the stock app sets up streams 0, 1, 4, 5 and BDMA channels 0, 1 for I2C and MIDI, which we do without DMA). */
  for (uint32_t s = DMA1_Stream0_BASE; s <= DMA1_Stream7_BASE; s += DMA1_Stream1_BASE - DMA1_Stream0_BASE)
    ((DMA_Stream_TypeDef *)s)->CR = 0;
  __HAL_RCC_BDMA_CLK_ENABLE();
  BDMA_Channel0->CCR = 0;
  BDMA_Channel1->CCR = 0;
  __HAL_RCC_BDMA_CLK_DISABLE();

  /* DMA interrupt init */
  /* DMA1_Stream2_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Stream2_IRQn, 0, 1);
  HAL_NVIC_EnableIRQ(DMA1_Stream2_IRQn);
  /* DMA1_Stream3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Stream3_IRQn, 0, 1);
  HAL_NVIC_EnableIRQ(DMA1_Stream3_IRQn);

}

/* USER CODE BEGIN 2 */

/* USER CODE END 2 */

