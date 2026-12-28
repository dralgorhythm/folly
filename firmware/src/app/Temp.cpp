#include "app/Temp.h"

// In a file of its own, which stays in flash when the panel's code is packed: every walk is made while the audio is
// held.
namespace app {

void tempWalk(int gi, uint32_t kinds, void* c, TempScopeFn scope, TempGuardFn guard) {
    tempRanges(
        gi,
        [&](size_t off, size_t len, int wide, bool glide) {
            if (scope) scope(c, off, len, wide, glide);
        },
        [&](size_t off, size_t len) {
            if (guard) guard(c, off, len);
        },
        kinds);
}

}   // namespace app
