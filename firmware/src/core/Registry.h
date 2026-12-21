// One constexpr table per kind of unit (params, worlds, engines, cards, FX, listen sources), contract §0.
// A row is a descriptor with an `id` (a core::UnitId from core/Id.h's `unit::` list, or a core::ParamId). Adding a
// unit is an id line, a row and a file. Each registry's .cpp static_asserts uniqueIds(...) and its own caps.
//
// Append-only is held by tests/core/check_ids.py against main: the `unit::` list in core/Id.h, app::Key (scripts
// store it), and every committed id list tests/core/ids/*.ids (one `<key> <name>` line each, e.g. `cathode.3 cutoff`
// for a parameter). Lines are only appended; none is removed, renumbered, renamed or reused. A registry's test holds
// its live rows to its .ids file with tests/core/IdList.h.
#pragma once
#include <stddef.h>

#include "core/Id.h"
#include "core/ParamId.h"

namespace core {

constexpr bool isNone(UnitId id) { return id == kNoUnit; }
constexpr bool isNone(ParamId id) { return id.unit == kNoUnit; }

template <class Desc, size_t N>
struct Registry {
    const Desc rows[N];

    // Linear: N is small and this is called off the audio path. nullptr for an id this build does not have.
    template <class Id>
    constexpr const Desc* find(Id id) const {
        for (size_t i = 0; i < N; ++i)
            if (rows[i].id == id) return &rows[i];
        return nullptr;
    }
    static constexpr size_t size() { return N; }
    constexpr const Desc* begin() const { return rows; }
    constexpr const Desc* end() const { return rows + N; }
};

template <class Desc, size_t N>
constexpr bool uniqueIds(const Registry<Desc, N>& r) {
    for (size_t i = 0; i < N; ++i) {
        if (isNone(r.rows[i].id)) return false;
        for (size_t j = i + 1; j < N; ++j)
            if (r.rows[i].id == r.rows[j].id) return false;
    }
    return true;
}

}  // namespace core
