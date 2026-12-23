// The factory kits (C09 #337): building one from its table. The data and its rules are app/FactoryKits.h and tools/starters.py.
#include "app/FactoryKits.h"
#include "app/FxSettings.h"

#include <string.h>

#include "app/Params.h"
#include "app/PresetFile.h"
#include "app/OldLfo.h"
#include "engines/Registry.h"

namespace app {
namespace {

// The built-in preset id the same preset has on the list (BROWSE, the role), or -1: PRISM's are not on it yet.
int16_t builtinId(core::UnitId engine, const char* name) {
    for (int k = 0; k < kPresetBuiltins && presetExists(kPresetBuiltinFirst + k); ++k) {   // (one after another; the number after a full block is the player's)
        const int id = kPresetBuiltinFirst + k;
        if (presetEngine(id) == engine && strcmp(presetName(id), name) == 0) return (int16_t)id;
    }
    return -1;
}

}  // namespace

bool enginePreset(Sound& s, core::UnitId engine, const char* name) {
    makeSound(s, engine, engines::paramsOf);
    const engines::EngineDesc* d = engines::find(engine);
    const int16_t* v = d ? engines::presetValues(*d, name) : nullptr;
    if (v) memcpy(s.params, v, sizeof(int16_t) * d->nParams);
    s.preset = builtinId(engine, name);
    return v != nullptr;
}

void defaultSampler(int16_t* params) {
    int16_t synth[kSynthPages][kParamsPerPage];
    defaultSynthPages(synth);
    memset(params, 0, sizeof(int16_t) * cap::kSoundParams);
    int16_t(*const pages)[kParamsPerPage] = reinterpret_cast<int16_t(*)[kParamsPerPage]>(params);
    defaultLanePages(pages);
    memcpy(pages[PG_GLOB], synth[PG_GLOB], sizeof synth[PG_GLOB]);
}

const FactoryKitDef* factoryKit(int id) {
    for (const FactoryKitDef& k : kFactoryKits)
        if (k.id == id) return &k;
    return nullptr;
}

bool factoryKitSound(const FactoryKitDef& k, int lane, Sound& s) {
    if (lane >= k.nSounds) {
        makeSound(s, core::kNoUnit, engines::paramsOf);
        return true;
    }
    const KitSoundDef& d = kKitSounds[k.sound0 + lane];
    const bool found = enginePreset(s, d.engine, d.preset);
    s.voices = d.voices;
    s.role = (uint8_t)d.role;
    s.colour[engines::colour::LOUD] = d.loud;
    for (int i = 0; i < d.nSets; ++i) {
        const KitSet& set = kKitSets[d.set0 + i];
        if (set.key == kSetColour + engines::colour::LEVEL) s.trim = set.value;   // (the kit's loudness match: the lane's LEVEL starts at 0 dB)
        else if (set.key >= kSetColour) s.colour[set.key - kSetColour] = set.value;
        else s.params[set.key] = set.value;
    }
    oldLfoMoves(d.engine, s.params, s.movers);
    return found;
}

void factoryKitFx(const FactoryKitDef& k, FxSettings& out) {
    defaultFx(out);
    for (int i = 0; i < k.nFx; ++i) {
        const KitFx& f = kKitFx[k.fx0 + i];
        fxValues(out, f.view, 0)[f.index] = f.value;
    }
}

bool factoryKitInto(int id, Kit& out) {
    const FactoryKitDef* k = factoryKit(id);
    if (!k) return false;
    memset(&out, 0, sizeof out);
    strncpy(out.name, k->name, sizeof(out.name) - 1);
    for (int l = 0; l < cap::kLanes; ++l) factoryKitSound(*k, l, out.sounds[l]);
    factoryKitFx(*k, out.fx);
    out.kit = k->id;
    out.group = k->group;
    return true;
}

}  // namespace app
