// For the tests that link a lane's effects for their values and names and play none: AMP's sound, silent. Weak: fx/FxAmp.cpp's own win where a target has them.
#include "fx/FxAmp.h"

namespace fx {
__attribute__((weak)) void FxAmp::set(const AmpSettings&) {}
__attribute__((weak)) void FxAmp::reset() {}
__attribute__((weak)) void FxAmp::begin(const AmpSettings&) {}
__attribute__((weak)) bool FxAmp::process(float*, float*, int) { return false; }
}  // namespace fx
