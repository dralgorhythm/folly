// A song as a player leaves it when it is finished: the demo has no kit, no locks outside its first Ground and a small file, and a fault that needs one of
// those passes every test that plays the demo. Eight Grounds that differ, 64 parameter locks in each (one knob locked on every step of four 16-step
// lanes), a factory kit. Use it beside the demo wherever a test's cost or outcome hangs on the size of the song: undo, holds, saves, card reads.
#pragma once

#include "app/FactoryKits.h"
#include "app/Kit.h"
#include "app/Model.h"

namespace app {

constexpr int kFinishedGrounds = 8, kFinishedLocks = 64, kFinishedLaneSteps = 16;

inline void finishedSong(Project& pj, int grounds = kFinishedGrounds, int locks = kFinishedLocks) {
    makeDemo(pj);
    static Kit kit;
    if (factoryKitInto(kFactoryKits[0].id, kit)) applyKit(pj, kit);
    for (int g = 0; g < grounds; ++g) {
        if (g > 0) pj.grounds[g] = pj.grounds[0];
        for (int key = 1; key < cap::kSoundParams && pj.grounds[g].nLocks < locks; ++key)
            for (int lane = 0; lane < kLanes && pj.grounds[g].nLocks < locks; ++lane)
                for (int s = 0; s < kFinishedLaneSteps && pj.grounds[g].nLocks < locks; ++s) setLock(pj.grounds[g], stepPos(lane, s), (uint8_t)key, (int16_t)(1 + g));
    }
}

}  // namespace app
