// For the tests that link a lane's effects for their values and names and play none: AMP's sound, silent. Weak:
// fx/FxAmp.cpp's own win where a target has them.
#include "fx/FxAmp.h"

namespace fx {
__attribute__((weak)) void FxAmp::set(const AmpSettings&) {}
__attribute__((weak)) void FxAmp::reset() {}
__attribute__((weak)) void FxAmp::quiet() {}
__attribute__((weak)) void FxAmp::run(bool) {}
__attribute__((weak)) void FxAmp::begin(const AmpSettings&) {}
__attribute__((weak)) void FxAmp::process(float*, float*, int) {}
__attribute__((weak)) bool FxAmp::process(const float*, const float*, float*, float*, int, float&) { return false; }
}   // namespace fx
