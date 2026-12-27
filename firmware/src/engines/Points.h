#pragma once
// The points a mover can turn inside a lane's sound: the engine row's own, and the sampler's, which has no row.
#include "engines/Registry.h"

namespace engines {
// The sample's own filter, before COLOUR. The knob is its place in the lane's values (app/ParamIds.h SFLT.CUTOFF); at
// full, four octaves (audio/Sampler.cpp modulate) are 56 of the knob's 127.
inline constexpr uint8_t kSamplerCutoff = 9;   // FILTER's second value
inline constexpr ListenPoint kSamplerPoints[cap::kListenPoints] = {
    {"CUTOFF", kSmooth | kPerHit | kPerBar, {kSamplerCutoff, kNoParam}, ListenLaw::Add, 56}};
inline const ListenPoint* pointsOf(UnitId id) {   // null: nothing in there to turn
    if (id == core::unit::Sampler) return kSamplerPoints;
    const EngineDesc* d = find(id);
    return d ? d->listen : nullptr;
}
}   // namespace engines
