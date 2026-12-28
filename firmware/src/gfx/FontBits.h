#pragma once

#include <stddef.h>

namespace gfx {

// Unpacks the fonts (tools/gen_fonts.py) into the heap, once; the first Canvas does it. `scratch`, aligned for a
// uint16_t, is free again after it; with none, or too small, it takes its own from the heap, for good on the board.
void unpackFonts(void* scratch = nullptr, size_t size = 0);

}   // namespace gfx
