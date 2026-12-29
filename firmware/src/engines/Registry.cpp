#include "engines/Registry.h"

#include <string.h>

#include "core/Registry.h"
#include "engines/Bow.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Live.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"
#include "fx/lane/LaneFx.h"

// Not switched on yet (#2390)
#ifndef DBOY_LIVE
#define DBOY_LIVE 0
#endif

namespace engines {
namespace {
const EngineDesc* const kRows[] = {
    &drum::kDesc, &metal::kDesc, &fm::kDesc, &modal::kDesc, &string::kDesc, &prism::kDesc, &grain::kDesc, &bow::kDesc,
#if DBOY_LIVE
    &live::kDesc,
#endif
};   // uniqueness and caps: tests/engines/test_drum.cpp
constexpr int kRowCount = sizeof(kRows) / sizeof(kRows[0]);
}   // namespace

const EngineDesc* find(UnitId id) {
    for (const EngineDesc* d : kRows)
        if (d->id == id && !core::isNone(id)) return d;
    return nullptr;
}
int count() { return kRowCount; }
const EngineDesc* at(int i) { return i >= 0 && i < kRowCount ? kRows[i] : nullptr; }

const int16_t* presetValues(const EngineDesc& d, const char* name) {
    for (int i = 0; i < d.presets.count; ++i)
        if (strcmp(d.presets.name(i), name) == 0) return d.presets.values(i);
    return nullptr;
}

const ParamDef* paramsOf(UnitId id, int* count) {
    if (id == core::unit::Colour) {
        *count = colour::kParams;
        return colour::kParamDefs;
    }
    // a lane's effect has values too
    if (const fx::lane::EffectDesc* e = fx::lane::find(id)) {
        *count = e->nParams;
        return e->params;
    }
    const EngineDesc* d = find(id);
    if (!d) return nullptr;
    *count = d->nParams;
    return d->params;
}

}   // namespace engines
