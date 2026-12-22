// The packed fonts (gfx/FontBits.h): what the board unpacks is what tools/gen_fonts.py packed.
#include <stdio.h>

#include "app/ProjectFile.h"
#include "gfx/FontBits.h"
#include "gfx/fonts/Fonts.h"

int main() {
    gfx::unpackFonts();
    const uint8_t* const first = gfx::fontBits;
    const uint32_t crc = app::crc32(first, gfx::fonts::kBitsSize);
    gfx::unpackFonts();
    const bool good = crc == gfx::fonts::kBitsCrc && gfx::fontBits == first;
    printf("fonts: %zu bytes, crc %08X, %s\n", gfx::fonts::kBitsSize, (unsigned)crc, good ? "ok" : "NOT what was packed: tools/gen_fonts.py and gfx/FontBits.cpp disagree");
    return !good;
}
