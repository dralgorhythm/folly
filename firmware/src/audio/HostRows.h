#ifndef __AUDIO_HOST_ROWS_H
#define __AUDIO_HOST_ROWS_H

// The engine rows the instrument plays: the kernel registry's (engines/Registry.h), plus the host's own, whose DSP lives outside engines/
// because it needs the host's patch maker, tables or sample library (CATHODE on the lean voice). The kernel registry stays linkable on its own
// (every kernel test and the WASM kernel tier link engines/*.cpp alone), so a host row is found here, never through engines::find().
#include "engines/Engine.h"

namespace audio {
const engines::EngineDesc* rowOf(core::UnitId id);   // null for kNoUnit or an id this build lacks
uint32_t hostArenaBytes();                           // the most arena any row the instrument can bind asks for
}  // namespace audio

#endif
