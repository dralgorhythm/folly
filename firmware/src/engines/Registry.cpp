#include "engines/Registry.h"

#include "core/Registry.h"
#include "engines/Cathode.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"

namespace engines {
namespace {
const EngineDesc* const kRows[] = {&drum::kDesc, &metal::kDesc, &fm::kDesc, &modal::kDesc, &string::kDesc, &prism::kDesc};   // uniqueness and caps: tests/engines/test_drum.cpp (the rows are not constexpr)
constexpr int kRowCount = sizeof(kRows) / sizeof(kRows[0]);
}  // namespace

const EngineDesc* find(UnitId id) {
    for (const EngineDesc* d : kRows)
        if (d->id == id && !core::isNone(id)) return d;
    return nullptr;
}
int count() { return kRowCount; }
const EngineDesc* at(int i) { return i >= 0 && i < kRowCount ? kRows[i] : nullptr; }

const ParamDef* paramsOf(UnitId id, int* count) {
    if (id == core::unit::Colour) { *count = colour::kParams; return colour::kParamDefs; }
    if (id == core::unit::Cathode) { *count = cathode::kParams; return cathode::kParamDefs; }   // its row is the host's (audio/HostRows.h), its table is data
    const EngineDesc* d = find(id);
    if (!d) return nullptr;
    *count = d->nParams;
    return d->params;
}

}  // namespace engines
