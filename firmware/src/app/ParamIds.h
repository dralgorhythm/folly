#ifndef __APP_PARAM_IDS_H
#define __APP_PARAM_IDS_H

// The parameter-id registry: every synth, sampler and FX parameter named by the unit that owns it and an index that only ever grows inside that unit
// (architecture contract §0, issue #123). A file, a lock, a route, a preset, a card, a MIDI map or the web schema names a parameter by its ParamId, never
// by where it sits on a page today. Ids are append-only: a new parameter is a new row at the end of its unit with the unit's next index; a row is never
// removed, renumbered or pointed at another knob (tests/app/test_param_ids.cpp checks the committed list, tests/app/golden/param_ids.txt). No reserved
// ranges: a unit's indices are 0, 1, 2 ... with no gaps kept for later.
//
// A row says where the parameter lives today (page and slot). The descriptor, its name, range, unit and default, is NOT copied here: paramDesc() reads
// it from the page tables in Params.cpp and FxParams.cpp, so each fact has one home.
//
// Phase A: locks are still stored by the legacy key page * 8 + slot (lockKey below), so sampler lanes' MOD and GRIT rows share their key with Cathode's:
// the storage (a lane's pages, a part's pages) says whose value it is. Included by app/Params.h after its page enums; include either.
#include "app/Params.h"

