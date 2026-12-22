#pragma once
#include "stm32h7xx_hal.h"
typedef struct { volatile uint32_t IDR; } GpioStub;
#ifdef __cplusplus
extern "C" {
#endif
extern GpioStub gDetectPort;
#ifdef __cplusplus
}
#endif
#define SDMMC2_DETECT_GPIO_Port (&gDetectPort)
#define SDMMC2_DETECT_Pin 0x2000u
#define crashAlive() ((void)0)   // (board/CrashGuard.h: the board only)
// What a board session (board/Session.cpp) keeps across a restart, and the restart itself: test_card.cpp stands behind it.
typedef struct { volatile uint32_t APB4ENR; } RccStub;
typedef struct { volatile uint32_t CR1; } PwrStub;
typedef struct { volatile uint32_t BKP0R, BKP1R, BKP2R; } RtcStub;
#define RCC_APB4ENR_RTCAPBEN 0x10000u
#define PWR_CR1_DBP 0x100u
#define RCC_RSR_PORRSTF 0x800000u
#define RCC_RSR_BORRSTF 0x200000u
#ifdef __cplusplus
extern "C" {
#endif
extern RccStub gRcc;
extern PwrStub gPwr;
extern RtcStub gRtc;
extern uint32_t SystemCoreClock;
extern volatile uint32_t gPreemptBesideAudio;
void NVIC_SystemReset(void);
#ifdef __cplusplus
}
#endif
#define RCC (&gRcc)
#define PWR (&gPwr)
#define RTC (&gRtc)
