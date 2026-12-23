#pragma once
// CRC-32, half a byte a step (a bit a step cost 46 instructions a byte; a byte a step takes 1 KB of flash). `crc`: what the bytes before gave.
// Inline, so that every file that needs it has one it may call: memory::unpack() does before any packed code can run.
#include <stddef.h>
#include <stdint.h>

namespace app {

struct CrcTable {
    static constexpr uint32_t kNibbleBits = 4, kNibbles = 1u << kNibbleBits;
    uint32_t of[kNibbles];
    constexpr CrcTable() : of{} {
        for (uint32_t i = 0; i < kNibbles; ++i) {
            uint32_t c = i;
            for (uint32_t k = 0; k < kNibbleBits; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            of[i] = c;
        }
    }
};
inline constexpr CrcTable kCrc;

inline uint32_t crc32(const void* data, size_t len, uint32_t crc = 0) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        crc = (crc >> CrcTable::kNibbleBits) ^ kCrc.of[crc & (CrcTable::kNibbles - 1)];
        crc = (crc >> CrcTable::kNibbleBits) ^ kCrc.of[crc & (CrcTable::kNibbles - 1)];
    }
    return ~crc;
}

}  // namespace app
