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

// i2s_rxBuffer / i2s_txBuffer come from memory/DmaBuffers.h (one MPU-uncached block).

class Dac {
   private:
    /* Codec Register Access Helpers ----------------------------- */

    uint16_t readRegisterFull(uint16_t reg_);
    void writeRegisterFull(uint16_t reg_, uint16_t data_);
    uint16_t readRegisterMask(uint16_t reg_, uint16_t mask_, uint16_t shift_);
    void writeRegisterMask(uint16_t reg_, uint16_t mask, uint16_t shift_, uint16_t input_);
    HAL_StatusTypeDef i2cWaitReady(uint32_t timeout_);

    codec::Settle settle_;   // used with DBOY_CODEC_SETTLE
    uint8_t lineInGain_ = 0;
    void openLineIn();

   public:
    /* Lifecycle ------------------------------------------------- */

    Dac();
    ~Dac();
    void initialize();
    // Set by initialize(): one bit per register it wrote and then read back different (0 = all held; 0xFFFF = no codec answered). Bit 0 LINREG_CTRL,
    // 1 REF_CTRL, 2 LINE_OUT_CTRL, 3 SSS_CTRL, 4 ANA_POWER, 5 DIG_POWER. Bits 0-3 are written only before the I2S clocks start in the stock order, so
    // they show whether the codec drops writes without SYS_MCLK (#73; NEMDIAG.TXT codec_readback).
    uint16_t initReadbackMismatch = 0xFFFF;

    /* Input Routing --------------------------------------------- */

    void enableLineIn();
    void setLineInGain(uint8_t gain);   // 0..15, 1.5 dB each
    void disableLineIn();
#if DBOY_CODEC_SETTLE
    void tick(uint32_t ms);   // every pass of the main loop: the outputs' unmute and the line input's steps, when their time has come
    void finishLineIn();      // waits for what is left: a take must not start on an input that still settles
#endif

    /* Post Processor / Effects ---------------------------------- */

    void loadPEQFilter();
    void enableAudioPostProcessor();
    void disableAudioPostProcessor();

    void enableSurround();
    void disableSurround();
    void setSurround(uint8_t width_);

    void enableBassEnhance();
    void disableBassEnhance();
    void setBassEnhance(uint8_t lrLevel_, uint8_t bassLevel_);

    /* Equalizer ------------------------------------------------- */

    void enable5BandEq();
    void disable5BandEq();
    void set5BandEQ_Freq00(uint8_t level_);
    void set5BandEQ_Freq01(uint8_t level_);
    void set5BandEQ_Freq02(uint8_t level_);
    void set5BandEQ_Freq03(uint8_t level_);
    void set5BandEQ_Freq04(uint8_t level_);

    /* Output Gain / Mute ---------------------------------------- */

    void muteHeadphone();
    void unmuteHeadphone();
    void setHeadphoneVolume(uint8_t volume_);

    void muteLineout();
    void unmuteLineout();
    void setLineoutVolume(uint8_t volume_);

    /* Transport Audio State ------------------------------------- */

    void audioOn();
    void audioOff();

    /* Dynamic Range Control ------------------------------------- */

    void enableAVC();
    void disableAVC();

    /* Test Functions -------------------------------------------- */

    void testOn();
    void testOff();
};

// clang-format on

#endif
