#ifndef __SAMPLER_KNOB_H
#define __SAMPLER_KNOB_H

#include <stdint.h>

namespace app {

// What the audio interrupt needs of a sampler knob's row; the pages themselves stay packed (memory/Packed.h). `index`:
// the sound's value index.
struct SamplerKnob {
    int16_t min, max;
    bool jumps;
};
const SamplerKnob& samplerKnob(int index);

}   // namespace app

#endif
