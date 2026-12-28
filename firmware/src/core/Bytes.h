#pragma once
// The numbers in a file, little-endian and at any address.
#include <stdint.h>

namespace core {

inline uint32_t rd16(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
inline uint32_t rd32(const uint8_t* p) { return rd16(p) | rd16(p + 2) << 16; }
inline void wr16(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
inline void wr32(uint8_t* p, uint32_t v) {
    wr16(p, v);
    wr16(p + 2, v >> 16);
}

}   // namespace core
