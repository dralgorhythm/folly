#include "board/Dimmer.h"

#include "board/Card.h"
#include "main.h"

namespace board {

Dimmer dimmer;

static const char* const kFile = "LIGHT.TXT";
// low in the driver's range: what the light puts on the supply is then hardest to hear
constexpr uint32_t kWaveHz = 250, kTicks = 1000;
constexpr uint32_t kRestMs = 800;   // as Ui::kKeepMs

static void pinTo(uint32_t mode, uint32_t alternate) {
    GPIO_InitTypeDef g = {};
    g.Pin = LCD_BL_Pin;
    g.Mode = mode;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Alternate = alternate;
    HAL_GPIO_Init(LCD_BL_GPIO_Port, &g);
}

void Dimmer::backlight(bool on) {
    on_ = on;
    const int permille = now_.permille();
    if (!on || permille >= (int)kTicks) {
        LCD_BL_GPIO_Port->BSRR = on ? LCD_BL_Pin : (uint32_t)LCD_BL_Pin << 16U;
        pinTo(GPIO_MODE_OUTPUT_PP, 0);
        TIM23->CR1 &= ~TIM_CR1_CEN;
        return;
    }
    TIM23->CCR3 = (uint32_t)permille;   // preloaded: a turn of the knob takes at the next wave
    if (TIM23->CR1 & TIM_CR1_CEN) return;
    // APB1's timers run at twice its clock (its prescaler is not 1). System_Initialize clocks the timer.
    TIM23->PSC = HAL_RCC_GetPCLK1Freq() * 2u / (kWaveHz * kTicks) - 1u;
    TIM23->ARR = kTicks - 1u;
    // PWM mode 1
    TIM23->CCMR2 = (TIM23->CCMR2 & ~(TIM_CCMR2_OC3M | TIM_CCMR2_CC3S)) | (6u << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE;
    TIM23->CCER |= TIM_CCER_CC3E;
    TIM23->EGR = TIM_EGR_UG;
    TIM23->CR1 |= TIM_CR1_CEN;
    pinTo(GPIO_MODE_AF_PP, GPIO_AF13_TIM23);
}

void Dimmer::set(const app::Brightness& b) {
    if (b == now_) return;
    now_ = b;
    due_ = true;
    setAt_ = HAL_GetTick();
    if (on_) backlight(true);
}

void Dimmer::load() {
    char t[app::Brightness::kText];
    if (!card.readIfPresent(ownPath(kFile), t, sizeof(t))) return;
    now_.parse(t);
    if (on_) backlight(true);
}

void Dimmer::keep(uint32_t now, bool busy) {
    // signed: a knob turned in this pass is later than `now`
    if (!due_ || busy || (int32_t)(now - setAt_) < (int32_t)kRestMs) return;
    // one try: a card that takes no writes says so at the next save, and the setting holds until the power goes
    due_ = false;
    app::Str<app::Brightness::kText> t;
    now_.print(t);
    card.writeText(ownPath(kFile), t.c_str(), (size_t)t.size());
}

}   // namespace board
