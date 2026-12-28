#include "gfx/Backdrop.h"

#include <string.h>

#include "gfx/Canvas.h"

namespace gfx {

static inline uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

bool Backdrop::parse(const uint8_t* f, size_t n, Backdrop& out) {
    out = Backdrop{};
    if (!f || n < kBackdropHeader || n > kBackdropFileMax || memcmp(f, "NBD1", 4) != 0) return false;
    const int art = f[4], colours = f[5], w = le16(f + 8), h = le16(f + 10), left = le16(f + 6);
    if (art < 1 || colours < 1 || colours > kBackdropColours || left >= h) return false;
    if (w * art != kWidth || h * art != kHeight || (w & 1)) return false;
    const size_t stored = (size_t)w * (size_t)(h - left) / 2;
    if (n != kBackdropHeader + stored) return false;
    const uint8_t* px = f + kBackdropHeader;
    // every index names a colour the file says it uses
    for (size_t i = 0; i < stored; ++i)
        if ((px[i] & 15) >= colours || (px[i] >> 4) >= colours) return false;
    for (int i = 0; i < kBackdropColours; ++i) out.pal[i] = le16(f + 12 + 2 * i);
    out.px = px;
    out.w = (int16_t)w;
    out.h = (int16_t)h;
    out.left = (int16_t)left;
    out.art = (uint8_t)art;
    uint32_t hs = 2166136261u;   // FNV-1a over everything after the magic
    for (size_t i = 4; i < n; ++i) hs = (hs ^ f[i]) * 16777619u;
    out.hash = hs;
    return true;
}

}   // namespace gfx
