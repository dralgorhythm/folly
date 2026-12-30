// From the Drumboy Pro stock firmware, Copyright (c) 2026 Randomwaves, MIT licence (firmware/LICENSE.stock-mit), with
// changes since.
#include "Dac.h"

#include "app/roles/Brightness.h"
#include "board/Recovery.h"

// 1.5 dB steps: 0x0 = 0 dB, 0xF = +22.5 dB.
#define LINE_IN_ADC_GAIN 0x00

// ADC_VOL_M6DB (bit 8) shifts the whole range down 6 dB: consumer sources can pin this input at full scale at unity
// gain.
#define LINE_IN_ADC_M6DB 0

Dac::Dac() {}
Dac::~Dac() {}

/* Private Functions ---------------------------------------------------------*/

// A register that could not be read is not written back from garbage. gFailed: some of the set-up was lost, so
// initialize() has to run again.
static constexpr uint32_t kI2cMs = 5;   // 4 bytes take 0.1 ms
static bool gFailed = false;

static bool codecSend(uint8_t* b, uint16_t n) {
    const bool ok = board::i2cReady(board::I2cBus::Keys) &&
        HAL_I2C_Master_Transmit(&hi2c3, SGTL5000_I2C_ADDRESS, b, n, kI2cMs) == HAL_OK;
    if (!ok) gFailed = true;
    return ok;
}

