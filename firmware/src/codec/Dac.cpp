// From the Drumboy Pro stock firmware, Copyright (c) 2026 Randomwaves, MIT licence (firmware/LICENSE.stock-mit), with changes since.
#include "Dac.h"

#include "board/Recovery.h"

// Line-in ADC analog gain, in 1.5 dB steps: 0x0 = 0 dB, 0x3 = +4.5 dB, 0xF = +22.5 dB.
#define LINE_IN_ADC_GAIN 0x00

// ADC_VOL_M6DB (bit 8) shifts the whole gain range down 6 dB, so 0x0 becomes -6 dB.
// Needed because consumer sources pin this input at full scale even at unity gain.
#define LINE_IN_ADC_M6DB 0

Dac::Dac() {}
Dac::~Dac() {}

////////////////////////////////////////////////////////////////////////////////
/* Private Functions ---------------------------------------------------------*/
////////////////////////////////////////////////////////////////////////////////

#if DBOY_I2C_RECOVERY
// Register access that ends: every transfer has a timeout, a stuck bus is freed first (board/Recovery.h), and a register that could not be read is
// not written back from garbage. gFailed: initialize() asks for the whole set-up again when any part of it was lost.
static constexpr uint32_t kI2cMs = 5;   // 4 bytes take 0.1 ms
static bool gFailed = false;

static bool codecSend(uint8_t* b, uint16_t n) {
    const bool ok = board::i2cReady(board::I2cBus::Keys) && HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, b, n, kI2cMs) == HAL_OK;
    if (!ok) gFailed = true;
    return ok;
}

static bool codecRead(uint16_t reg, uint16_t& value) {
    uint8_t at[2] = {(uint8_t)(reg >> 8), (uint8_t)reg}, b[2];   // count-ok: a 16-bit address, a 16-bit value
    if (!codecSend(at, 2)) return false;
    if (!board::i2cReady(board::I2cBus::Keys) || HAL_I2C_Master_Receive(&hi2c3, SGTL5000_I2C_ADDRESS, b, 2, kI2cMs) != HAL_OK) {
        gFailed = true;
        return false;
    }
    value = (uint16_t)((b[0] << 8) | b[1]);
    return true;
}

uint16_t Dac::readRegisterFull(uint16_t reg) {
    uint16_t v = 0;
    codecRead(reg, v);
    return v;
}

void Dac::writeRegisterFull(uint16_t reg, uint16_t data) {
    uint8_t b[4] = {(uint8_t)(reg >> 8), (uint8_t)reg, (uint8_t)(data >> 8), (uint8_t)data};   // count-ok: address and value
    codecSend(b, 4);
}

void Dac::writeRegisterMask(uint16_t reg, uint16_t mask, uint16_t shift, uint16_t input) {
    uint16_t v;
    if (codecRead(reg, v)) writeRegisterFull(reg, (uint16_t)((v & ~mask) + (input << shift)));
}
#else
uint16_t Dac::readRegisterFull(uint16_t reg) {
    /// @brief Reads a full 16-bit SGTL5000 register over I2C.

    // 1. REGISTER ADDRESS PREP
    // Build transmit frame with target register address.
    uint8_t txData[2];
    uint8_t rxData[2];
    txData[0] = (reg >> 8) & 0xFF;
    txData[1] = reg & 0xFF;

    // 2. I2C TRANSFER
    // Send register address, then read back two data bytes.
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, txData, 2, HAL_MAX_DELAY);
    }
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Receive(&hi2c3, SGTL5000_I2C_ADDRESS, rxData, 2, HAL_MAX_DELAY);
    }

    // 3. DATA ASSEMBLY
    // Merge MSB/LSB to a single 16-bit value.
    return (rxData[0] << 8) | rxData[1];
}

void Dac::writeRegisterFull(uint16_t reg, uint16_t data) {
    /// @brief Writes a full 16-bit value to an SGTL5000 register.

    // 1. REGISTER FRAME PREP
    // Build register address + payload write frame.
    uint8_t txData[4];
    txData[0] = (reg >> 8) & 0xFF;
    txData[1] = reg & 0xFF;
    txData[2] = (data >> 8) & 0xFF;
    txData[3] = data & 0xFF;

    // 2. I2C WRITE
    // Transmit full write frame when bus is ready.
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, txData, 4, HAL_MAX_DELAY);
    }
}

