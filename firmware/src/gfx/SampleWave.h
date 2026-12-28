#ifndef __GFX_SAMPLEWAVE_H
#define __GFX_SAMPLEWAVE_H

#include <stdint.h>

namespace app {
struct SampleLib;
}

namespace gfx {

// How loud sample `index` is along its length, in kSampleBars steps of 0..127 (127: its own loudest), or null when it
// isn't loaded. Kept until another sample or another page's waves take the place (gfx/WaveScratch.h).
constexpr int kSampleBars = 160;
const int8_t* sampleWave(const app::SampleLib* lib, int index);
float sampleMs(const app::SampleLib* lib, int index);   // how long it plays at its own speed; 0 when it isn't loaded

}   // namespace gfx

#endif
