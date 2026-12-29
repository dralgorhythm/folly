/* ST's clock driver, for the clocks we set up alone: the crystal and PLL1 for the core, PLL2 for the SDRAM and the card, PLL3 for the codec, a bus for
   each I2C. The driver carries the code of every clock the chip has in the same functions; told here what it is asked, the compiler leaves the rest out,
   4 KB of flash, and the files stay as ST wrote them. Asked for anything else it fails, and Error_Handler() stops the start. */
#include "stm32h7xx_hal.h"
#include "main.h"

#define ST static inline __attribute__((always_inline))
ST HAL_StatusTypeDef st_OscConfig(const RCC_OscInitTypeDef*);
ST HAL_StatusTypeDef st_ClockConfig(const RCC_ClkInitTypeDef*, uint32_t);
ST HAL_StatusTypeDef st_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef*);
ST uint32_t st_GetPeriphCLKFreq(uint64_t);
ST HAL_StatusTypeDef RCCEx_PLL2_Config(const RCC_PLL2InitTypeDef*, uint32_t);
ST HAL_StatusTypeDef RCCEx_PLL3_Config(const RCC_PLL3InitTypeDef*, uint32_t);
#undef __weak
#define __weak

#define HAL_RCC_OscConfig st_OscConfig
#define HAL_RCC_ClockConfig st_ClockConfig
#define HAL_RCCEx_PeriphCLKConfig st_PeriphCLKConfig
#define HAL_RCCEx_GetPeriphCLKFreq st_GetPeriphCLKFreq
#include "../Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc.c"
#include "../Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc_ex.c"
#undef HAL_RCC_OscConfig
#undef HAL_RCC_ClockConfig
#undef HAL_RCCEx_PeriphCLKConfig
#undef HAL_RCCEx_GetPeriphCLKFreq

/* Each hands the driver a copy of its own with the constants written out: of what the caller holds, the compiler can't know that it stays. */
HAL_StatusTypeDef HAL_RCC_OscConfig(const RCC_OscInitTypeDef* o) {
    if (o->OscillatorType != RCC_OSCILLATORTYPE_HSE || o->HSEState != RCC_HSE_ON || o->PLL.PLLState != RCC_PLL_ON) return HAL_ERROR;
    RCC_OscInitTypeDef own = {.OscillatorType = RCC_OSCILLATORTYPE_HSE, .HSEState = RCC_HSE_ON, .PLL = o->PLL};
    own.PLL.PLLState = RCC_PLL_ON;
    return st_OscConfig(&own);
}

HAL_StatusTypeDef HAL_RCC_ClockConfig(const RCC_ClkInitTypeDef* c, uint32_t latency) {
    const uint32_t all = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    if (c->ClockType != all || c->SYSCLKSource != RCC_SYSCLKSOURCE_PLLCLK) return HAL_ERROR;
    RCC_ClkInitTypeDef own = *c;
    own.ClockType = all;
    own.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    return st_ClockConfig(&own, latency);
}

HAL_StatusTypeDef HAL_RCCEx_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef* p) {
    const uint64_t which = p->PeriphClockSelection;
    if (which == (RCC_PERIPHCLK_FMC | RCC_PERIPHCLK_SDMMC) && p->FmcClockSelection == RCC_FMCCLKSOURCE_PLL2 && p->SdmmcClockSelection == RCC_SDMMCCLKSOURCE_PLL2) {
        RCC_PeriphCLKInitTypeDef own = {.PeriphClockSelection = RCC_PERIPHCLK_FMC | RCC_PERIPHCLK_SDMMC, .PLL2 = p->PLL2,
                                        .FmcClockSelection = RCC_FMCCLKSOURCE_PLL2, .SdmmcClockSelection = RCC_SDMMCCLKSOURCE_PLL2};
        return st_PeriphCLKConfig(&own);
    }
    if (which == RCC_PERIPHCLK_SPI3 && p->Spi123ClockSelection == RCC_SPI123CLKSOURCE_PLL3) {
        RCC_PeriphCLKInitTypeDef own = {.PeriphClockSelection = RCC_PERIPHCLK_SPI3, .PLL3 = p->PLL3, .Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL3};
        return st_PeriphCLKConfig(&own);
    }
    if (which == RCC_PERIPHCLK_I2C3 && p->I2c123ClockSelection == RCC_I2C1235CLKSOURCE_D2PCLK1) {
        RCC_PeriphCLKInitTypeDef own = {.PeriphClockSelection = RCC_PERIPHCLK_I2C3, .I2c123ClockSelection = RCC_I2C1235CLKSOURCE_D2PCLK1};
        return st_PeriphCLKConfig(&own);
    }
    if (which == RCC_PERIPHCLK_I2C4 && p->I2c4ClockSelection == RCC_I2C4CLKSOURCE_D3PCLK1) {
        RCC_PeriphCLKInitTypeDef own = {.PeriphClockSelection = RCC_PERIPHCLK_I2C4, .I2c4ClockSelection = RCC_I2C4CLKSOURCE_D3PCLK1};
        return st_PeriphCLKConfig(&own);
    }
    return HAL_ERROR;
}

/* The two that ST's I2S and SD drivers ask for, answered by ST's own code. A 0 would only turn the card off, so any other question stops at once;
   tools/boot_check.py asks each one that a driver we build holds. */
uint32_t HAL_RCCEx_GetPeriphCLKFreq(uint64_t which) {
    if (which == RCC_PERIPHCLK_SPI123) return st_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI123);
    if (which == RCC_PERIPHCLK_SDMMC) return st_GetPeriphCLKFreq(RCC_PERIPHCLK_SDMMC);
    Error_Handler();
    return 0;
}
