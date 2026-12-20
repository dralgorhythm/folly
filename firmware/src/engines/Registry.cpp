#include "engines/Registry.h"

#include "core/Registry.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/String.h"

namespace engines {
namespace {
const EngineDesc* const kRows[] = {&drum::kDesc, &metal::kDesc, &fm::kDesc, &modal::kDesc, &string::kDesc};   // uniqueness and caps: tests/engines/test_drum.cpp (the rows are not constexpr)
constexpr int kRowCount = sizeof(kRows) / sizeof(kRows[0]);
}  // namespace

const EngineDesc* find(UnitId id) {
    for (const EngineDesc* d : kRows)
        if (d->id == id && !core::isNone(id)) return d;
    return nullptr;
}
int count() { return kRowCount; }
const EngineDesc* at(int i) { return i >= 0 && i < kRowCount ? kRows[i] : nullptr; }

}  // namespace engines
