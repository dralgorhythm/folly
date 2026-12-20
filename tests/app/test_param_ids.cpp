// The parameter-id registry (firmware/src/app/ParamIds.h) on the host: every row is in the committed id list (tests/core/ids/params.ids), every knob
// on every page has exactly one id within its unit, and the lock key a row gives is the legacy page * 8 + slot the step lock list and the files store.
// New parameter: add its row at the end of kParamRows with the unit's next index, and append its line to params.ids
// (DBOY_PARAM_IDS_PRINT=1 tests/build/param_ids_test prints every line). check_ids.py fails any edit to a line already on main.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "IdList.h"
#include "app/ParamIds.h"
#include "app/WaveLib.h"
#include "engines/Cathode.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

static std::string line(const ParamRow& r) {
    ParamDesc d;
    paramDesc(r.id, d);
    char b[96];
    snprintf(b, sizeof b, "%u %u %u %u %s", (unsigned)r.id.unit, (unsigned)r.id.index, (unsigned)r.page, (unsigned)r.slot, d.name);
    return b;
}

// One committed line per id: `<Unit>.<index> <name>`, the row's identity name. Page and slot are not part of the id: a knob may move (keys() covers them).
static IdRow idRow(const ParamRow& r) { return IdRow{std::string(paramUnit(r.id.unit)->name) + "." + std::to_string(r.id.index), r.name}; }

// The committed list (tests/core/ids/params.ids; check_ids.py holds it to main's, so lines are only ever appended): every row is in it under its name.
// DBOY_PARAM_IDS_PRINT=1 prints the list this table makes, to append the new lines from.
static void appendOnly() {
    std::vector<IdRow> live;
    for (const ParamRow& r : kParamRows) live.push_back(idRow(r));
    if (getenv("DBOY_PARAM_IDS_PRINT"))
        for (const IdRow& r : live) printf("%s %s\n", r.key.c_str(), r.name.c_str());
    const std::string err = checkIdList(DBOY_PARAM_IDS, live);
    ok(err.empty(), "the committed id list: " + err);
}

// Within a unit the indices are 0, 1, 2 ... with no gap kept for later.
static void denseIndices() {
    for (const ParamUnit& pu : kParamUnits) {
        const UnitId u = pu.id;
        int n = 0, top = -1;
        for (const ParamRow& r : kParamRows)
            if (r.id.unit == u) { ++n; if (r.id.index > top) top = r.id.index; }
        ok(n > 0 && top == n - 1, "unit " + std::to_string(u) + "'s indices run 0.." + std::to_string(n - 1));
    }
}

// Which pages each unit owns today. Every knob that holds a value (its name is not "-") has exactly one row in its unit; no row points at an empty slot.
static void coverage() {
    struct Owner { UnitId u; std::vector<int> pages; };
    std::vector<Owner> owners = {
        {unit::Cathode, {PG_OSC1, PG_OSC2, PG_SUB, PG_FLT1, PG_FLT2, PG_GRIT, PG_AMP, PG_MOD}},
        {unit::SoundGlobal, {PG_GLOB}},
        {unit::Sampler, std::vector<int>(kLanePageIds, kLanePageIds + kLanePages)},
        {unit::FxDelay, {FX_DELAY}}, {unit::FxReverb, {FX_REVERB}}, {unit::FxChorus, {FX_CHORUS}},
        {unit::FxComp, {FX_COMP}}, {unit::FxAmp, {FX_AMP}}, {unit::FxSend, {FX_SENDS}}};
    int owned = 0;
    for (const Owner& o : owners)
        for (int pg : o.pages) {
            const int slots = unitIsFx(o.u) ? fxCount(pg) : kParamsPerPage;
            for (int s = 0; s < kParamsPerPage; ++s) {
                const bool live = s < slots && strcmp(unitIsFx(o.u) ? fxDef(pg, s).name : pageDef(pg).p[s].name, "-") != 0;
                const ParamRow* r = findParamAt(o.u, pg, s);
                const std::string at = "unit " + std::to_string(o.u) + " page " + std::to_string(pg) + " slot " + std::to_string(s);
                ok(live == (r != nullptr), at + (live ? " has an id" : " (empty) has no id"));
                owned += r != nullptr;
            }
        }
    ok(owned == kParamRowCount, "every row belongs to its unit's pages");
}

// The key a row gives is the one lockKey(page, param) gave before the registry, and FX locks keep their two key pages.
static void keys() {
    for (const ParamRow& r : kParamRows) {
        const int k = paramKey(r);
        if (!unitIsFx(r.id.unit)) ok(k == r.page * 8 + r.slot && k == lockKey(r.page, r.slot), "sound key " + line(r));
        else if (r.page == FX_SENDS || r.page == FX_AMP) {
            ok(k == (r.page == FX_SENDS ? PG_FXSEND : PG_FXAMP) * 8 + r.slot, "fx key " + line(r));
            const int fk = fxLockKey(r.page, r.slot);
            ok(fk == -1 || fk == k, "fxLockKey agrees " + line(r));
        } else ok(k == -1, "a shared effect has no lock key " + line(r));
    }
    ok(lockKey(PG_SMP, 0) == 72 && lockKey(PG_SLC, SLC_SLICE) == 97 && lockKey(PG_FXAMP, 7) == 127, "legacy keys pinned");
}

static void descriptors() {
    for (const ParamRow& r : kParamRows) {
        ParamDesc d;
        ok(paramDesc(r.id, d) && d.name && (d.sound != nullptr) != (d.fx != nullptr), "descriptor " + line(r));
        ok(d.lo <= d.def && d.def <= d.hi, "default in range " + line(r));
    }
    ParamDesc d;
    ok(!paramDesc(ParamId{core::kNoUnit, 0}, d) && !findParam(ParamId{unit::Cathode, 255}), "an unknown id has no descriptor");
    ok(paramDesc(ParamId{unit::Cathode, 0}, d) && !strcmp(d.name, "WAVE") && d.page == PG_OSC1, "Cathode 0 is OSC1 WAVE");
}

// CATHODE's C3 table (engines/Cathode.cpp, data the kernels link) is the panel's synth pages knob for knob: same name, range, default, list.
static void cathodeTable() {
    using engines::cathode::kParamDefs;
    ok(engines::cathode::kParams == kSynthPages * kParamsPerPage, "CATHODE has a value per synth knob");
    ok(kParamDefs[0].hi == kWaveMax, "CATHODE's WAVE tops out at app::kWaveMax");
    for (int i = 0; i < engines::cathode::kParams; ++i) {
        const ParamDef& a = pageDef(i / kParamsPerPage).p[i % kParamsPerPage];
        const core::ParamDef& c = kParamDefs[i];
        const std::string at = "CATHODE value " + std::to_string(i) + " (" + a.name + ")";
        ok(strcmp(a.name, c.name) == 0, at + " name");
        ok(a.min == c.lo && a.max == c.hi && a.def == c.def, at + " range and default");
        ok((a.list != nullptr) == (c.list != nullptr), at + " is a list on both");
        if (a.list && c.list) for (int k = 0; k <= a.max - a.min; ++k) ok(strcmp(a.list[k], c.list[k]) == 0, at + " list name");
    }
}

int main() {
    cathodeTable();
    appendOnly();
    denseIndices();
    coverage();
    keys();
    descriptors();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