void Dac::writeRegisterMask(uint16_t reg, uint16_t mask, uint16_t shift, uint16_t input) {
    /// @brief Updates a masked bitfield in a register using read-modify-write.

    // 1. CURRENT VALUE READ
    // Read current register value before patching target field.
    uint8_t txData[4];
    uint8_t rxData[2];
    txData[0] = (reg >> 8) & 0xFF;
    txData[1] = reg & 0xFF;
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, txData, 2, HAL_MAX_DELAY);
    }
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Receive(&hi2c3, SGTL5000_I2C_ADDRESS, rxData, 2, HAL_MAX_DELAY);
    }

    // 2. FIELD PATCH
    // Clear target mask and write updated input bits.
    uint16_t data = (rxData[0] << 8) | rxData[1];
    data = (data & (~mask)) + (input << shift);
    txData[2] = (data >> 8) & 0xFF;
    txData[3] = data & 0xFF;

    // 3. MODIFIED VALUE WRITE
    // Send patched register value back to codec.
    if (i2cWaitReady(100) == HAL_OK) {
        HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, txData, 4, HAL_MAX_DELAY);
    }
}

#endif

HAL_StatusTypeDef Dac::i2cWaitReady(uint32_t timeout) {
    /// @brief Waits until the I2C peripheral is ready or timeout expires.

    // 1. BUS READY WAIT LOOP
    // Poll bus state/mode until idle or timeout.
    uint32_t t0 = HAL_GetTick();
    while ((HAL_I2C_GetState(&hi2c3) != HAL_I2C_STATE_READY) || (HAL_I2C_GetMode(&hi2c3) != HAL_I2C_MODE_NONE)) {
        if ((HAL_GetTick() - t0) > timeout) return HAL_TIMEOUT;
        __WFE();
    }
    return HAL_OK;
}

////////////////////////////////////////////////////////////////////////////////
/* Public Functions ----------------------------------------------------------*/
////////////////////////////////////////////////////////////////////////////////

void Dac::initialize() {
    /// @brief Initializes SGTL5000 codec, routing, and startup gain staging.

    // 1. DEVICE PRESENCE CHECK
    // Verify codec responds on I2C before configuration.
#if DBOY_I2C_RECOVERY
    initReadbackMismatch = 0xFFFF;   // until all of it is through: main.cpp calls again
    gFailed = false;
    if (!board::i2cReady(board::I2cBus::Keys)) return;
#endif
    if (HAL_I2C_IsDeviceReady(&hi2c3, SGTL5000_I2C_ADDRESS, 1, 10) != HAL_OK) {
        return;
    }

    // 2. PRE-POWER POP REDUCTION
    // Force headphone level to minimum before analog power-up.
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_LEFT_MASK, ANA_HP_CTRL_HP_VOL_LEFT_SHIFT, 0x7F);
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_RIGHT_MASK, ANA_HP_CTRL_HP_VOL_RIGHT_SHIFT, 0x7F);

    // 3. REFERENCE STABILIZATION POWER-UP
    // Bring up internal reference and protection blocks.
    writeRegisterFull(ANA_POWER_REG, 0x4060);      // Power up VAG and Internal Regulators
    writeRegisterFull(LINREG_CTRL_REG, 0x006C);    // charge pump from VDDIO, set by hand as the datasheet asks when VDDA = VDDIO > 3.1 V; D_PROGRAMMING (1.0 V) is moot: VDDD is an external 1.8 V
    writeRegisterFull(REF_CTRL_REG, 0x01F2);       // VAG = 1.575 V (half of 3.15), normal ramp, bias +12.5%
    writeRegisterFull(LINE_OUT_CTRL_REG, 0x0F22);  // line-out VAG 1.65 V, output current 0.54 mA
    writeRegisterFull(SHORT_CTRL_REG, 0x0000);     // MODE_LR = MODE_CM = 0: the headphone short detectors are OFF (NXP enables them; unchanged here)

    // 4. ANALOG CONTROL CONFIGURATION
    // Register 0x0024 (CHIP_ANA_CTRL): Value 0x0035
    // Bit 8 (MUTE_LO): 0 (Unmute Line-Out)
    // Bit 6 (SELECT_HP): 0 (Route DAC output to Headphones)
    // Bit 5 (EN_ZCD_HP): 1 (Enable Zero-Cross Detector for pop-free volume adjustment)
    // Bit 4 (MUTE_HP): 1 (Keep HP output muted during setup)
    // Bit 2 (SELECT_ADC): 1 (Select Line-In for ADC input to isolate Microphone path)
    // Bit 0 (MUTE_ADC): 1 (Mute ADC unit to eliminate idle input noise)
