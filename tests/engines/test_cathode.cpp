// CATHODE's C3 table on its own (firmware/src/engines/Cathode.cpp): the descriptor rules every engine meets, and paramsOf() serving it. The
// voice behind it is the host's (lean/LeanEngine.cpp); its sound is pinned by the lean goldens and its row by tests/audio/test_engine_lanes.cpp.
#include "Measure.h"
#include "engines/Cathode.h"
#include "engines/Registry.h"

using namespace engines;

int main() {
    EngineDesc d{};   // the table's half of the row: what checkDescriptor reads
    d.id = core::unit::Cathode;
    d.name = "CATHODE";
    d.params = cathode::kParamDefs;
    d.nParams = (uint8_t)cathode::kParams;
    d.pages = cathode::kPages;
    d.nPages = cathode::kPageCount;
    checkDescriptor(d);
    int n = 0;
    CHECK(paramsOf(core::unit::Cathode, &n) == cathode::kParamDefs && n == cathode::kParams);
    CHECK(find(core::unit::Cathode) == nullptr);   // its row is the host's, never a kernel's
    std::printf("cathode: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
