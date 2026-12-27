#pragma once

// FIREFORK: the sample and state type of the effects' cores: double by default, float when NEMESIS_DSP_FLOAT is defined, which the Cortex-M7
// firmware does: its FPU does float in hardware at one op per cycle, and double several times slower.
//
// Do NOT use unsuffixed literals in Real expressions in float builds without checking: `x * 0.5` is a double
// multiply unless the build passes -fsingle-precision-constant (the firmware does for these files).

namespace nemesis::dsp
{
#ifdef NEMESIS_DSP_FLOAT
    using Real = float;
#else
    using Real = double;
#endif
}
