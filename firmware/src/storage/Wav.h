#pragma once
#include <stdint.h>
#include <string.h>

#include "core/Bytes.h"

namespace storage {

constexpr uint32_t kWavHeader = 44;

// 16-bit PCM
inline void wavHeader(uint8_t (&h)[kWavHeader], uint32_t channels, uint32_t rate, uint32_t frames) {
    const uint32_t frame = channels * 2, bytes = frames * frame;
    memcpy(h, "RIFF", 4);
    core::wr32(h + 4, kWavHeader - 8 + bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    core::wr32(h + 16, 16);
    core::wr16(h + 20, 1);
    core::wr16(h + 22, channels);
    core::wr32(h + 24, rate);
    core::wr32(h + 28, rate * frame);
    core::wr16(h + 32, frame);
    core::wr16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    core::wr32(h + 40, bytes);
}

}   // namespace storage
