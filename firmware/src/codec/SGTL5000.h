// From the Drumboy Pro stock firmware, Copyright (c) 2026 Randomwaves, MIT licence (firmware/LICENSE.stock-mit), with changes since.
#ifndef __SGTL5000_H
#define __SGTL5000_H

// The codec registers Dac.cpp uses.
// clang-format off

#define SGTL5000_I2C_ADDRESS                 0x14

#define DIG_POWER_REG                        0x0002

#define CLK_CTRL_REG                         0x0004
#define CLK_CTRL_SYS_FS_MASK                 0xC     // Sets the internal system sample rate (default=2)
#define CLK_CTRL_SYS_FS_SHIFT                0x2

#define I2S_CTRL_REG                         0x0006
#define I2S_CTRL_SCLK_INV_MASK               0x40    // Sets the edge that data (input and output) is clocked in on for I2S_SCLK
#define I2S_CTRL_SCLK_INV_SHIFT              0x6
#define I2S_CTRL_DLEN_MASK                   0x30    // I2S data length (default=1)
#define I2S_CTRL_DLEN_SHIFT                  0x4

#define SSS_CTRL_REG                         0x000A

#define ADCDAC_CTRL_REG                      0x000E
#define ADCDAC_CTRL_DAC_MUTE_RIGHT_MASK      0x8     // DAC Right Mute (default=1)
#define ADCDAC_CTRL_DAC_MUTE_RIGHT_SHIFT     0x3
#define ADCDAC_CTRL_DAC_MUTE_LEFT_MASK       0x4     // DAC Left Mute (default=1)
#define ADCDAC_CTRL_DAC_MUTE_LEFT_SHIFT      0x2

#define DAC_VOL_REG                          0x0010
#define DAC_VOL_RIGHT_MASK                   0xFF00  // DAC Right Channel Volume.  Set the Right channel DAC volume
#define DAC_VOL_RIGHT_SHIFT                  0x8
#define DAC_VOL_LEFT_MASK                    0x00FF  // DAC Left Channel Volume.  Set the Left channel DAC volume
#define DAC_VOL_LEFT_SHIFT                   0x0

#define ANA_ADC_CTRL_REG                     0x0020
#define ANA_ADC_CTRL_ADC_VOL_RIGHT_MASK      0xF0    // ADC Right Channel Volume
#define ANA_ADC_CTRL_ADC_VOL_RIGHT_SHIFT     0x4
#define ANA_ADC_CTRL_ADC_VOL_LEFT_MASK       0xF     // ADC Left Channel Volume
#define ANA_ADC_CTRL_ADC_VOL_LEFT_SHIFT      0x0

#define ANA_HP_CTRL_REG                      0x0022
#define ANA_HP_CTRL_HP_VOL_RIGHT_MASK        0x7F00  // Headphone Right Channel Volume  (default 0x18)
#define ANA_HP_CTRL_HP_VOL_RIGHT_SHIFT       0x8
#define ANA_HP_CTRL_HP_VOL_LEFT_MASK         0x7F    // Headphone Left Channel Volume  (default 0x18)
#define ANA_HP_CTRL_HP_VOL_LEFT_SHIFT        0x0

#define ANA_CTRL_REG                         0x0024
#define ANA_CTRL_MUTE_LO_MASK                0x100   // LINEOUT Mute, 0 = Unmute, 1 = Mute  (default 1)
#define ANA_CTRL_EN_ZCD_HP_MASK              0x20    // Enable the headphone zero cross detector (ZCD)
#define ANA_CTRL_MUTE_HP_MASK                0x10    // Mute the headphone outputs, 0 = Unmute, 1 = Mute (default)
#define ANA_CTRL_SELECT_ADC_MASK             0x4     // Select the ADC input, 0 = Microphone, 1 = LINEIN
#define ANA_CTRL_SELECT_ADC_SHIFT            0x2
#define ANA_CTRL_MUTE_ADC_MASK               0x1     // Mute the ADC analog volume, 0 = Unmute, 1 = Mute (default)
#define ANA_CTRL_MUTE_ADC_SHIFT              0x0

#define LINREG_CTRL_REG                      0x0026

#define REF_CTRL_REG                         0x0028  // Bandgap reference bias voltage and currents
#define REF_CTRL_SMALL_POP_MASK              0x1     // VAG Ramp Control
#define REF_CTRL_SMALL_POP_SHIFT             0x0

#define LINE_OUT_CTRL_REG                    0x002C

#define LINE_OUT_VOL_REG                     0x002E
#define LINE_OUT_VOL_LO_VOL_RIGHT_MASK       0x1F00  // LINEOUT Right Channel Volume (default=4)
#define LINE_OUT_VOL_LO_VOL_RIGHT_SHIFT      0x8
#define LINE_OUT_VOL_LO_VOL_LEFT_MASK        0x001F  // LINEOUT Left Channel Output Level (default=4)
#define LINE_OUT_VOL_LO_VOL_LEFT_SHIFT       0x0

#define ANA_POWER_REG                        0x0030  // Power down controls for the analog blocks.

#define SHORT_CTRL_REG                       0x003C

#define DAP_CONTROL_REG                      0x0100
#define DAP_CONTROL_DAP_EN_MASK              0x1     // Enable/Disable digital audio processing (DAP)
#define DAP_CONTROL_DAP_EN_SHIFT             0x0

// clang-format on

#endif
