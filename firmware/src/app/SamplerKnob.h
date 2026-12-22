#ifndef __SAMPLER_KNOB_H
#define __SAMPLER_KNOB_H

#include <stdint.h>

namespace app {

// What moving a sampler's knob from the song needs of its row in the pages (Params.cpp): the audio interrupt reads this, and the pages stay packed
// (memory/Packed.h). By the sound's value index: the lane pages in order.
struct SamplerKnob { int16_t min, max; bool jumps; };
const SamplerKnob& samplerKnob(int index);

}  // namespace app

#endif
