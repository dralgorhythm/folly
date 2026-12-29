// From the Drumboy Pro stock firmware, Copyright (c) 2026 Randomwaves, MIT licence (firmware/LICENSE.stock-mit), with
// changes since.
#ifndef __DAC_H
#define __DAC_H

#include "Global.h"
#include "SGTL5000.h"
#include "Settle.h"
#include "i2c.h"
#include "i2s.h"
#include "main.h"
#include "memory/DmaBuffers.h"

// clang-format off

/* Memory Allocation In D1 Ram ----------------------------------- */

// i2s_rxBuffer and i2s_txBuffer: memory/DmaBuffers.h, one MPU-uncached block.

class Dac {
   private:
    /* Codec Register Access Helpers ----------------------------- */

    uint16_t readRegisterFull(uint16_t reg_);
    void writeRegisterFull(uint16_t reg_, uint16_t data_);
    void writeRegisterMask(uint16_t reg_, uint16_t mask, uint16_t shift_, uint16_t input_);

    codec::Settle settle_;
    uint8_t lineInGain_ = 0;
    uint8_t phones_ = kHpBase;
    void sendPhones();
    void openLineIn();

   public:
    /* Lifecycle ------------------------------------------------- */

    Dac();
    ~Dac();
    void initialize();
    // Set by initialize(): one bit per register it wrote and then read back different (0 = all held; 0xFFFF = no codec answered). Bit 0 LINREG_CTRL, 1 REF_CTRL, 2 LINE_OUT_CTRL, 3 SSS_CTRL, 4 ANA_POWER, 5 DIG_POWER. Bits 0-3 are written only before the I2S clocks start, so they show whether the codec drops writes without SYS_MCLK. NEMDIAG.TXT codec_readback.
    uint16_t initReadbackMismatch = 0xFFFF;

    void setPhones(int db);   // the headphones alone, from their level at start-up; main loop, call every pass: a level that stands costs nothing

    /* Input Routing --------------------------------------------- */

    void enableLineIn();
    bool lineOpened = false;   // set once it has settled, by tick() or finishLineIn(); whoever acts on it clears it
    void setLineInGain(uint8_t gain);   // 0..15, 1.5 dB each
    void disableLineIn();
    // call every pass of the main loop: the outputs' unmute and the line input's steps, when their time has come
    void tick(uint32_t ms);
    // Read back when the line input last opened, for NEMDIAG.TXT line_in: DIG_POWER, CLK_CTRL, I2S_CTRL, SSS_CTRL, ANA_ADC_CTRL, ANA_CTRL, ANA_POWER
    static constexpr int kLineRegs = 7;
    uint16_t lineRegs[kLineRegs] = {};
    void finishLineIn();      // waits for what is left: a take must not start on an input that still settles
};

// clang-format on

#endif
