#include "app/Temp.h"

// In a file of its own, which runs from RAM_D1 and not from SDRAM with the panel's code (platform/d1_code.ld): every walk over what TEMP moves is made while the audio is held.
namespace app {

void tempWalk(int gi, uint32_t kinds, void* c, TempScopeFn scope, TempGuardFn guard) {
    tempRanges(gi, [&](size_t off, size_t len, int wide, bool glide) { if (scope) scope(c, off, len, wide, glide); },
               [&](size_t off, size_t len) { if (guard) guard(c, off, len); }, kinds);
}

}  // namespace app
