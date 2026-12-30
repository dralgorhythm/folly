#pragma once
// For loading a preset (BrowseMode) and trying it (audio::Instrument::previewPreset), so both sound the same.
#include "app/Model.h"
#include "app/OldAmp.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "core/Cold.h"
#include "engines/ColourParams.h"

namespace app {

// The preset must be read (presetReady). False: `so` and `fx` hold nothing of use. Built in place: a second Sound and
// effects would lie on the stack (tools/stack_check.py).
DBOY_COLD inline bool presetSound(const Project& pj, int sound, int id, Sound& so, FxSettings& fx) {
    const UnitId to = presetEngine(id);
    so = pj.sounds[sound];
    fx = pj.fx;
    int16_t sends[kSends];
    if (!applyPresetFx(fx, sound, id, sends, sendsInUse(pj, sound)) ||
        !applyPresetSound(to, so.params, so.colour, id, &so.trim))
        return false;
    ampToSlot(so.slots, fx.amp[sound], laneEffects(pj) < cap::kLaneFxRunning);
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (so.slots.rec[k].effect != pj.sounds[sound].slots.rec[k].effect) clearSlotMovers(so.movers, k);
    applyPresetMovers(so.movers, id);   // after: a mover of the amp that went has left its place
    so.engine = to;
    chokeOf(so) = (int16_t)chokeOf(pj.sounds[sound]);
    so.colour[engines::colour::DELAY] = sendToColour(sends[0]);   // after its COLOUR: the sends live there
    so.colour[engines::colour::REVERB] = sendToColour(sends[1]);
    if (presetVoices(id) > 0) so.voices = (uint8_t)presetVoices(id);
    so.preset = (int16_t)id;
    so.role = isSoundRole((uint8_t)presetRole(id)) ? (uint8_t)presetRole(id) : 0;
    return true;
}

}   // namespace app