static bool codecRead(uint16_t reg, uint16_t& value) {
    uint8_t at[2] = {(uint8_t)(reg >> 8), (uint8_t)reg}, b[2];   // 16-bit address and value
    if (!codecSend(at, 2)) return false;
    if (!board::i2cReady(board::I2cBus::Keys) ||
        HAL_I2C_Master_Receive(&hi2c3, SGTL5000_I2C_ADDRESS, b, 2, kI2cMs) != HAL_OK) {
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
    uint8_t b[4] = {(uint8_t)(reg >> 8), (uint8_t)reg, (uint8_t)(data >> 8), (uint8_t)data};
    codecSend(b, 4);
}

void Dac::writeRegisterMask(uint16_t reg, uint16_t mask, uint16_t shift, uint16_t input) {
    uint16_t v;
    if (codecRead(reg, v)) writeRegisterFull(reg, (uint16_t)((v & ~mask) + (input << shift)));
}

/* Public Functions ----------------------------------------------------------*/

void Dac::initialize() {
    // The steps must keep this order: it is the codec's power-up.

    initReadbackMismatch = 0xFFFF;   // until all of it is through: main.cpp calls again
    gFailed = false;
    if (!board::i2cReady(board::I2cBus::Keys)) return;
    if (HAL_I2C_IsDeviceReady(&hi2c3, SGTL5000_I2C_ADDRESS, 1, 10) != HAL_OK) { return; }

    // 2. Headphone level at minimum before the analog power-up, against a pop.
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_LEFT_MASK, ANA_HP_CTRL_HP_VOL_LEFT_SHIFT, 0x7F);
    writeRegisterMask(ANA_HP_CTRL_REG, ANA_HP_CTRL_HP_VOL_RIGHT_MASK, ANA_HP_CTRL_HP_VOL_RIGHT_SHIFT, 0x7F);

    // 3. Reference and protection blocks.
    writeRegisterFull(ANA_POWER_REG, 0x4060);   // VAG and the internal regulators up
    // charge pump from VDDIO, set by hand as the datasheet asks when VDDA = VDDIO > 3.1 V; D_PROGRAMMING (1.0 V) is
    // moot: VDDD is an external 1.8 V
    writeRegisterFull(LINREG_CTRL_REG, 0x006C);
    writeRegisterFull(REF_CTRL_REG, 0x01F2);   // VAG = 1.575 V (half of 3.15), normal ramp, bias +12.5%
    writeRegisterFull(LINE_OUT_CTRL_REG, 0x0F22);   // line-out VAG 1.65 V, output current 0.54 mA
    // MODE_LR = MODE_CM = 0: the headphone short detectors are OFF (NXP enables them)
    writeRegisterFull(SHORT_CTRL_REG, 0x0000);

    // 4. CHIP_ANA_CTRL = 0x0135: line-out and headphones muted (bits 8 MUTE_LO 1, 4 MUTE_HP 1) until tick() opens
    // both, DAC to the headphones (6 SELECT_HP 0), zero-cross detector against pops (5 EN_ZCD_HP 1), line-in to the ADC
    // (2 SELECT_ADC 1), ADC muted against idle noise (0 MUTE_ADC 1).
    writeRegisterFull(ANA_CTRL_REG, 0x0135);

    // 5. CHIP_SSS_CTRL = 0x0010: I2S_IN straight to the DAC, past the DAP (bits 5:4 DAC_SELECT 1), the ADC to I2S_OUT
    // (1:0 I2S_SELECT 0).
    writeRegisterFull(SSS_CTRL_REG, 0x0010);

    // The DAP core off.
    writeRegisterMask(DAP_CONTROL_REG, DAP_CONTROL_DAP_EN_MASK, DAP_CONTROL_DAP_EN_SHIFT, 0x00);
    writeRegisterMask(REF_CTRL_REG, REF_CTRL_SMALL_POP_MASK, REF_CTRL_SMALL_POP_SHIFT, 0x01);

    // 6. The I2S clocks, before the final analog stage. They are also the codec's own clock: its datasheet wants that
    // before any I2C, yet on the board the four checked above read back as written (codec_readback=0x0000).
    __HAL_UNLOCK(&hi2s3);
    HAL_I2SEx_TransmitReceive_DMA(&hi2s3, (uint16_t*)i2s_txBuffer, (uint16_t*)i2s_rxBuffer, I2S_TOTAL_BUFFER_SIZE);

    // 7. CHIP_ANA_POWER = 0x40BD: stereo (bit 14), VAG buffer (7), reference bias (5), headphone amplifier (4), DAC
    // (3), capless mode for the direct-coupled output (2), line-out (0). The ADC (1) stays off: it hisses.
    writeRegisterFull(ANA_POWER_REG, 0x40BD);

    // 8. CHIP_DIG_POWER = 0x0021: DAC_EN (bit 5) and I2S_IN_EN (0); DAP_EN (4) and I2S_OUT_EN (1), the recording path,
    // stay off.
    writeRegisterFull(DIG_POWER_REG, 0x0021);

    // 9. Clock and data format.
    writeRegisterMask(CLK_CTRL_REG, CLK_CTRL_SYS_FS_MASK, CLK_CTRL_SYS_FS_SHIFT, 0x01);   // 44.1 kHz
    // 32-bit words, as the DMA sends
    writeRegisterMask(I2S_CTRL_REG, I2S_CTRL_DLEN_MASK, I2S_CTRL_DLEN_SHIFT, 0x00);
    writeRegisterMask(I2S_CTRL_REG, I2S_CTRL_SCLK_INV_MASK, I2S_CTRL_SCLK_INV_SHIFT, 0x00);

    // 10. Unmute, and the start-up levels.
    writeRegisterMask(ADCDAC_CTRL_REG, ADCDAC_CTRL_DAC_MUTE_LEFT_MASK, ADCDAC_CTRL_DAC_MUTE_LEFT_SHIFT, 0x00);
    writeRegisterMask(ADCDAC_CTRL_REG, ADCDAC_CTRL_DAC_MUTE_RIGHT_MASK, ADCDAC_CTRL_DAC_MUTE_RIGHT_SHIFT, 0x00);
    writeRegisterMask(DAC_VOL_REG, DAC_VOL_LEFT_MASK, DAC_VOL_LEFT_SHIFT, 0x3C);
    writeRegisterMask(DAC_VOL_REG, DAC_VOL_RIGHT_MASK, DAC_VOL_RIGHT_SHIFT, 0x3C);

    sendPhones();
    settle_.poweredOn(HAL_GetTick());

    writeRegisterMask(LINE_OUT_VOL_REG, LINE_OUT_VOL_LO_VOL_LEFT_MASK, LINE_OUT_VOL_LO_VOL_LEFT_SHIFT, 0x19);
    writeRegisterMask(LINE_OUT_VOL_REG, LINE_OUT_VOL_LO_VOL_RIGHT_MASK, LINE_OUT_VOL_LO_VOL_RIGHT_SHIFT, 0x19);

    // 11. Readback, for the diagnostics: which of the writes above held.
    struct Expect {
        uint16_t reg, value;
    };
    const Expect kExpect[] = {
        {LINREG_CTRL_REG, 0x006C},   {REF_CTRL_REG, (uint16_t)(0x01F2 | (1u << REF_CTRL_SMALL_POP_SHIFT))},
        {LINE_OUT_CTRL_REG, 0x0F22}, {SSS_CTRL_REG, 0x0010},
        {ANA_POWER_REG, 0x40BD},     {DIG_POWER_REG, 0x0021}};
    uint16_t bad = 0;
    for (unsigned k = 0; k < sizeof(kExpect) / sizeof(kExpect[0]); ++k)
        if (readRegisterFull(kExpect[k].reg) != kExpect[k].value) bad |= (uint16_t)(1u << k);
    if (gFailed) return;
    initReadbackMismatch = bad;
}