#if DBOY_CODEC_SETTLE
    writeRegisterFull(ANA_CTRL_REG, 0x0135);   // line-out muted too, until tick() opens both
#else
    writeRegisterFull(ANA_CTRL_REG, 0x0035);
#endif

    // 5. DIGITAL ROUTING CONFIGURATION
    // Register 0x000A (CHIP_SSS_CTRL): Value 0x0010
    // Bits 5:4 (DAC_SELECT): 0x01 (Route I2S_IN directly to DAC, bypassing Digital Audio Processor)
    // Bits 1:0 (I2S_SELECT): 0x00 (ADC input to I2S_OUT - recording path is kept clean)
    writeRegisterFull(SSS_CTRL_REG, 0x0010);

    // Disable DAP core to keep startup signal path clean.
    writeRegisterMask(DAP_CONTROL_REG, DAP_CONTROL_DAP_EN_MASK, DAP_CONTROL_DAP_EN_SHIFT, 0x00);
    writeRegisterMask(REF_CTRL_REG, REF_CTRL_SMALL_POP_MASK, REF_CTRL_SMALL_POP_SHIFT, 0x01);

    // 6. I2S HARDWARE START
    // Start full-duplex I2S clocks before final analog stage enable.
    // (They are also the codec's own clock. Its datasheet wants that before any I2C, yet on the board the four checked above read back as written: codec_readback=0x0000 on every run, K7.)
    __HAL_UNLOCK(&hi2s3);
    HAL_I2SEx_TransmitReceive_DMA(&hi2s3, (uint16_t*)i2s_txBuffer, (uint16_t*)i2s_rxBuffer, I2S_TOTAL_BUFFER_SIZE);

    // 7. ANALOG POWER OPTIMIZATION
    // Register 0x0030 (CHIP_ANA_POWER): Value 0x40BD
    // Bit 14 (DAC_MONO): 1 (Stereo Mode)
    // Bit 7 (VAG_POWERUP): 1 (Power up VAG reference buffer)
    // Bit 5 (REFTOP_POWERUP): 1 (Power up reference bias currents)
    // Bit 4 (HP_POWERUP): 1 (Power up Headphone Amplifier)
    // Bit 3 (DAC_POWERUP): 1 (Power up DAC unit)
    // Bit 2 (CAPLESS_HP_POWERUP): 1 (Enable Capless mode for direct-coupled output)
    // Bit 1 (ADC_POWERUP): 0 (ADC OFF - Eliminates high-frequency analog hiss)
    // Bit 0 (LINEOUT_POWERUP): 1 (Line-Out Amplifier ON)
    writeRegisterFull(ANA_POWER_REG, 0x40BD);

    // 8. DIGITAL POWER CONFIGURATION
    // Register 0x0002 (CHIP_DIG_POWER): Value 0x0021
    // Bit 5 (DAC_EN): 1 (Enable Digital DAC logic)
    // Bit 4 (DAP_EN): 0 (DAP unit OFF for maximum digital silence)
    // Bit 1 (I2S_OUT_EN): 0 (Recording path digital logic OFF)
    // Bit 0 (I2S_IN_EN): 1 (Playback path digital logic ON)
    writeRegisterFull(DIG_POWER_REG, 0x0021);

    // 9. CLOCK AND DATA FORMAT CONFIGURATION
    // Apply I2S clock and data width settings for STM32H7 path.
    writeRegisterMask(CLK_CTRL_REG, CLK_CTRL_SYS_FS_MASK, CLK_CTRL_SYS_FS_SHIFT, 0x01);  // 44.1 kHz
    writeRegisterMask(I2S_CTRL_REG, I2S_CTRL_DLEN_MASK, I2S_CTRL_DLEN_SHIFT, 0x00);      // 32-bit Word Length (Matches STM32 DMA)
    writeRegisterMask(I2S_CTRL_REG, I2S_CTRL_SCLK_INV_MASK, I2S_CTRL_SCLK_INV_SHIFT, 0x00);

    // 10. FINAL UNMUTE AND GAIN STAGING
    // Set DAC and analog output gain to startup operating levels.
    writeRegisterMask(ADCDAC_CTRL_REG, ADCDAC_CTRL_DAC_MUTE_LEFT_MASK, ADCDAC_CTRL_DAC_MUTE_LEFT_SHIFT, 0x00);
    writeRegisterMask(ADCDAC_CTRL_REG, ADCDAC_CTRL_DAC_MUTE_RIGHT_MASK, ADCDAC_CTRL_DAC_MUTE_RIGHT_SHIFT, 0x00);
    writeRegisterMask(DAC_VOL_REG, DAC_VOL_LEFT_MASK, DAC_VOL_LEFT_SHIFT, 0x3C);
    writeRegisterMask(DAC_VOL_REG, DAC_VOL_RIGHT_MASK, DAC_VOL_RIGHT_SHIFT, 0x3C);

    // Apply base headphone level and unmute HP path.
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_LEFT_MASK, ANA_HP_CTRL_HP_VOL_LEFT_SHIFT, kHpBase);
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_RIGHT_MASK, ANA_HP_CTRL_HP_VOL_RIGHT_SHIFT, kHpBase);
#if DBOY_CODEC_SETTLE
    settle_.poweredOn(HAL_GetTick());
