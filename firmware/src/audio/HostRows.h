#ifndef __AUDIO_HOST_ROWS_H
#define __AUDIO_HOST_ROWS_H

// The engine rows the instrument plays: the registry's (engines/Registry.h) and the host's own, whose DSP needs the host's tables or samples. Kernel tests
// and the WASM kernel tier link engines/*.cpp alone, so a host row is found here, never through engines::find().
#include "engines/Engine.h"

namespace audio {
const engines::EngineDesc* rowOf(core::UnitId id);   // null for kNoUnit or an id this build lacks
uint32_t hostArenaBytes();                           // the most arena any row asks for
}  // namespace audio

#endif
