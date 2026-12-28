#include "board/Leds.h"

#include "app/LedRules.h"
#include "board/Dimmer.h"
#include "i2c.h"
#include "main.h"

namespace board {

Leds leds;

using namespace app;

// layer keys, bar L, bar R
static const uint16_t kAddr[3] = {(0x20 | 0x22) << 1, (0x20 | 0x23) << 1, (0x20 | 0x24) << 1};

constexpr uint8_t kDirection = 0x00, kPins = 0x12;   // IODIRA/B (1: an input, so its pull-up lights it), GPIOA/B

static bool put(int d, uint8_t reg, uint8_t* pair, uint32_t timeoutMs) {
    if (!i2cReady(I2cBus::Leds)) return false;
    return HAL_I2C_Mem_Write(&hi2c4, kAddr[d], reg, I2C_MEMADD_SIZE_8BIT, pair, 2, timeoutMs) == HAL_OK;
}

bool Leds::setup(int d) {
    uint8_t out[2] = {0, 0}, pull[2] = {0xFF, 0xFF};
    bool ok = true;
    ok &= put(d, kPins, out, 5);   // first: a chip that was away may still hold an old pattern
    ok &= put(d, kDirection, out, 5);   // outputs
    ok &= put(d, 0x02, out, 5);   // IPOL
    ok &= put(d, 0x0C, pull, 5);   // GPPU
    ok &= put(d, 0x08, out, 5);   // INTCON
    return ok;
}

void Leds::init() {
    ok_ = true;
    for (int d = 0; d < 3; ++d) {
        up_[d] = setup(d);
        lostAt_[d] = HAL_GetTick();
        write(d, 0);
    }
    layer_ = barL_ = barR_ = 0;
}

bool Leds::write(int dev, uint16_t bits) {
    uint8_t b[2] = {(uint8_t)(bits & 0xFF), (uint8_t)(bits >> 8)};
    const uint32_t ms = HAL_GetTick();
    if (!up_[dev] && ms - lostAt_[dev] < kReviveMs) return false;
    const uint8_t reg = dim_ ? kDirection : kPins;
    // On a chip that was lost this write is the probe too, and the outputs then come up showing the right lights.
    bool ok = put(dev, reg, b, 3);
    if (ok && !up_[dev]) {
        ok = setup(dev) && put(dev, reg, b, 3);   // its set-up leaves every light dark
        if (ok) ++recoveryStats.leds;
    }
    up_[dev] = ok;
    if (!ok) lostAt_[dev] = ms;
    return ok;
}

// All dark at the old level, then every light is written again at the new one.
void Leds::dimTo(bool dim) {
    for (int d = 0; d < kLedChips; ++d) write(d, 0);
    dim_ = dim;
    layer_ = barL_ = barR_ = 0xFFFF;   // no pattern has all sixteen
}

bool Leds::update(Ui& ui, float peakL, float peakR) {
    if (!ok_) return true;
    const uint32_t ms = HAL_GetTick();
    if (ms - last_ < 20) return false;
    last_ = ms;
    if (dimmer.now().dimKeys != dim_) dimTo(!dim_);
    const leds::LedView v = leds::ledView(ui, ms);
    const uint16_t bits = leds::laneKeys(v);
    if (bits != layer_ && write(0, bits)) layer_ = bits;
    // Left: the master peak, quick up, slower down. Right: the bar clock.
    const float peak = peakL > peakR ? peakL : peakR;
    level_ = peak > level_ ? peak : level_ * 0.85f;
    const uint16_t l = leds::peakBar(level_), r = leds::rightBar(v);
    if (l != barL_ && write(1, l)) barL_ = l;
    if (r != barR_ && write(2, r)) barR_ = r;
    return true;
}

}   // namespace board
