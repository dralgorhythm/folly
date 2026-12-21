#include "board/Leds.h"

#include "app/LedRules.h"
#include "i2c.h"
#include "main.h"

namespace board {

Leds leds;

using namespace app;

static const uint16_t kAddr[3] = {(0x20 | 0x22) << 1, (0x20 | 0x23) << 1, (0x20 | 0x24) << 1};   // layer keys, bar L, bar R

void Leds::init() {
    uint8_t out[2] = {0, 0}, pull[2] = {0xFF, 0xFF};
    ok_ = true;
    for (int d = 0; d < 3; ++d) {
        ok_ &= HAL_I2C_Mem_Write(&hi2c4, kAddr[d], 0x00, I2C_MEMADD_SIZE_8BIT, out, 2, 5) == HAL_OK;    // IODIR: outputs
        ok_ &= HAL_I2C_Mem_Write(&hi2c4, kAddr[d], 0x02, I2C_MEMADD_SIZE_8BIT, out, 2, 5) == HAL_OK;    // IPOL
        ok_ &= HAL_I2C_Mem_Write(&hi2c4, kAddr[d], 0x0C, I2C_MEMADD_SIZE_8BIT, pull, 2, 5) == HAL_OK;   // GPPU
        ok_ &= HAL_I2C_Mem_Write(&hi2c4, kAddr[d], 0x08, I2C_MEMADD_SIZE_8BIT, out, 2, 5) == HAL_OK;    // INTCON
        write(d, 0);
    }
    layer_ = barL_ = barR_ = 0;
}

bool Leds::write(int dev, uint16_t bits) {
    uint8_t b[2] = {(uint8_t)(bits & 0xFF), (uint8_t)(bits >> 8)};
    if (HAL_I2C_Mem_Write(&hi2c4, kAddr[dev], 0x12, I2C_MEMADD_SIZE_8BIT, b, 2, 3) == HAL_OK) { failures_ = 0; return true; }   // GPIOA, GPIOB
    if (++failures_ >= 3) {   // a stuck bus: reset the peripheral, as the stock firmware does for its keypads
        __HAL_RCC_I2C4_FORCE_RESET();
        HAL_Delay(1);
        __HAL_RCC_I2C4_RELEASE_RESET();
        HAL_I2C_DeInit(&hi2c4);
        MX_I2C4_Init();
        failures_ = 0;
    }
    return false;
}

bool Leds::update(Ui& ui, float peakL, float peakR) {
    if (!ok_) return true;
    const uint32_t ms = HAL_GetTick();
    if (ms - last_ < 20) return false;
    last_ = ms;
    const leds::LedView v = leds::ledView(ui, ms);
    const uint16_t bits = leds::laneKeys(v);
    if (bits != layer_ && write(0, bits)) layer_ = bits;
    // left: the master peak, quick up, slower down; right: the bar clock (app/LedRules.h)
    const float peak = peakL > peakR ? peakL : peakR;
    level_ = peak > level_ ? peak : level_ * 0.85f;
    const uint16_t l = leds::peakBar(level_), r = leds::clockBar(v.shownStep, v.energy, ms);
    if (l != barL_ && write(1, l)) barL_ = l;
    if (r != barR_ && write(2, r)) barR_ = r;
    return true;
}

}  // namespace board
