// test_keypads.cpp's stand-in for the HAL's I2C: the three port expanders answer (test_keypads.cpp)
#pragma once
#include <stdint.h>
struct I2C_HandleTypeDef {};
inline I2C_HandleTypeDef hi2c3;
enum HAL_StatusTypeDef { HAL_OK, HAL_ERROR };
constexpr int I2C_MEMADD_SIZE_8BIT = 1;
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef*, uint16_t addr, uint16_t reg, int, uint8_t* to, uint16_t n,
                                   uint32_t);
inline HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef*, uint16_t, uint16_t, int, uint8_t*, uint16_t, uint32_t) {
    return HAL_OK;
}
inline HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef*) { return HAL_OK; }
inline void MX_I2C3_Init() {}