namespace app {

// TODO(S00): UnitId and the unit:: list move to core/Id.h, ParamId to core/ParamId.h (one allocation home, unique across every kind). Same values.
using UnitId = uint16_t;
struct ParamId {
    UnitId unit;
    uint8_t index;
};
constexpr bool operator==(ParamId a, ParamId b) { return a.unit == b.unit && a.index == b.index; }

namespace unit {
// Append-only, never reused; 0 is "none". Named for the unit, not today's structure: Cathode and Sampler keep these ids as engine rows after the cutover.
constexpr UnitId None = 0;
constexpr UnitId Cathode = 1;      // the synth part's sound pages (OSC1 .. MOD)
constexpr UnitId PartGlobal = 2;   // a part's GLOBAL page (synth or sampler)
constexpr UnitId Sampler = 3;      // a sampler lane's pages (SMP, SFLT, SAMP, MOD, GRIT, SLC, LOOP)
constexpr UnitId FxDelay = 4;
constexpr UnitId FxReverb = 5;
constexpr UnitId FxChorus = 6;
constexpr UnitId FxComp = 7;
constexpr UnitId FxAmp = 8;        // per part
constexpr UnitId FxSend = 9;       // per part: DELAY, REVERB, CHORUS
}  // namespace unit

// FX units' rows name an FxView as their page; every other unit's rows name a PageId.
constexpr bool unitIsFx(UnitId u) { return u >= unit::FxDelay && u <= unit::FxSend; }

struct ParamRow {
    ParamId id;
    uint8_t page;   // PageId, or FxView for an FX unit
    uint8_t slot;   // the knob on that page, 0..7
};

// ---- the committed id list: append at the end, never edit a row
#define R(u, i, pg, s) ParamRow{ParamId{u, i}, pg, s}
inline constexpr ParamRow kParamRows[] = {
    // unit::Cathode
    R(unit::Cathode, 0, PG_OSC1, 0), R(unit::Cathode, 1, PG_OSC1, 1), R(unit::Cathode, 2, PG_OSC1, 2), R(unit::Cathode, 3, PG_OSC1, 3),
    R(unit::Cathode, 4, PG_OSC1, 4), R(unit::Cathode, 5, PG_OSC1, 5), R(unit::Cathode, 6, PG_OSC1, 6), R(unit::Cathode, 7, PG_OSC2, 0),
    R(unit::Cathode, 8, PG_OSC2, 1), R(unit::Cathode, 9, PG_OSC2, 2), R(unit::Cathode, 10, PG_OSC2, 3), R(unit::Cathode, 11, PG_OSC2, 4),
    R(unit::Cathode, 12, PG_OSC2, 5), R(unit::Cathode, 13, PG_OSC2, 6), R(unit::Cathode, 14, PG_OSC2, 7), R(unit::Cathode, 15, PG_SUB, 0),
    R(unit::Cathode, 16, PG_SUB, 1), R(unit::Cathode, 17, PG_SUB, 2), R(unit::Cathode, 18, PG_SUB, 3), R(unit::Cathode, 19, PG_SUB, 4),
    R(unit::Cathode, 20, PG_SUB, 5), R(unit::Cathode, 21, PG_SUB, 6), R(unit::Cathode, 22, PG_SUB, 7), R(unit::Cathode, 23, PG_FLT1, 0),
    R(unit::Cathode, 24, PG_FLT1, 1), R(unit::Cathode, 25, PG_FLT1, 2), R(unit::Cathode, 26, PG_FLT1, 3), R(unit::Cathode, 27, PG_FLT1, 4),
    R(unit::Cathode, 28, PG_FLT1, 5), R(unit::Cathode, 29, PG_FLT1, 6), R(unit::Cathode, 30, PG_FLT1, 7), R(unit::Cathode, 31, PG_FLT2, 0),
    R(unit::Cathode, 32, PG_FLT2, 1), R(unit::Cathode, 33, PG_FLT2, 2), R(unit::Cathode, 34, PG_FLT2, 3), R(unit::Cathode, 35, PG_FLT2, 4),
    R(unit::Cathode, 36, PG_FLT2, 5), R(unit::Cathode, 37, PG_FLT2, 6), R(unit::Cathode, 38, PG_FLT2, 7), R(unit::Cathode, 39, PG_GRIT, 0),
    R(unit::Cathode, 40, PG_GRIT, 1), R(unit::Cathode, 41, PG_GRIT, 2), R(unit::Cathode, 42, PG_GRIT, 3), R(unit::Cathode, 43, PG_GRIT, 4),
    R(unit::Cathode, 44, PG_GRIT, 5), R(unit::Cathode, 45, PG_GRIT, 6), R(unit::Cathode, 46, PG_GRIT, 7), R(unit::Cathode, 47, PG_AMP, 0),
    R(unit::Cathode, 48, PG_AMP, 1), R(unit::Cathode, 49, PG_AMP, 2), R(unit::Cathode, 50, PG_AMP, 3), R(unit::Cathode, 51, PG_AMP, 4),
    R(unit::Cathode, 52, PG_AMP, 5), R(unit::Cathode, 53, PG_AMP, 6), R(unit::Cathode, 54, PG_AMP, 7), R(unit::Cathode, 55, PG_MOD, 0),
    R(unit::Cathode, 56, PG_MOD, 1), R(unit::Cathode, 57, PG_MOD, 2), R(unit::Cathode, 58, PG_MOD, 3), R(unit::Cathode, 59, PG_MOD, 4),
    R(unit::Cathode, 60, PG_MOD, 5), R(unit::Cathode, 61, PG_MOD, 6), R(unit::Cathode, 62, PG_MOD, 7),
    // unit::PartGlobal
    R(unit::PartGlobal, 0, PG_GLOB, 0), R(unit::PartGlobal, 1, PG_GLOB, 1), R(unit::PartGlobal, 2, PG_GLOB, 2), R(unit::PartGlobal, 3, PG_GLOB, 3),
    R(unit::PartGlobal, 4, PG_GLOB, 4), R(unit::PartGlobal, 5, PG_GLOB, 5),
    // unit::Sampler
    R(unit::Sampler, 0, PG_SMP, 0), R(unit::Sampler, 1, PG_SMP, 1), R(unit::Sampler, 2, PG_SMP, 2), R(unit::Sampler, 3, PG_SMP, 3),
    R(unit::Sampler, 4, PG_SMP, 4), R(unit::Sampler, 5, PG_SMP, 5), R(unit::Sampler, 6, PG_SMP, 6), R(unit::Sampler, 7, PG_SMP, 7),
    R(unit::Sampler, 8, PG_SFLT, 0), R(unit::Sampler, 9, PG_SFLT, 1), R(unit::Sampler, 10, PG_SFLT, 2), R(unit::Sampler, 11, PG_SFLT, 3),
    R(unit::Sampler, 12, PG_SFLT, 4), R(unit::Sampler, 13, PG_SFLT, 5), R(unit::Sampler, 14, PG_SAMP, 0), R(unit::Sampler, 15, PG_SAMP, 1),
    R(unit::Sampler, 16, PG_SAMP, 2), R(unit::Sampler, 17, PG_SAMP, 3), R(unit::Sampler, 18, PG_SAMP, 4), R(unit::Sampler, 19, PG_SAMP, 5),
    R(unit::Sampler, 20, PG_SAMP, 6), R(unit::Sampler, 21, PG_SAMP, 7), R(unit::Sampler, 22, PG_MOD, 0), R(unit::Sampler, 23, PG_MOD, 1),
    R(unit::Sampler, 24, PG_MOD, 2), R(unit::Sampler, 25, PG_MOD, 3), R(unit::Sampler, 26, PG_MOD, 4), R(unit::Sampler, 27, PG_MOD, 5),
    R(unit::Sampler, 28, PG_MOD, 6), R(unit::Sampler, 29, PG_MOD, 7), R(unit::Sampler, 30, PG_GRIT, 0), R(unit::Sampler, 31, PG_GRIT, 1),
    R(unit::Sampler, 32, PG_GRIT, 2), R(unit::Sampler, 33, PG_GRIT, 3), R(unit::Sampler, 34, PG_GRIT, 4), R(unit::Sampler, 35, PG_GRIT, 5),
    R(unit::Sampler, 36, PG_GRIT, 6), R(unit::Sampler, 37, PG_GRIT, 7), R(unit::Sampler, 38, PG_SLC, 0), R(unit::Sampler, 39, PG_SLC, 1),
    R(unit::Sampler, 40, PG_SLC, 2), R(unit::Sampler, 41, PG_SLC, 3), R(unit::Sampler, 42, PG_SLC, 4), R(unit::Sampler, 43, PG_SLC, 5),
    R(unit::Sampler, 44, PG_SLC, 6), R(unit::Sampler, 45, PG_SLC, 7), R(unit::Sampler, 46, PG_LOOP, 0), R(unit::Sampler, 47, PG_LOOP, 1),
    R(unit::Sampler, 48, PG_LOOP, 2), R(unit::Sampler, 49, PG_LOOP, 3), R(unit::Sampler, 50, PG_LOOP, 4), R(unit::Sampler, 51, PG_LOOP, 5),
    R(unit::Sampler, 52, PG_LOOP, 6),
    // unit::FxDelay
    R(unit::FxDelay, 0, FX_DELAY, 0), R(unit::FxDelay, 1, FX_DELAY, 1), R(unit::FxDelay, 2, FX_DELAY, 2), R(unit::FxDelay, 3, FX_DELAY, 3),
    R(unit::FxDelay, 4, FX_DELAY, 4), R(unit::FxDelay, 5, FX_DELAY, 5), R(unit::FxDelay, 6, FX_DELAY, 6), R(unit::FxDelay, 7, FX_DELAY, 7),
    // unit::FxReverb
    R(unit::FxReverb, 0, FX_REVERB, 0), R(unit::FxReverb, 1, FX_REVERB, 1), R(unit::FxReverb, 2, FX_REVERB, 2), R(unit::FxReverb, 3, FX_REVERB, 3),
    R(unit::FxReverb, 4, FX_REVERB, 4), R(unit::FxReverb, 5, FX_REVERB, 5), R(unit::FxReverb, 6, FX_REVERB, 6), R(unit::FxReverb, 7, FX_REVERB, 7),
    // unit::FxChorus
    R(unit::FxChorus, 0, FX_CHORUS, 0), R(unit::FxChorus, 1, FX_CHORUS, 1), R(unit::FxChorus, 2, FX_CHORUS, 2), R(unit::FxChorus, 3, FX_CHORUS, 3),
    R(unit::FxChorus, 4, FX_CHORUS, 4), R(unit::FxChorus, 5, FX_CHORUS, 5), R(unit::FxChorus, 6, FX_CHORUS, 6), R(unit::FxChorus, 7, FX_CHORUS, 7),
    // unit::FxComp
    R(unit::FxComp, 0, FX_COMP, 0), R(unit::FxComp, 1, FX_COMP, 1), R(unit::FxComp, 2, FX_COMP, 2), R(unit::FxComp, 3, FX_COMP, 3),
    R(unit::FxComp, 4, FX_COMP, 4), R(unit::FxComp, 5, FX_COMP, 5), R(unit::FxComp, 6, FX_COMP, 6), R(unit::FxComp, 7, FX_COMP, 7),
    // unit::FxAmp
    R(unit::FxAmp, 0, FX_AMP, 0), R(unit::FxAmp, 1, FX_AMP, 1), R(unit::FxAmp, 2, FX_AMP, 2), R(unit::FxAmp, 3, FX_AMP, 3),
    R(unit::FxAmp, 4, FX_AMP, 4), R(unit::FxAmp, 5, FX_AMP, 5), R(unit::FxAmp, 6, FX_AMP, 6), R(unit::FxAmp, 7, FX_AMP, 7),
    // unit::FxSend
    R(unit::FxSend, 0, FX_SENDS, 0), R(unit::FxSend, 1, FX_SENDS, 1), R(unit::FxSend, 2, FX_SENDS, 2)
};
#undef R
constexpr int kParamRowCount = (int)(sizeof(kParamRows) / sizeof(kParamRows[0]));

namespace detail {
constexpr bool paramRowsUnique() {
    for (int i = 0; i < kParamRowCount; ++i)
        for (int j = i + 1; j < kParamRowCount; ++j) {
            const ParamRow& a = kParamRows[i];
            const ParamRow& b = kParamRows[j];
            if (a.id == b.id) return false;                                                  // one id, one parameter
            if (a.id.unit == b.id.unit && a.page == b.page && a.slot == b.slot) return false;   // one knob, one id within its unit
        }
    return true;
}
constexpr bool paramRowsInRange() {
    for (int i = 0; i < kParamRowCount; ++i) {
        const ParamRow& r = kParamRows[i];
        if (r.id.unit == unit::None || r.slot >= kParamsPerPage) return false;
        if (unitIsFx(r.id.unit) ? r.page >= FX_VIEWS : r.page >= PG_COUNT) return false;
    }
    return true;
}
}  // namespace detail
static_assert(detail::paramRowsUnique(), "a ParamId or a knob appears twice in kParamRows");
static_assert(detail::paramRowsInRange(), "a kParamRows row names no unit, page or slot");

// ---- lock keys (phase A): a key packs page and slot (page * 8 + slot), the C version of the mockup's "PAGE:i" strings; the step's lock list and the
// project file store it. lockKey(page, param) is the shim the call sites keep until the cutover; paramKey(row) is the same key from the registry.
inline uint8_t lockKey(int page, int param) { return (uint8_t)(page * kParamsPerPage + param); }
inline int lockPage(uint8_t key) { return key / kParamsPerPage; }
inline int lockParam(uint8_t key) { return key % kParamsPerPage; }
inline bool lockIsFx(uint8_t key) { return lockPage(key) >= PG_COUNT; }
inline bool fxLockableParam(int page, int param) { return page == PG_FXSEND ? param >= 0 && param < 3 : page == PG_FXAMP && param != 0 && param != 6 && param >= 0 && param < 8; }
// The lock key of a knob on the FX screen (-1: not lockable): SENDS view knobs 0-2, AMP view knobs except MODEL and CAB.
inline int fxLockKey(int view, int param) {
    if (view == FX_SENDS) return fxLockableParam(PG_FXSEND, param) ? lockKey(PG_FXSEND, param) : -1;
    if (view == FX_AMP) return fxLockableParam(PG_FXAMP, param) ? lockKey(PG_FXAMP, param) : -1;
    return -1;
}
// Where a lock of this parameter is stored (-1: the shared effects, which a step cannot lock). FX AMP's MODEL and CAB have a key but are not lockable.
inline int paramKey(const ParamRow& r) {
    if (!unitIsFx(r.id.unit)) return lockKey(r.page, r.slot);
    if (r.page == FX_SENDS) return lockKey(PG_FXSEND, r.slot);
    if (r.page == FX_AMP) return lockKey(PG_FXAMP, r.slot);
    return -1;
}

// ---- lookup (off the audio path: linear)
const ParamRow* findParam(ParamId id);                     // null: this build has no such parameter
const ParamRow* findParamAt(UnitId u, int page, int slot);   // the row of a knob, for its owner

// The descriptor, read from the page tables. lo/hi/def are the stored number's (an FX knob: 0..127, or a list's index). Exactly one of sound / fx is set.
struct ParamDesc {
    ParamId id;
    const char* name;
    int16_t lo, hi, def;
    uint8_t page, slot;
    const ParamDef* sound;     // a sound page's row (its Unit, list)
    const FxParamDef* fx;      // an FX view's row (its FxUnit, curve, list)
};
bool paramDesc(ParamId id, ParamDesc& out);   // false: no such parameter

}  // namespace app

#endif
