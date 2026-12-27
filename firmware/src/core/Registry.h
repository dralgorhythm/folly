// One constexpr table per kind of unit. A row is a descriptor with an `id` (core::UnitId or core::ParamId); each
// registry's .cpp static_asserts uniqueIds(...). Committed id lists tests/core/ids/*.ids (`<key> <name>` lines) are
// append-only, held by tests/core/check_ids.py; a registry's test holds its live rows to its list with
// tests/core/IdList.h.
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

    // A linear search: not for the audio path. nullptr for an id this build lacks.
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

}   // namespace core
