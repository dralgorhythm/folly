#pragma once
#include <stdint.h>

#include "audio/AudioRenderer.h"
#include "audio/Hearing.h"
#include "audio/LineIn.h"
#include "audio/Recorder.h"

namespace audio {

// One block of the sound, in the audio interrupt. What comes in goes on the strip before the instrument plays, so a
// LIVE lane plays this very block; what the instrument made is heard after it. `rx`: the codec's words. `late`: samples
// from a sound going out to the same coming in on the line, a block at least. `r`: null is silence.
inline void playBlock(AudioRenderer* r, LineIn& line, Hearing& hearing, Recorder& recorder, const uint32_t* rx,
                      float* left, float* right, int frames, int late) {
    const auto barNow = [&] { return r ? r->barNow(frames) : BarNow{}; };
    if (line.on()) line.block(rx, frames);
    if (hearing.on(Hearing::Line)) hearing.block(line, nullptr, frames, barNow(), late - frames);
    if (r) {
        r->beginBlock();
        r->render(left, right, frames);
    } else {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.0f;
    }
    const float* const lane = r ? r->heardLane() : nullptr;
    const bool hearsLane = hearing.on(Hearing::Lane);
    const BarNow now = hearsLane || recorder.inBars() ? barNow() : BarNow{};
    if (hearsLane) hearing.block(line, lane, frames, now, 0);
    if (r) recorder.laneGain(r->heardGain());
    recorder.block(line, left, right, frames, now, lane);
    if (r) r->laneGoesOut(recorder.lanePlaysOn());
}

}   // namespace audio
