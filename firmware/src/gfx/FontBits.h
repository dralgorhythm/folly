#pragma once

namespace gfx {

// The fonts are packed in flash (tools/gen_fonts.py: 13 KB for 32 KB of nibbles) and unpacked into the heap once, which on the board is SDRAM. The first
// Canvas does it, so nothing can draw text before; a second call does nothing.
void unpackFonts();

}  // namespace gfx
