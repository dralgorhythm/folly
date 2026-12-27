#pragma once

// The effects' sample and state type: float with NEMESIS_DSP_FLOAT, which the board sets (the M7's FPU does float at one op a cycle, double
// several times slower), double without.
// On the board an unsuffixed literal is float only by -fsingle-precision-constant, which firmware/CMakeLists.txt gives to the files that name
// this header: anywhere else `x * 0.5` is a double multiply.

namespace nemesis::dsp
{
#ifdef NEMESIS_DSP_FLOAT
    using Real = float;
#else
    using Real = double;
#endif
}
