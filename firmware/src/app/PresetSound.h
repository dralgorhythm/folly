#pragma once
// For loading a preset (BrowseMode) and trying it (audio::Instrument::previewPreset), so both sound the same.
#include "app/Model.h"
#include "app/OldAmp.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "core/Cold.h"
#include "engines/ColourParams.h"

namespace app {

// The preset must be read (presetReady). False: nothing written.
DBOY_COLD inline bool presetSound(const Project& pj, int sound, int id, Sound& so, FxSettings& fx) {
    const UnitId to = presetEngine(id);
    Sound s = pj.sounds[sound];
    FxSettings f = pj.fx;
    int16_t sends[kSends];
    if (!applyPresetFx(f, sound, id, sends, sendsInUse(pj, sound)) ||
        !applyPresetSound(to, s.params, s.colour, id, &s.trim))
        return false;
    ampToSlot(s.slots, f.amp[sound], laneEffects(pj) < cap::kLaneFxRunning);
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (s.slots.rec[k].effect != pj.sounds[sound].slots.rec[k].effect) clearSlotMovers(s.movers, k);
    applyPresetMovers(s.movers, id);   // after: a mover of the amp that went has left its place
    s.engine = to;
    chokeOf(s) = (int16_t)chokeOf(pj.sounds[sound]);
    s.colour[engines::colour::DELAY] = sendToColour(sends[0]);   // after its COLOUR: the sends live there
    s.colour[engines::colour::REVERB] = sendToColour(sends[1]);
    if (presetVoices(id) > 0) s.voices = (uint8_t)presetVoices(id);
    s.preset = (int16_t)id;
    s.role = isSoundRole((uint8_t)presetRole(id)) ? (uint8_t)presetRole(id) : 0;
    so = s;
    fx = f;
    return true;
}

}   // namespace app
