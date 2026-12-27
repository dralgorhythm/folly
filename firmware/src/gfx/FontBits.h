#pragma once

#include <stddef.h>

namespace gfx {

// The fonts are packed in flash (tools/gen_fonts.py: 13 KB for 32 KB of nibbles and 4 of measures) and unpacked into the heap once, which on the board is
// SDRAM. The first Canvas does it, so nothing can draw or measure a text before; a second call does nothing. `scratch`, aligned for a uint16_t, is free again
// after it (with none, or too small, it takes its own: on the board the heap would not have that back).
void unpackFonts(void* scratch = nullptr, size_t size = 0);

}  // namespace gfx
