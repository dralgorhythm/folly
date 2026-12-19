// The parameter-id registry (firmware/src/app/ParamIds.h) on the host: the committed id list is append-only (tests/app/param_ids.txt), every knob on
// every page has exactly one id within its unit, and the lock key a row gives is the legacy page * 8 + slot the step lock list and the files store.
// New parameter: add its row at the end of kParamRows with the unit's next index, then
//   DBOY_PARAM_IDS_APPEND=1 tests/build/param_ids_test
// appends it to the committed list. Nothing else may change that file: a changed or missing line fails this test.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "app/ParamIds.h"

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

// The committed list: every line is still a row, unchanged; rows past it fail unless DBOY_PARAM_IDS_APPEND appends them.
static void appendOnly() {
    std::vector<std::string> committed;
    if (FILE* f = fopen(DBOY_PARAM_IDS, "r")) {
        char b[256];
        while (fgets(b, sizeof b, f)) {
            size_t n = strlen(b);
            while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
            if (n && b[0] != '#') committed.push_back(b);
        }
        fclose(f);
    }
    ok(!committed.empty(), "the committed id list " DBOY_PARAM_IDS " is readable");
    std::vector<bool> seen(kParamRowCount, false);
    for (const std::string& c : committed) {
        unsigned u = 0, i = 0;
        if (sscanf(c.c_str(), "%u %u", &u, &i) != 2) { ok(false, "unreadable line: " + c); continue; }
        const ParamRow* r = findParam(ParamId{(UnitId)u, (uint8_t)i});
        ok(r != nullptr, "committed id removed: " + c);
        if (!r) continue;
        seen[r - kParamRows] = true;
        ok(line(*r) == c, "committed id changed: was \"" + c + "\", now \"" + line(*r) + "\"");
    }
    const bool append = getenv("DBOY_PARAM_IDS_APPEND") != nullptr;
    FILE* out = append ? fopen(DBOY_PARAM_IDS, "a") : nullptr;
    for (int k = 0; k < kParamRowCount; ++k) {
        if (seen[k]) continue;
        if (out) { fprintf(out, "%s\n", line(kParamRows[k]).c_str()); printf("appended: %s\n", line(kParamRows[k]).c_str()); }
        else ok(false, "new id not in the committed list (DBOY_PARAM_IDS_APPEND=1 adds it): " + line(kParamRows[k]));
    }
    if (out) fclose(out);
}

// Within a unit the indices are 0, 1, 2 ... with no gap kept for later.
static void denseIndices() {
    for (UnitId u = unit::Cathode; u <= unit::FxSend; ++u) {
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
        {unit::PartGlobal, {PG_GLOB}},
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
    ok(!paramDesc(ParamId{unit::None, 0}, d) && !findParam(ParamId{unit::Cathode, 255}), "an unknown id has no descriptor");
    ok(paramDesc(ParamId{unit::Cathode, 0}, d) && !strcmp(d.name, "WAVE") && d.page == PG_OSC1, "Cathode 0 is OSC1 WAVE");
}

int main() {
    appendOnly();
    denseIndices();
    coverage();
    keys();
    descriptors();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
