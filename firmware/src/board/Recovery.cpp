#include "board/Recovery.h"

#include <stdio.h>
#include <string.h>

#include "i2c.h"
#include "i2s.h"
#include "main.h"
#include "memory/DmaBuffers.h"
#include "perf/CycleCounter.h"

extern uint32_t SystemCoreClock;

namespace board {

RecoveryStats recoveryStats;

static void waitUs(uint32_t us) {
    const uint32_t t0 = perf::cycles(), n = SystemCoreClock / 1000000u * us;
    while (perf::cycles() - t0 < n) {}
}

// ---- I2C

// A bus's two pins, taken from the peripheral and driven by hand while this object lives. They stay open drain with
// pull-ups (i2c.c).
class BusPins {
   public:
    explicit BusPins(I2cBus bus) : l_(kLines[(int)bus]) {
        scl(true);
        sda(true);
        mode(l_.sclPort, l_.sclPin, 1u);
        mode(l_.sdaPort, l_.sdaPin, 1u);
    }
    ~BusPins() {
        mode(l_.sclPort, l_.sclPin, 2u);
        mode(l_.sdaPort, l_.sdaPin, 2u);
    }
    BusPins(const BusPins&) = delete;
    BusPins& operator=(const BusPins&) = delete;
    void scl(bool high) { l_.sclPort->BSRR = 1u << (l_.sclPin + (high ? 0 : 16)); }
    void sda(bool high) { l_.sdaPort->BSRR = 1u << (l_.sdaPin + (high ? 0 : 16)); }
    bool sclHigh() const { return (l_.sclPort->IDR >> l_.sclPin) & 1u; }
    bool sdaHigh() const { return (l_.sdaPort->IDR >> l_.sdaPin) & 1u; }
    void wait() const { waitUs(5); }

    static bool idle(I2cBus bus) {   // both lines up, and the peripheral agrees
        const Lines& l = kLines[(int)bus];
        return !(l.i2c->Instance->ISR & I2C_ISR_BUSY) && ((l.sclPort->IDR >> l.sclPin) & 1u) &&
            ((l.sdaPort->IDR >> l.sdaPin) & 1u);
    }
    static I2C_HandleTypeDef& handle(I2cBus bus) { return *kLines[(int)bus].i2c; }

