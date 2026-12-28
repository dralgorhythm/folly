#ifndef __APP_LOOPER_H
#define __APP_LOOPER_H

#include <stdint.h>

#include "app/Model.h"

// A sample's loop: where it runs, and how its end fades into the start. Sound and screen share it.
namespace app {

struct LoopRegion {
    double start = 0, end = 0;   // frames
    // how much of LOOP IN plays once before the lap, 0..1 (in REVERSE after it)
    double in = 0;
    double fade = 0;   // crossfade frames, at most half the lap
};

// `sm`: the SAMPLE page; `lp`: the LOOP page of a sample that loops, or nullptr.
void loopRegion(const int16_t* sm, const int16_t* lp, uint32_t length, uint32_t rate, LoopRegion& out);
double loopIn(const int16_t* lp, double frames, uint32_t rate);   // leaves a lap of 4 ms
double loopFadeFrames(const int16_t* lp, double loopFrames, uint32_t rate);

// Better loop points near s0 and e0. AUTO_AMP: two rising zero crossings where the waves match, no fade needed.
// AUTO_POWER: two steady places equally loud over the fade. `corr` 0..1: how alike the ends are. `search` 1..127.
// False: silence or too short, the points stay. Main loop only: some 50 ms, several times that with the audio busy.
bool findLoopPoints(const int16_t* data, uint32_t frames, uint32_t rate, uint32_t s0, uint32_t e0, int algo, int search,
                    double fade, uint32_t& outStart, uint32_t& outEnd, float& corr);

}   // namespace app

#endif
