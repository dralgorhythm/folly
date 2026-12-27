#include "gfx/SampleWave.h"

#include <math.h>

#include "app/SampleLib.h"
#include "gfx/WaveScratch.h"

namespace gfx {
namespace {

static_assert(kSampleBars <= kWaveCols, "a sample's bars fit one kept wave");
constexpr uint32_t kLooks = 64;   // the places a bar's share of a long sample is looked at in

const app::SampleItem* loaded(const app::SampleLib* lib, int i) {   // the audio may load after the page is opened
    return lib && i >= 0 && i < lib->count && lib->items[i].data && lib->items[i].length > 1 ? &lib->items[i] : nullptr;
}

}   // namespace

const int8_t* sampleWave(const app::SampleLib* lib, int index) {
    const app::SampleItem* s = loaded(lib, index);
    if (!s) return nullptr;
    const int16_t v = (int16_t)index;
    const uint32_t key = waveKey(0x180u, &v, 1, (uint32_t)(uintptr_t)s->data ^ s->length);
    if (gWaves.key != key) {
        gWaves.key = key;
        float loud[kSampleBars], most = 1e-5f;
        for (uint32_t c = 0; c < (uint32_t)kSampleBars; ++c) {
            const uint32_t from = (uint32_t)((uint64_t)c * s->length / kSampleBars),
                           to = (uint32_t)((uint64_t)(c + 1) * s->length / kSampleBars);
            const uint32_t step = (to - from) / kLooks + 1;
            loud[c] = 0.0f;
            for (uint32_t i = from; i < to; i += step) loud[c] = fmaxf(loud[c], fabsf((float)s->data[i]));
            most = fmaxf(most, loud[c]);
        }
        // a quiet tail is lifted, or it would be a flat line
        for (int c = 0; c < kSampleBars; ++c) gWaves.a.y[c] = (int8_t)(127.0f * powf(loud[c] / most, 0.7f));
    }
    return gWaves.a.y;
}

float sampleMs(const app::SampleLib* lib, int index) {
    const app::SampleItem* s = loaded(lib, index);
    return s ? 1000.0f * (float)s->length / (float)s->rate : 0.0f;
}

}   // namespace gfx
