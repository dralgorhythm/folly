// The factory kits (C09 #337): building one from its table. The data and its rules are app/FactoryKits.h and tools/starters.py.
#include "app/FactoryKits.h"

#include <string.h>

#include "app/Params.h"
#include "app/PresetFile.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

namespace app {
namespace {

// The engine's own preset `name`: its values (nParams of them), or nullptr.
const int16_t* presetValues(core::UnitId engine, const char* name) {
    using namespace engines;
    switch (engine) {
        case core::unit::Drum: { const drum::Preset* p = drum::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Metal: { const metal::Preset* p = metal::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Fm: { const fm::Preset* p = fm::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Modal: { const modal::Preset* p = modal::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::String: { const string::Preset* p = string::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Prism: { const prism::Preset* p = prism::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Grain: { const grain::Preset* p = grain::findPreset(name); return p ? p->v : nullptr; }
        default: return nullptr;
    }
}

// The built-in preset id the same preset has on the list (BROWSE, the role), or -1: PRISM's are not on it yet.
int16_t builtinId(core::UnitId engine, const char* name) {
    for (int id = kPresetBuiltinFirst; id < kPresetFirstUser; ++id)
        if (presetEngine(id) == engine && strcmp(presetName(id), name) == 0) return (int16_t)id;
    return -1;
}

}  // namespace

bool enginePreset(Sound& s, core::UnitId engine, const char* name) {
    makeSound(s, engine, engines::paramsOf);
    int n = 0;
    engines::paramsOf(engine, &n);
    const int16_t* v = presetValues(engine, name);
    if (v) memcpy(s.params, v, sizeof(int16_t) * (size_t)n);
    s.preset = builtinId(engine, name);
    return v != nullptr;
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
    return true;
}

}  // namespace app
