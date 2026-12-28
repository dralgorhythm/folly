#include "board/CrashGuard.h"

#include "main.h"
#include "memory/DmaBuffers.h"

namespace board {

uint32_t resetFlags() {
    static uint32_t flags = 0;
    static bool read = false;
    if (!read) {
        read = true;
        flags = RCC->RSR;
        RCC->RSR |= RCC_RSR_RMVF;
    }
    return flags;
}

}   // namespace board

// The audio transfer goes round by itself: left alone, a stopped board repeats its last 1.45 ms as a buzz until the
// power goes. It runs on over zeros, so the codec keeps its clocks and doesn't click. Interrupts are off, so nobody
// fills it again.
extern "C" void crashSilence(void) {
    __disable_irq();
    for (volatile uint32_t& s : dmaBuffers.tx) s = 0;   // uncached (memory::mpuConfigure)
    __DSB();
}

extern "C" {
extern uint32_t _estack;   // from the linker script
volatile uint32_t gCrashAliveMs = 0;   // the last sign of progress, by crashAlive()
void crashAlive(void) { gCrashAliveMs = HAL_GetTick(); }
}

namespace board {
namespace {

volatile bool gGuarding = false;

static_assert(CrashLog::kRegs <= 8, "BKP8R to BKP15R");   // the drill has BKP16R
// BKP0R to BKP2R are the board session's (Session.cpp).
CrashLog crashLog() { return CrashLog(&RTC->BKP8R); }

void openRegisters() {
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;
    PWR->CR1 |= PWR_CR1_DBP;
    while (!(PWR->CR1 & PWR_CR1_DBP)) {}
}

constexpr uint32_t kDogReload = 0xAAAAu, kDogAccess = 0x5555u, kDogStart = 0xCCCCu;
constexpr uint32_t kDogDivider = 64, kDogPrescaler = 4;   // PR = 4: the 32 kHz clock over 64

void startDog() {
    DBGMCU->APB4FZ1 |= DBGMCU_APB4FZ1_DBG_IWDG1;   // a probe that halts the core halts it too
    IWDG1->KR = kDogStart;
    IWDG1->KR = kDogAccess;
    IWDG1->PR = kDogPrescaler;
    IWDG1->RLR = kDogMs * (LSI_VALUE / 1000u) / kDogDivider;
    while (IWDG1->SR) {   // a few cycles of the 32 kHz clock
    }
    IWDG1->KR = kDogReload;
}

[[noreturn]] void crashed(CrashRecord c) {
    crashSilence();
    openRegisters();
    CrashLog log = crashLog();
    c.upMs = HAL_GetTick();
    log.write(c);
    if (log.streak() + 1u >= kGiveUp) {
        while (true) IWDG1->KR = kDogReload;
    }
    NVIC_SystemReset();
    while (true) {}
}

// The frame an exception leaves: r0-r3, r12, lr, pc, xpsr.
constexpr int kFrameLr = 5, kFramePc = 6, kFrameWords = 8;
bool readable(const uint32_t* f) {   // a stack overflow faults with its frame outside any memory
    const uintptr_t at = (uintptr_t)f, top = (uintptr_t)&_estack;
    constexpr uintptr_t kStackReach = 0x10000;
    return (at & 3u) == 0 && at <= top - kFrameWords * sizeof(uint32_t) && at > top - kStackReach;
}

}   // namespace

CrashRecord crashBegin() {
    openRegisters();
    const uint32_t why = resetFlags();
    const CrashRecord c = crashLog().take((why & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) != 0,
                                          (why & RCC_RSR_SFTRSTF) != 0 && !(why & RCC_RSR_IWDG1RSTF));
    crashAlive();
    startDog();
    gGuarding = true;
    return c;
}

#if DBOY_CRASH_DRILL
static bool gDrill = false;
constexpr uint32_t kDrillWays = 5;

void crashDrillArm(bool fresh) {
    const uint32_t step = fresh ? 0u : RTC->BKP16R;
    // all done: a crash from here on is a real one, and ends the run
    RTC->BKP16R = step >= kDrillWays ? kDrillWays + 1u : step;
    gDrill = true;
}
bool crashDrilling() { return RTC->BKP16R > 0 && RTC->BKP16R <= kDrillWays; }   // 0 after a power-off

static void drill(uint32_t now) {
    constexpr uint32_t kDrillAfterMs = 12000;
    static Since armed;
    if (!gDrill) return;
    if (armed(now) < kDrillAfterMs) return;
    const uint32_t step = RTC->BKP16R;
    if (step >= kDrillWays) return;
    RTC->BKP16R = step + 1u;
    switch (step) {
        case 0: *(volatile uint32_t*)0xFFFFFFF0u = 0; break;   // nothing there: a fault
        case 1: Error_Handler(); break;
        case 2:
            while (true) { __NOP(); }   // the main loop stuck, the sound still running
        case 3:
            __disable_irq();
            while (true) { __NOP(); }   // everything stopped
        default:
            __set_MSP(0x1FFFFF00u);
            __asm volatile("push {r0-r7}");
            break;   // a stack run out of its memory
    }
}
#else
constexpr bool gDrill = false;
void crashDrillArm(bool) {}
bool crashDrilling() { return false; }
#endif

void crashService() {
    const uint32_t now = HAL_GetTick();
    crashAlive();
    static Since up;
    static bool calm = false;
    if (up(now) >= (gDrill ? kDrillCalmMs : kCalmMs) && !calm) {
        calm = true;
        crashLog().calm();
    }
#if DBOY_CRASH_DRILL
    drill(now);
#endif
}

}   // namespace board