   private:
    struct Lines {
        I2C_HandleTypeDef* i2c;
        GPIO_TypeDef *sclPort, *sdaPort;
        uint8_t sclPin, sdaPin;
    };
    static const Lines kLines[kI2cBuses];
    // 1 output, 2 peripheral
    static void mode(GPIO_TypeDef* port, int pin, uint32_t m) {
        port->MODER = (port->MODER & ~(3u << (2 * pin))) | (m << (2 * pin));
    }
    const Lines& l_;
};
const BusPins::Lines BusPins::kLines[kI2cBuses] = {{&hi2c3, GPIOA, GPIOC, 8, 9}, {&hi2c4, GPIOD, GPIOD, 12, 13}};

static bool idleSoon(I2cBus bus) {   // a STOP's rising edge takes a microsecond or two on 10 k pull-ups
    const uint32_t t0 = perf::cycles(), n = SystemCoreClock / 1000000u * 10u;
    do {
        if (BusPins::idle(bus)) return true;
    } while (perf::cycles() - t0 < n);
    return false;
}

bool i2cReady(I2cBus bus) {
    if (idleSoon(bus)) return true;
    static uint32_t triedAt[kI2cBuses] = {};
    static bool tried[kI2cBuses] = {};
    const int b = (int)bus;
    const uint32_t ms = HAL_GetTick();
    if (tried[b] && ms - triedAt[b] < kReviveMs) return false;
    tried[b] = true;
    triedAt[b] = ms;
    // PE off clears the peripheral's state machine and keeps its set-up. No HAL re-init: its failure path is
    // Error_Handler.
    I2C_HandleTypeDef& h = BusPins::handle(bus);
    __HAL_I2C_DISABLE(&h);
    {
        BusPins pins(bus);
        freeBus(pins);
    }
    __HAL_I2C_ENABLE(&h);
    h.State = HAL_I2C_STATE_READY;
    h.Mode = HAL_I2C_MODE_NONE;
    h.ErrorCode = HAL_I2C_ERROR_NONE;
    __HAL_UNLOCK(&h);
    const bool ok = idleSoon(bus);
    ++(ok ? recoveryStats.freed : recoveryStats.stuck)[b];
    return ok;
}

// ---- the audio transfer

bool audioOutputRuns() { return (((DMA_Stream_TypeDef*)hi2s3.hdmatx->Instance)->CR & DMA_SxCR_EN) != 0; }

bool restartAudio() {
    HAL_I2S_DMAStop(&hi2s3);   // an error is expected: the stream that failed is no longer busy
    // Both streams from scratch: after a failed abort the HAL leaves one in a state it will not start from.
    bool ok = true;
    DMA_HandleTypeDef* const streams[] = {hi2s3.hdmatx, hi2s3.hdmarx};
    for (DMA_HandleTypeDef* d : streams) {
        HAL_DMA_DeInit(d);
        ok &= HAL_DMA_Init(d) == HAL_OK;
    }
    SPI3->IFCR = SPI_IFCR_UDRC | SPI_IFCR_OVRC | SPI_IFCR_TIFREC | SPI_IFCR_MODFC;
    memset(i2s_txBuffer, 0, sizeof(i2s_txBuffer));
    __HAL_UNLOCK(&hi2s3);
    ok = ok &&
        HAL_I2SEx_TransmitReceive_DMA(&hi2s3, (uint16_t*)i2s_txBuffer, (uint16_t*)i2s_rxBuffer,
                                      I2S_TOTAL_BUFFER_SIZE) == HAL_OK;
    ++(ok ? recoveryStats.audio : recoveryStats.audioFailed);
    return ok;
}

// ---- the drill

#if DBOY_RECOVERY_DRILL
constexpr int kDrills = 4;
static uint32_t gDrilled[kDrills] = {};   // faults caused: keys bus, LED bus, audio out, audio in
static uint32_t gDrillPassMaxMs = 0;   // the longest main-loop pass in the second after a fault

// The real fault: reads a register that holds zeros from an MCP23017 and walks away mid-byte. The chip holds SDA low
// until it is clocked; true when it does.
static bool abandonRead(I2cBus bus, uint8_t address) {
    BusPins p(bus);
    const auto bit = [&p](bool v) {
        p.sda(v);
        p.wait();
        p.scl(true);
        p.wait();
        p.scl(false);
        p.wait();
    };
    // the ninth: the chip's acknowledge
    const auto byte = [&bit](uint8_t v) {
        for (int i = 7; i >= 0; --i) bit((v >> i) & 1);
        bit(true);
    };
    const auto start = [&p] {
        p.sda(true);
        p.wait();
        p.scl(true);
        p.wait();
        p.sda(false);
        p.wait();
        p.scl(false);
        p.wait();
    };
    constexpr uint8_t kIpol = 0x02;   // both set-ups write zeros there
    start();
    byte((uint8_t)(address << 1));
    byte(kIpol);
    start();
    byte((uint8_t)(address << 1 | 1));
    bit(true);
    bit(true);
    p.scl(true);
    p.wait();
    return !p.sdaHigh();
}

static void stopStream(DMA_HandleTypeDef* d) {   // as the hardware does on a transfer error
    DMA_Stream_TypeDef* s = (DMA_Stream_TypeDef*)d->Instance;
    s->CR &= ~(DMA_IT_TC | DMA_IT_HT | DMA_IT_TE | DMA_IT_DME);
    s->CR &= ~DMA_SxCR_EN;
    d->State = HAL_DMA_STATE_READY;
    if (d->XferErrorCallback) d->XferErrorCallback(d);
}

static bool gArmed = false;
void recoveryDrillArm() { gArmed = true; }

void recoveryDrill(uint32_t ms) {
    if (!gArmed) return;
    constexpr uint32_t kFirstMs = 20000, kEveryMs = 10000, kWatchMs = 1000;
    static uint32_t next = 0, faultAt = 0, lastPass = 0;
    static int turn = 0;
    static bool watching = false;
    if (watching) {
        if (ms - lastPass > gDrillPassMaxMs) gDrillPassMaxMs = ms - lastPass;
        if (ms - faultAt >= kWatchMs) watching = false;
    }
    lastPass = ms;
    if (!next) next = ms + kFirstMs;
    if ((int32_t)(ms - next) < 0) return;
    next = ms + kEveryMs;
    faultAt = ms;
    watching = true;
    bool done = true;
    switch (turn) {
        case 0: done = abandonRead(I2cBus::Keys, 0x20); break;   // the left keypad
        case 1: done = abandonRead(I2cBus::Leds, 0x22); break;   // the lane keys' LEDs
        case 2: stopStream(hi2s3.hdmatx); break;
        case 3: stopStream(hi2s3.hdmarx); break;
    }
    if (done) ++gDrilled[turn];
    turn = (turn + 1) % kDrills;
}
#endif

int recoveryReport(char* t, size_t cap) {
    const RecoveryStats& r = recoveryStats;
    int n = snprintf(
        t, cap,
        "recovery i2c=%d i2s=%d keys_bus_freed=%lu keys_bus_stuck=%lu led_bus_freed=%lu led_bus_stuck=%lu pads=%lu leds=%lu codec=%lu audio=%lu audio_failed=%lu\r\n",
        1, 1, (unsigned long)r.freed[0], (unsigned long)r.stuck[0], (unsigned long)r.freed[1],
        (unsigned long)r.stuck[1], (unsigned long)r.pads, (unsigned long)r.leds, (unsigned long)r.codec,
        (unsigned long)r.audio, (unsigned long)r.audioFailed);
#if DBOY_RECOVERY_DRILL
    if (n > 0 && n < (int)cap)
        n += snprintf(t + n, cap - n, "drill keys_bus=%lu led_bus=%lu audio_out=%lu audio_in=%lu pass_ms_max=%lu\r\n",
                      (unsigned long)gDrilled[0], (unsigned long)gDrilled[1], (unsigned long)gDrilled[2],
                      (unsigned long)gDrilled[3], (unsigned long)gDrillPassMaxMs);
#endif
    return n < 0 ? 0 : n < (int)cap ? n : (int)cap - 1;
}

}   // namespace board
