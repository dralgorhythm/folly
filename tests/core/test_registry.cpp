// core/Id.h, core/ParamId.h, core/Registry.h and tests/core/IdList.h: lookup by id, uniqueness, and a registry held to
// its committed id list (the C++ half of the append-only check; check_ids.py is the history half).
#include <string>

#include "Check.h"
#include "IdList.h"
#include "core/Registry.h"

using namespace core;

constexpr UnitId kCathode = 1, kDrum = 3, kSample = 4, kRetiredPluck = 2;   // stand-ins for unit:: ids
struct Desc {
    UnitId id;
    const char* name;
    int bytes;
};
constexpr Registry<Desc, 3> kUnits{{{kDrum, "drum", 64}, {kCathode, "cathode", 900}, {kSample, "sample", 128}}};
static_assert(uniqueIds(kUnits), "the registry check every Registry.cpp makes");

struct PDesc {
    ParamId id;
    const char* name;
};
constexpr Registry<PDesc, 2> kParams{{{{kCathode, 0}, "cutoff"}, {{kCathode, 1}, "res"}}};
static_assert(uniqueIds(kParams), "params are keyed by (unit, index)");

static const std::string kFixture = DBOY_CORE_FIXTURES "/example.ids";

int main() {
    const Desc* drum = kUnits.find(kDrum);
    ok(drum != nullptr && drum->bytes == 64, "find by id, not position");
    ok(kUnits.find(kNoUnit) == nullptr, "kNoUnit is never found");
    ok(kUnits.find(kRetiredPluck) == nullptr,
       "an id this build lacks is not found (the caller plays a silent placeholder)");
    ok(kUnits.size() == 3, "size");
    int n = 0;
    for (const Desc& d : kUnits) n += d.id;
    ok(n == 8, "range-for over rows");
    const PDesc* res = kParams.find(ParamId{kCathode, 1});
    ok(res != nullptr && std::string(res->name) == "res", "find a param by (unit, index)");
    ok(ParamId{kCathode, 2}.pad == 0, "a ParamId's padding is zeroed");
    ok(kParams.find(ParamId{kDrum, 1}) == nullptr, "same index, other unit: a different param");

    constexpr Registry<Desc, 2> dup{{{1, "a", 0}, {1, "b", 0}}};
    ok(!uniqueIds(dup), "a shared id fails");
    constexpr Registry<Desc, 1> none{{{kNoUnit, "none", 0}}};
    ok(!uniqueIds(none), "kNoUnit is not a unit");
    constexpr Registry<PDesc, 2> pdup{{{{1, 0}, "a"}, {{1, 0}, "b"}}};
    ok(!uniqueIds(pdup), "a shared (unit, index) fails");
    constexpr Registry<PDesc, 1> pnone{{{{kNoUnit, 0}, "a"}}};
    ok(!uniqueIds(pnone), "a param of no unit fails");

    ok(checkIdList(kFixture, {{"Cathode.0", "cutoff"}, {"Cathode.2", "drive"}}) == "",
       "live rows in the list pass; Cathode.1 is retired");
    ok(checkIdList(kFixture, {{"Cathode.3", "tone"}}) != "", "a row not yet in the list fails: append it");
    ok(checkIdList(kFixture, {{"Cathode.1", "reso"}}) != "",
       "a row whose name differs from the list fails (renumbered or reused)");
    ok(checkIdList(kFixture, {{"Cathode.0", "cutoff"}, {"Cathode.0", "cutoff"}}) != "", "two rows with one key fail");
    ok(checkIdList(kFixture + ".missing", {}) != "", "a registry with no committed list fails");
    return done();
}
