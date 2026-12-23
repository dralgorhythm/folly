#pragma once
// A preset as a lane's sound, for loading it (BrowseMode) and for trying it (audio::Instrument::previewPreset): one function, so what is
// heard on trial is what OK gives.
#include "app/Model.h"
#include "app/OldAmp.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "core/Cold.h"
#include "engines/ColourParams.h"

namespace app {

// What loading preset `id` (read: presetReady) makes of `sound`: the sound, and the project's effects with it. False: nothing written.
DBOY_COLD inline bool presetSound(const Project& pj, int sound, int id, Sound& so, FxSettings& fx) {
    const UnitId to = presetEngine(id);
    Sound s = pj.sounds[sound];
    FxSettings f = pj.fx;
    int16_t sends[kSends];
    if (!applyPresetFx(f, sound, id, sends, sendsInUse(pj, sound)) || !applyPresetSound(to, s.params, s.colour, id, &s.trim)) return false;
    ampToSlot(s.slots, f.amp[sound], laneEffects(pj) < cap::kLaneFxRunning);
    for (int k = 0; k < cap::kLaneFx; ++k) if (s.slots.rec[k].effect != pj.sounds[sound].slots.rec[k].effect) clearSlotMovers(s.movers, k);
    applyPresetMovers(s.movers, id);   // (after: a mover of the amp that went has left its place)
    s.engine = to;
    s.stacks = 0;
    s.colour[engines::colour::DELAY] = sendToColour(sends[0]);   // (after its COLOUR: the sends live there)
    s.colour[engines::colour::REVERB] = sendToColour(sends[1]);
    if (presetVoices(id) > 0) s.voices = (uint8_t)presetVoices(id);   // the voices it was made for
    s.preset = (int16_t)id;
    s.role = isSoundRole((uint8_t)presetRole(id)) ? (uint8_t)presetRole(id) : 0;   // (what it plays now: its role alternates follow it)
    so = s;
    fx = f;
    return true;
}

}  // namespace app
