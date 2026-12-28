// test_keypads.cpp's stand-in for the pins, the timer and the clock that board/Input.cpp touches
#pragma once
#include <stdint.h>
struct GPIO_TypeDef {
    uint32_t IDR;
};
inline GPIO_TypeDef port[6];   // A, C, E, F, G: no encoder moves; D
#define GPIOA (&port[0])
#define GPIOC (&port[1])
#define GPIOE (&port[2])
#define GPIOF (&port[3])
#define GPIOG (&port[4])
#define GPIOD (&port[5])
#define MX_X_INT_GPIO_Port GPIOD
#define MX_A_INT_GPIO_Port GPIOA
#define MX_B_INT_GPIO_Port GPIOA
enum : uint32_t {
    ENCO_0A_Pin = 1,
    ENCO_0B_Pin = 2,
    ENCO_1A_Pin = 4,
    ENCO_1B_Pin = 1,
    ENCO_2A_Pin = 8,
    ENCO_2B_Pin = 2,
    ENCO_3A_Pin = 16,
    ENCO_3B_Pin = 4,
    ENCO_4A_Pin = 1,
    ENCO_4B_Pin = 2,
    ENCO_5A_Pin = 4,
    ENCO_5B_Pin = 8,
    ENCO_6A_Pin = 1,
    ENCO_6B_Pin = 1,
    ENCO_7A_Pin = 2,
    ENCO_7B_Pin = 2,
    MX_X_INT_Pin = 1u << 11,
    MX_A_INT_Pin = 1u << 14,   // clear of the encoders' stand-ins
    MX_B_INT_Pin = 1u << 15
};
struct TIM_TypeDef {
    uint32_t CR1, PSC, ARR, EGR, SR, DIER;
};
inline TIM_TypeDef tim7;
#define TIM7 (&tim7)
enum : uint32_t { TIM_EGR_UG = 1, TIM_DIER_UIE = 1, TIM_CR1_CEN = 1 };
inline uint32_t HAL_RCC_GetPCLK1Freq() { return 137500000; }
inline void __DSB() {}
inline void __disable_irq() {}
inline void __enable_irq() {}
inline void HAL_Delay(uint32_t) {}
#define __HAL_RCC_I2C3_FORCE_RESET() ((void)0)
#define __HAL_RCC_I2C3_RELEASE_RESET() ((void)0)
inline uint32_t SystemCoreClock = 520000000;
uint32_t HAL_GetTick();