// Both channels of CHIP_ANA_HP_CTRL: 0.5 dB a code, higher is quieter. The codec waits for a zero crossing (EN_ZCD_HP).
void Dac::sendPhones() { writeRegisterFull(ANA_HP_CTRL_REG, (uint16_t)(phones_ << 8 | phones_)); }

static constexpr int phonesCode(int db) { return kHpBase - 2 * db; }
static_assert(phonesCode(app::Brightness::kPhonesTop) >= 0 && phonesCode(app::Brightness::kPhonesLow) <= 0x7F,
              "7 bits a channel");
static_assert(phonesCode(app::Brightness{}.phones) >= 0x15,
              "the jack is as loud as in every release until PHONES is turned");

void Dac::setPhones(int db) {
    const uint8_t code = (uint8_t)phonesCode(db);
    if (code == phones_) return;
    phones_ = code;
    if (initReadbackMismatch != 0xFFFF) sendPhones();   // else initialize() does
}

void Dac::setLineInGain(uint8_t g) {
    g &= 0x0F;
    lineInGain_ = g;
    writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8) | (g << 4) | g);
}

void Dac::enableLineIn() {
    // 2. The ADC's analog block: bit 1 ADC_POWERUP, bit 6 ADC_MONO (1 = stereo). The first power-up after reset also
    // charges the line-in coupling caps through the input bias network, which takes far longer.
    writeRegisterFull(ANA_POWER_REG, 0x40FF);
    settle_.lineInOn(HAL_GetTick());
}

void Dac::tick(uint32_t ms) {
    switch (settle_.due(ms)) {
        case codec::Due::Nothing: return;
        case codec::Due::Outputs: {
            writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_HP_MASK | ANA_CTRL_MUTE_LO_MASK, 0, 0);
            // zero-cross detect is always on: a read that failed does not show it
            const uint16_t v = readRegisterFull(ANA_CTRL_REG);
            if ((v & (ANA_CTRL_MUTE_HP_MASK | ANA_CTRL_MUTE_LO_MASK | ANA_CTRL_EN_ZCD_HP_MASK)) !=
                ANA_CTRL_EN_ZCD_HP_MASK)
                settle_.stillMuted(ms);
            return;
        }
        case codec::Due::LineInDigital: writeRegisterFull(DIG_POWER_REG, 0x0063); return;
        case codec::Due::LineInOpen:
            openLineIn();
            setLineInGain(lineInGain_);   // the knob may have moved meanwhile
            {
                static constexpr uint16_t kRegs[kLineRegs] = {DIG_POWER_REG, CLK_CTRL_REG,     I2S_CTRL_REG,
                                                              SSS_CTRL_REG,  ANA_ADC_CTRL_REG, ANA_CTRL_REG,
                                                              ANA_POWER_REG};
                for (int i = 0; i < kLineRegs; ++i) lineRegs[i] = readRegisterFull(kRegs[i]);
            }
            lineOpened = true;
            return;
    }
}

void Dac::finishLineIn() {
    while (settle_.lineInSettles()) tick(HAL_GetTick());
}

void Dac::openLineIn() {
    // 4. Volume at zero and the ADC muted while the route changes.
    writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8));
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_SELECT_ADC_MASK, ANA_CTRL_SELECT_ADC_SHIFT, 0x01);
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x01);

    // 5. Unmute the ADC, then ramp the volume.
    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x00);

    // [8] M6DB range shift, [7:4] right, [3:0] left. At 0x03 the line-in pinned the ADC at full scale (measured), so
    // this sits at unity. If it still clips, set M6DB.
    for (uint8_t v = 0; v <= LINE_IN_ADC_GAIN; v++) {
        writeRegisterFull(ANA_ADC_CTRL_REG, (LINE_IN_ADC_M6DB << 8) | (v << 4) | v);
        HAL_Delay(2);
    }
}

void Dac::disableLineIn() {
    settle_.lineInOff();

    // Gain down before the mute, against clicks.
    writeRegisterMask(ANA_ADC_CTRL_REG, ANA_ADC_CTRL_ADC_VOL_LEFT_MASK, ANA_ADC_CTRL_ADC_VOL_LEFT_SHIFT, 0x00);
    writeRegisterMask(ANA_ADC_CTRL_REG, ANA_ADC_CTRL_ADC_VOL_RIGHT_MASK, ANA_ADC_CTRL_ADC_VOL_RIGHT_SHIFT, 0x00);

    writeRegisterMask(ANA_CTRL_REG, ANA_CTRL_MUTE_ADC_MASK, ANA_CTRL_MUTE_ADC_SHIFT, 0x01);

    writeRegisterFull(ANA_POWER_REG, 0x40BD);

    writeRegisterFull(DIG_POWER_REG, 0x0021);
}