#else
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_HP_MASK, ANA_CTRL_MUTE_HP_SHIFT, 0x00);
#endif

    // Apply line-out startup level.
    writeRegisterMask(LINE_OUT_VOL_REG, LINE_OUT_VOL_LO_VOL_LEFT_MASK, LINE_OUT_VOL_LO_VOL_LEFT_SHIFT, 0x19);
    writeRegisterMask(LINE_OUT_VOL_REG, LINE_OUT_VOL_LO_VOL_RIGHT_MASK, LINE_OUT_VOL_LO_VOL_RIGHT_SHIFT, 0x19);

    // 11. READBACK (diagnostic, #73): which of the writes above held.
    struct Expect { uint16_t reg, value; };
    const Expect kExpect[] = {{LINREG_CTRL_REG, 0x006C}, {REF_CTRL_REG, (uint16_t)(0x01F2 | (1u << REF_CTRL_SMALL_POP_SHIFT))}, {LINE_OUT_CTRL_REG, 0x0F22},
                              {SSS_CTRL_REG, 0x0010}, {ANA_POWER_REG, 0x40BD}, {DIG_POWER_REG, 0x0021}};
    uint16_t bad = 0;
    for (unsigned k = 0; k < sizeof(kExpect) / sizeof(kExpect[0]); ++k)
        if (readRegisterFull(kExpect[k].reg) != kExpect[k].value) bad |= (uint16_t)(1u << k);
#if DBOY_I2C_RECOVERY
    if (gFailed) return;
#endif
    initReadbackMismatch = bad;
}

void Dac::setLineInGain(uint8_t g) {
    g &= 0x0F;
    lineInGain_ = g;
    writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8) | (g << 4) | g);
}