extern "C" {

// From Error_Handler (board.cpp): who called it.
void crashHalt(uint32_t caller) {
    board::CrashRecord c;
    c.kind = board::Crash::Halt;
    c.pc = caller;
    board::crashed(c);
}

// The 1 ms tick, with the frame of what it interrupted: the main loop, as the tick has the lowest priority.
__attribute__((used)) void crashTick(const uint32_t* frame) {
    HAL_IncTick();
    if (!board::gGuarding) return;
    if (HAL_GetTick() - gCrashAliveMs < board::kStuckMs) {
        IWDG1->KR = board::kDogReload;
        return;
    }
    board::CrashRecord c;
    c.kind = board::Crash::Stuck;
    c.pc = frame[board::kFramePc];
    c.lr = frame[board::kFrameLr];
    board::crashed(c);
}

__attribute__((used)) void crashFault(const uint32_t* frame) {
    board::CrashRecord c;
    c.kind = board::Crash::Fault;
    if (board::readable(frame)) {
        c.pc = frame[board::kFramePc];
        c.lr = frame[board::kFrameLr];
    }
    c.status = SCB->CFSR ? SCB->CFSR : SCB->HFSR;
    c.address = (SCB->CFSR & SCB_CFSR_BFARVALID_Msk) ? SCB->BFAR
        : (SCB->CFSR & SCB_CFSR_MMARVALID_Msk)       ? SCB->MMFAR
                                                     : 0;
    board::crashed(c);
}

__attribute__((naked)) void SysTick_Handler(void) { __asm volatile("mrs r0, msp\n b crashTick\n"); }

}   // extern "C"

extern "C" {

// A fault takes the whole stack for itself: the one it came on may be what ran out.
__attribute__((naked)) void HardFault_Handler(void) {
    __asm volatile("mrs r0, msp\n ldr r1, =_estack\n msr msp, r1\n isb\n b crashFault\n .ltorg\n");
}
void MemManage_Handler(void) __attribute__((alias("HardFault_Handler"), nothrow));
void BusFault_Handler(void) __attribute__((alias("HardFault_Handler"), nothrow));
void UsageFault_Handler(void) __attribute__((alias("HardFault_Handler"), nothrow));

}   // extern "C"
