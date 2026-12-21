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
#include "fx/FxModels.h"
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
        {unit::FxComp, {FX_COMP}}, {unit::FxAmp, {FX_AMP}}, {unit::FxSend, {FX_SENDS}}, {unit::FxPunch, {FX_PUNCH}}, {unit::FxSlot, {FX_SLOTS}}};
    int owned = 0;
    for (const Owner& o : owners)
        for (int pg : o.pages) {
            const int slots = unitIsFx(o.u) ? fxValueCount(pg) : kParamsPerPage;   // (DELAY and REVERB: + MODEL and CHARACTER, X10)
            for (int s = 0; s < (slots > kParamsPerPage ? slots : kParamsPerPage); ++s) {
                const bool live = s < slots && strcmp(unitIsFx(o.u) ? fxDef(pg, s).name : pageDef(pg).p[s].name, "-") != 0;
                const ParamRow* r = findParamAt(o.u, pg, s);
                const std::string at = "unit " + std::to_string(o.u) + " page " + std::to_string(pg) + " slot " + std::to_string(s);
                ok(live == (r != nullptr), at + (live ? " has an id" : " (empty) has no id"));
                owned += r != nullptr;
            }
        }
    ok(owned == kParamRowCount, "every row belongs to its unit's pages");
}

// The key a row gives is the one lockKey(page, param) gave before the registry; an effect parameter's is its kFxLocks row (X10b part 1).
static void keys() {
    int rows = 0;
    for (const ParamRow& r : kParamRows) {
        const int k = paramKey(r);
        if (!unitIsFx(r.id.unit)) { ok(k == r.page * 8 + r.slot && k == lockKey(r.page, r.slot), "sound key " + line(r)); continue; }
        if (r.id.unit == unit::FxSend && r.id.index < 2) { ok(k == PG_FXSEND * 8 + r.slot, "a COLOUR send keeps its page key " + line(r)); continue; }
        const int row = fxLockRow(r.id);
        ok((row < 0) == !fxRowLockable(r), "lockable rows are in the table " + line(r));
        ok(row < 0 ? k == -1 : (k == kRtFxLock + row && rtFxLock((uint8_t)k) && lockIsFx((uint8_t)k)), "fx key " + line(r));
        if (row >= 0) { ++rows; ok(kFxLocks.view[row] == r.page && kFxLocks.index[row] == r.slot, "the table writes where the row lives " + line(r)); }
        ok(!(paramIsSetup(r.id) && row >= 0), "setup never locks " + line(r));
    }
    ok(rows == kFxLockRows, "every table row is a registry row");
    ok(fxLockRow(ParamId{unit::FxReverb, 0}) < 0 && fxLockRow(ParamId{unit::FxComp, kFxDuckDepth}) >= 0, "REVERB SIZE does not lock; DUCK DEPTH does");
    ok(lockKey(PG_SMP, 0) == 72 && lockKey(PG_SLC, SLC_SLICE) == 97, "legacy keys pinned");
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

// X10: each slot's MODEL and CHARACTER (design 12.1a). CHARACTER's label is the model's; PITCH's INTERVAL shows its stops; SPRING dims MOD;
// a model's default CHARACTER reaches the engine as the row's own number (so the default sound is untouched); MODEL is setup only.
static int rowNamed(const fx::ModelDef* rows, int n, const char* name) {
    for (int i = 0; i < n; ++i) if (!strcmp(rows[i].name, name)) return i;
    return -1;
}
static void models() {
    const int pitch = rowNamed(fx::kDelayModels, fx::kDelayModelCount, "PITCH");
    const int spring = rowNamed(fx::kReverbModels, fx::kReverbModelCount, "SPRING");
    FxSettings fx;
    defaultFx(fx);
    const int plate = rowNamed(fx::kReverbModels, fx::kReverbModelCount, "PLATE");
    ok(fx.delay[kFxModel] == 0 && fx.reverb[kFxModel] == plate, "the default models are DIGITAL and PLATE");
    ok(!strcmp(fxLabel(fx, FX_DELAY, kFxCharacter), "SMEAR") && !strcmp(fxLabel(fx, FX_REVERB, kFxCharacter), "DIFFUSION"), "CHARACTER is labelled by the model");
    ok(!strcmp(fxLabel(fx, FX_DELAY, 1), "TIME"), "a shared knob keeps its own label");
    for (int view : {(int)FX_DELAY, (int)FX_REVERB}) {
        const int n = fxMax(fxDef(view, kFxModel)) + 1;
        ok(n == (view == FX_DELAY ? fx::kDelayModelCount : fx::kReverbModelCount), "MODEL lists every row of the registry");
        for (int m = 0; m < n; ++m) {
            const fx::ModelDef& row = view == FX_DELAY ? fx::kDelayModels[m] : fx::kReverbModels[m];
            setFxModel(fx, view, m);
            const int16_t* v = fxValues(fx, view, 0);
            Text t;
            formatFx(t, fxDef(view, kFxModel), v[kFxModel]);
            ok(t == row.name, std::string("MODEL ") + std::to_string(m) + " reads " + row.name);
            ok(v[kFxCharacter] == fxCharacterDefault(view, m) && fxCharacter01(view, m, v[kFxCharacter]) == row.characterDef,
               std::string(row.name) + ": a model change puts CHARACTER at the row's default, exactly");
        }
    }
    setFxModel(fx, FX_DELAY, pitch);
    Text a, b, c;
    formatFxValue(a, fx, FX_DELAY, kFxCharacter);
    fx.delay[kFxCharacter] = 0;
    formatFxValue(b, fx, FX_DELAY, kFxCharacter);
    fx.delay[kFxCharacter] = 64;
    formatFxValue(c, fx, FX_DELAY, kFxCharacter);
    ok(a == "+12" && b == "-12" && c == "0", std::string("PITCH's INTERVAL shows its stops: ") + a.c_str() + " " + b.c_str() + " " + c.c_str());
    ok(fxCharacter01(FX_DELAY, pitch, 64) == 0.5f, "a stop reaches the engine as its place among the stops");
    setFxModel(fx, FX_REVERB, spring);
    ok(fxIgnored(fx, FX_REVERB, fx::kModKnob) && !fxIgnored(fx, FX_REVERB, 1) && !strcmp(fxDef(FX_REVERB, fx::kModKnob).name, "MOD"), "SPRING dims MOD, and only MOD");
    setFxModel(fx, FX_REVERB, 0);
    ok(!fxIgnored(fx, FX_REVERB, fx::kModKnob), "HALL uses MOD");
    ok(paramIsSetup(ParamId{unit::FxDelay, kFxModel}) && paramIsSetup(ParamId{unit::FxReverb, kFxModel}) && !paramIsSetup(ParamId{unit::FxDelay, kFxCharacter}),
       "MODEL is setup; CHARACTER is played");
    for (const ParamRow& r : kParamRows)
        if (paramIsSetup(r.id)) ok(paramKey(r) == -1, "a setup parameter has no lock key " + line(r));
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
    models();
    descriptors();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