void Dac::enableLineIn() {
    /*
    // 1. ANALOG POWER-UP (REFTOP and VAG ONLY)
    // First, only power up the reference voltages to let VAG stabilize.
    // Bit 5: REFTOP, Bit 0: VAG
    writeRegisterFull(ANA_POWER_REG, 0x40BD);
    HAL_Delay(400); // Wait for VAG to charge (Critical for 0.1uF)
    */
    // 2. ADC ANALOG POWER-UP
    // Now enable the actual ADC analog block.
    // Bit 1: ADC_POWERUP, Bit 6: ADC_MONO (1 = stereo, 0 = left channel only)
    // The very first power-up after reset also has to charge the line-in coupling caps
    // through the input bias network, which takes far longer than a later re-enable where
    // the references are already up. Give that case a much longer settle.
    writeRegisterFull(ANA_POWER_REG, 0x40FF);
#if DBOY_CODEC_SETTLE
    settle_.lineInOn(HAL_GetTick());
#else
    static bool firstEnable = true;
    HAL_Delay(firstEnable ? 400 : 100);
    firstEnable = false;

    // 3. DIGITAL POWER-UP (ADC & I2S OUT)
    // Enable digital logic after analog is rock solid.
    writeRegisterFull(DIG_POWER_REG, 0x0063); 
    HAL_Delay(50);
    openLineIn();
#endif
}

#if DBOY_CODEC_SETTLE
void Dac::tick(uint32_t ms) {
    switch (settle_.due(ms)) {
        case codec::Due::Nothing: return;
        case codec::Due::Outputs: {
            writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_HP_MASK | ANA_CTRL_MUTE_LO_MASK, 0, 0);
            const uint16_t v = readRegisterFull(ANA_CTRL_REG);   // (zero-cross detect is always on: a read that failed does not show it)
            if ((v & (ANA_CTRL_MUTE_HP_MASK | ANA_CTRL_MUTE_LO_MASK | ANA_CTRL_EN_ZCD_HP_MASK)) != ANA_CTRL_EN_ZCD_HP_MASK) settle_.stillMuted(ms);
            return;
        }
        case codec::Due::LineInDigital: writeRegisterFull(DIG_POWER_REG, 0x0063); return;
        case codec::Due::LineInOpen:
            openLineIn();
            setLineInGain(lineInGain_);   // (the knob may have moved meanwhile)
            return;
    }
}

void Dac::finishLineIn() {
    while (settle_.lineInSettles()) tick(HAL_GetTick());
}
#endif

void Dac::openLineIn() {
    // 4. MUTE EVERYTHING & ROUTE
    // Set volume to absolute zero and keep ADC muted during routing.
    writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8));
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_SELECT_ADC_MASK, ANA_CTRL_SELECT_ADC_SHIFT, 0x01);
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x01);

    // 5. THE "CLEAN START" UNMUTE
    // Finally, unmute the ADC and ramp volume.
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x00);
    
    // Gradual gain ramp. ANA_ADC_CTRL is [8] M6DB range shift, [7:4] right, [3:0] left,
    // 1.5 dB per step from 0 dB at 0x0 up to +22.5 dB at 0xF. Measured at 0x03 the line-in
    // pinned the ADC at full scale, so this sits at unity. If it still clips, set M6DB
    // (bit 8) to drop the whole range another 6 dB.
    for (uint8_t v = 0; v <= LINE_IN_ADC_GAIN; v++) {
        writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8) | (v << 4) | v);
        HAL_Delay(2);
    }
}

void Dac::disableLineIn() {
    /// @brief Disables line-in capture path and powers down record chain.

#if DBOY_CODEC_SETTLE
    settle_.lineInOff();
#endif

    // 1. PRE-MUTE GAIN FLOOR
    // Ramp ADC gain down before muting to avoid clicks.
    writeRegisterMask(ANA_ADC_CTRL_REG, ANA_ADC_CTRL_ADC_VOL_LEFT_MASK, ANA_ADC_CTRL_ADC_VOL_LEFT_SHIFT, 0x00);
    writeRegisterMask(ANA_ADC_CTRL_REG, ANA_ADC_CTRL_ADC_VOL_RIGHT_MASK, ANA_ADC_CTRL_ADC_VOL_RIGHT_SHIFT, 0x00);

    // 2. ADC MUTE APPLY
    // Mute ADC path in analog control register.
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x01);

    // 3. ANALOG RECORD POWER-DOWN
    // Disable ADC analog power block.
    writeRegisterFull(ANA_POWER_REG, 0x40BD);

    // 4. DIGITAL RECORD POWER-DOWN
    // Disable ADC and I2S-out digital recording logic.
    writeRegisterFull(DIG_POWER_REG, 0x0021);
}
