#include "board/Leds.h"

#include "app/LedRules.h"
#include "board/Dimmer.h"
#include "i2c.h"
#include "main.h"

namespace board {

Leds leds;

using namespace app;

static const uint16_t kAddr[3] = {(0x20 | 0x22) << 1, (0x20 | 0x23) << 1, (0x20 | 0x24) << 1};   // layer keys, bar L, bar R

constexpr uint8_t kDirection = 0x00, kPins = 0x12;   // IODIRA/B (1: an input, so its pull-up lights it), GPIOA/B

static bool put(int d, uint8_t reg, uint8_t* pair, uint32_t timeoutMs) {
#if DBOY_I2C_RECOVERY
    if (!i2cReady(I2cBus::Leds)) return false;
#endif
    return HAL_I2C_Mem_Write(&hi2c4, kAddr[d], reg, I2C_MEMADD_SIZE_8BIT, pair, 2, timeoutMs) == HAL_OK;
}

bool Leds::setup(int d) {
    uint8_t out[2] = {0, 0}, pull[2] = {0xFF, 0xFF};
    bool ok = true;
    ok &= put(d, kDirection, out, 5);   // outputs
    ok &= put(d, 0x02, out, 5);    // IPOL
    ok &= put(d, 0x0C, pull, 5);   // GPPU
    ok &= put(d, 0x08, out, 5);    // INTCON
    return ok;
}

void Leds::init() {
    ok_ = true;
    for (int d = 0; d < 3; ++d) {
#if DBOY_I2C_RECOVERY
        up_[d] = setup(d);
        lostAt_[d] = HAL_GetTick();
#else
        ok_ &= setup(d);
#endif
        write(d, 0);
    }
    layer_ = barL_ = barR_ = 0;
}

bool Leds::write(int dev, uint16_t bits) {
    uint8_t b[2] = {(uint8_t)(bits & 0xFF), (uint8_t)(bits >> 8)};
#if DBOY_I2C_RECOVERY
    const uint32_t ms = HAL_GetTick();
    if (!up_[dev] && ms - lostAt_[dev] < kReviveMs) return false;
    const uint8_t reg = dim_ ? kDirection : kPins;
    // On a chip that was lost it is the probe too, and the outputs then come up showing the right lights
    bool ok = put(dev, reg, b, 3);
    if (ok && !up_[dev]) {
        ok = setup(dev) && (!dim_ || put(dev, reg, b, 3));   // (its set-up makes every pin an output)
        if (ok) ++recoveryStats.leds;
    }
    up_[dev] = ok;
    if (!ok) lostAt_[dev] = ms;
    return ok;
#else
    if (put(dev, dim_ ? kDirection : kPins, b, 3)) { failures_ = 0; return true; }
    if (++failures_ >= 3) {   // a stuck bus: reset the peripheral, as the stock firmware does for its keypads
        __HAL_RCC_I2C4_FORCE_RESET();
        HAL_Delay(1);
        __HAL_RCC_I2C4_RELEASE_RESET();
        HAL_I2C_DeInit(&hi2c4);
        MX_I2C4_Init();
        failures_ = 0;
    }
    return false;
#endif
}

#if DBOY_DIM
// All dark at the old level, then every light is written again at the new one.
void Leds::dimTo(bool dim) {
    for (int d = 0; d < kLedChips; ++d) write(d, 0);
    dim_ = dim;
    layer_ = barL_ = barR_ = 0xFFFF;   // (no pattern has all sixteen)
}
#endif

bool Leds::update(Ui& ui, float peakL, float peakR) {
    if (!ok_) return true;
    const uint32_t ms = HAL_GetTick();
    if (ms - last_ < 20) return false;
    last_ = ms;
#if DBOY_DIM
    if (dimmer.now().dimKeys != dim_) dimTo(!dim_);
#endif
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
