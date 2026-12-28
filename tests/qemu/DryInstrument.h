#pragma once
#include "audio/Instrument.h"

// The emulated board has 16 MB and several instruments at once: these have no lines for the lanes' own effects (1.5 MB
// each), which the scenes don't use
inline audio::Instrument* dryInstrument() {
    auto* i = new audio::Instrument;
    i->setLaneLines(nullptr, 0);
    return i;
}
