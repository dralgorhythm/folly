#ifndef __APP_PARAM_IDS_H
#define __APP_PARAM_IDS_H

// The parameter-id registry: every synth, sampler and FX parameter named by the unit that owns it and an index that only ever grows inside that unit
// (architecture contract §0, issue #123). A file, a lock, a route, a preset, a card, a MIDI map or the web schema names a parameter by its ParamId, never
// by where it sits on a page today. Ids are append-only: a new parameter is a new row at the end of its unit with the unit's next index; a row is never
// removed, renumbered or pointed at another knob. The committed list, tests/core/ids/params.ids, is one `<Unit>.<index> <name>` line per row: append
// the new row's line there too (check_ids.py holds that file to main's, tests/app/test_param_ids.cpp holds this table to it). No reserved ranges: a
// unit's indices are 0, 1, 2 ... with no gaps kept for later.
//
// A row says where the parameter lives today (page and slot, free to move) and its identity name (frozen). The descriptor, its label, range, unit and
// default, is NOT copied here: paramDesc() reads it from the page tables in Params.cpp and FxParams.cpp, so each fact has one home.
//
// Phase A: locks are still stored by the legacy key page * 8 + slot (lockKey below), so sampler lanes' MOD and GRIT rows share their key with the
// retired Cathode rows: the storage (a lane's pages, a part's pages) says whose value it is. Included by app/Params.h after its page enums; include either.
#include "app/Params.h"
#include "core/ParamId.h"

namespace app {

using core::ParamId;
using core::UnitId;
namespace unit = core::unit;   // the one allocation home for unit ids: core/Id.h

// The units that own parameters. Unit ids are not a range (the unit:: list is shared by every kind), so what a unit is lives here as data.
struct ParamUnit {
    UnitId id;
    const char* name;   // the key prefix in the committed list: <name>.<index>
    bool fx;            // its rows name an FxView as their page; every other unit's rows name a PageId
};
inline constexpr ParamUnit kParamUnits[] = {
    {unit::Cathode, "Cathode", false}, {unit::SoundGlobal, "SoundGlobal", false}, {unit::Sampler, "Sampler", false},
    {unit::FxDelay, "FxDelay", true}, {unit::FxReverb, "FxReverb", true}, {unit::FxChorus, "FxChorus", true},
    {unit::FxComp, "FxComp", true}, {unit::FxAmp, "FxAmp", true}, {unit::FxSend, "FxSend", true},
    {unit::FxPunch, "FxPunch", true}, {unit::FxSlot, "FxSlot", true},
};
constexpr const ParamUnit* paramUnit(UnitId u) {
    for (const ParamUnit& p : kParamUnits) if (p.id == u) return &p;
    return nullptr;
}
constexpr bool unitIsFx(UnitId u) { return paramUnit(u) && paramUnit(u)->fx; }

// What a row is, beyond where it lives. Setup (design 12.1a): set on its face and stored with the project, never under TEMP, a card or a lock.
enum RowFlag : uint8_t { kRowSetup = 1 };

struct ParamRow {
    ParamId id;
    uint8_t page;       // PageId, or FxView for an FX unit: where the knob is today, free to move
    uint8_t slot;       // the knob on that page, 0..7 (an FX unit: the value's index in its view, 8 and up holding no knob there yet)
    const char* name;   // its identity name, one token, frozen with the id (made from the page and label at the start; a relabel leaves it)
    uint8_t flags = 0;  // RowFlag
};

// ---- the committed id list: append at the end, never edit a row
#define R(u, i, pg, s, name) ParamRow{ParamId{u, i}, pg, s, name}
#define RS(u, i, pg, s, name) ParamRow{ParamId{u, i}, pg, s, name, kRowSetup}
inline constexpr ParamRow kParamRows[] = {
    // unit::Cathode: retired with the engine (N-C5 #368). The ids are kept and never reused (append only): a file from before names them, and
    // its CATHODE lanes load as PRISM inits, so nothing reads these values any more
    R(unit::Cathode, 0, PG_OSC1, 0, "OSC1.WAVE"),
    R(unit::Cathode, 1, PG_OSC1, 1, "OSC1.PD_SHAPE"),
    R(unit::Cathode, 2, PG_OSC1, 2, "OSC1.PD_AMT"),
    R(unit::Cathode, 3, PG_OSC1, 3, "OSC1.OCT"),
    R(unit::Cathode, 4, PG_OSC1, 4, "OSC1.SEMI"),
    R(unit::Cathode, 5, PG_OSC1, 5, "OSC1.FINE"),
    R(unit::Cathode, 6, PG_OSC1, 6, "OSC1.LEVEL"),
    R(unit::Cathode, 7, PG_OSC2, 0, "OSC2.WAVE"),
    R(unit::Cathode, 8, PG_OSC2, 1, "OSC2.PD_SHAPE"),
    R(unit::Cathode, 9, PG_OSC2, 2, "OSC2.PD_AMT"),
    R(unit::Cathode, 10, PG_OSC2, 3, "OSC2.OCT"),
    R(unit::Cathode, 11, PG_OSC2, 4, "OSC2.SEMI"),
    R(unit::Cathode, 12, PG_OSC2, 5, "OSC2.FINE"),
    R(unit::Cathode, 13, PG_OSC2, 6, "OSC2.LEVEL"),
    R(unit::Cathode, 14, PG_OSC2, 7, "OSC2.SYNC"),
    R(unit::Cathode, 15, PG_SUB, 0, "SUB.SUB_LVL"),
    R(unit::Cathode, 16, PG_SUB, 1, "SUB.SUB_OCT"),
    R(unit::Cathode, 17, PG_SUB, 2, "SUB.NOISE"),
    R(unit::Cathode, 18, PG_SUB, 3, "SUB.RING"),
    R(unit::Cathode, 19, PG_SUB, 4, "SUB.UNISON"),
    R(unit::Cathode, 20, PG_SUB, 5, "SUB.UNI_DET"),
    R(unit::Cathode, 21, PG_SUB, 6, "SUB.UNI_BLND"),
    R(unit::Cathode, 22, PG_SUB, 7, "SUB.WIDTH"),
    R(unit::Cathode, 23, PG_FLT1, 0, "FLT1.MODEL"),
    R(unit::Cathode, 24, PG_FLT1, 1, "FLT1.CUTOFF"),
    R(unit::Cathode, 25, PG_FLT1, 2, "FLT1.RESO"),
    R(unit::Cathode, 26, PG_FLT1, 3, "FLT1.DRIVE"),
    R(unit::Cathode, 27, PG_FLT1, 4, "FLT1.KEYTRK"),
    R(unit::Cathode, 28, PG_FLT1, 5, "FLT1.ENV_AMT"),
    R(unit::Cathode, 29, PG_FLT1, 6, "FLT1.HPF"),
    R(unit::Cathode, 30, PG_FLT1, 7, "FLT1.MIX_F1/F2"),
    R(unit::Cathode, 31, PG_FLT2, 0, "FLT2.MODEL"),
    R(unit::Cathode, 32, PG_FLT2, 1, "FLT2.CUTOFF"),
    R(unit::Cathode, 33, PG_FLT2, 2, "FLT2.RESO"),
    R(unit::Cathode, 34, PG_FLT2, 3, "FLT2.DRIVE"),
    R(unit::Cathode, 35, PG_FLT2, 4, "FLT2.ROUTE"),
    R(unit::Cathode, 36, PG_FLT2, 5, "FLT2.ACTIVE"),
    R(unit::Cathode, 37, PG_FLT2, 6, "FLT2.KEYTRK"),
    R(unit::Cathode, 38, PG_FLT2, 7, "FLT2.ENV_AMT"),
    R(unit::Cathode, 39, PG_GRIT, 0, "GRIT.BITS"),
    R(unit::Cathode, 40, PG_GRIT, 1, "GRIT.COMPAND"),
    R(unit::Cathode, 41, PG_GRIT, 2, "GRIT.RATE"),
    R(unit::Cathode, 42, PG_GRIT, 3, "GRIT.DRIFT"),
    R(unit::Cathode, 43, PG_GRIT, 4, "GRIT.LOOP_ERR"),
    R(unit::Cathode, 44, PG_GRIT, 5, "GRIT.WOW"),
    R(unit::Cathode, 45, PG_GRIT, 6, "GRIT.CLIP"),
    R(unit::Cathode, 46, PG_GRIT, 7, "GRIT.MIX"),
    R(unit::Cathode, 47, PG_AMP, 0, "AMP.ATTACK"),
    R(unit::Cathode, 48, PG_AMP, 1, "AMP.DECAY"),
    R(unit::Cathode, 49, PG_AMP, 2, "AMP.SUSTAIN"),
    R(unit::Cathode, 50, PG_AMP, 3, "AMP.RELEASE"),
    R(unit::Cathode, 51, PG_AMP, 4, "AMP.VEL_SENS"),
    R(unit::Cathode, 52, PG_AMP, 5, "AMP.LEVEL"),
    R(unit::Cathode, 53, PG_AMP, 6, "AMP.PAN"),
    R(unit::Cathode, 54, PG_AMP, 7, "AMP.VEL>ATK"),
    R(unit::Cathode, 55, PG_MOD, 0, "MOD.LFO_RATE"),
    R(unit::Cathode, 56, PG_MOD, 1, "MOD.LFO_DEPTH"),
    R(unit::Cathode, 57, PG_MOD, 2, "MOD.LFO_DEST"),
    R(unit::Cathode, 58, PG_MOD, 3, "MOD.LFO_SHAPE"),
    R(unit::Cathode, 59, PG_MOD, 4, "MOD.ENV>PD"),
    R(unit::Cathode, 60, PG_MOD, 5, "MOD.ENV_AMT+"),
    R(unit::Cathode, 61, PG_MOD, 6, "MOD.MOD_WHL"),
    R(unit::Cathode, 62, PG_MOD, 7, "MOD.AFTERT"),
    // unit::SoundGlobal
    R(unit::SoundGlobal, 0, PG_GLOB, 0, "GLOB.MASTER"),
    R(unit::SoundGlobal, 1, PG_GLOB, 1, "GLOB.BEND_RNG"),
    R(unit::SoundGlobal, 2, PG_GLOB, 2, "GLOB.MIDI_CH"),
    R(unit::SoundGlobal, 3, PG_GLOB, 3, "GLOB.TUNE"),
    R(unit::SoundGlobal, 4, PG_GLOB, 4, "GLOB.CLOCK"),
    R(unit::SoundGlobal, 5, PG_GLOB, 5, "GLOB.PREVIEW"),
    // unit::Sampler
    R(unit::Sampler, 0, PG_SMP, 0, "SMP.SAMPLE"),
    R(unit::Sampler, 1, PG_SMP, 1, "SMP.START"),
    R(unit::Sampler, 2, PG_SMP, 2, "SMP.END"),
    R(unit::Sampler, 3, PG_SMP, 3, "SMP.PLAY"),
    R(unit::Sampler, 4, PG_SMP, 4, "SMP.PITCH"),
    R(unit::Sampler, 5, PG_SMP, 5, "SMP.FINE"),
    R(unit::Sampler, 6, PG_SMP, 6, "SMP.REVERSE"),
    R(unit::Sampler, 7, PG_SMP, 7, "SMP.LEVEL"),
    R(unit::Sampler, 8, PG_SFLT, 0, "SFLT.MODEL"),
    R(unit::Sampler, 9, PG_SFLT, 1, "SFLT.CUTOFF"),
    R(unit::Sampler, 10, PG_SFLT, 2, "SFLT.RESO"),
    R(unit::Sampler, 11, PG_SFLT, 3, "SFLT.DRIVE"),
    R(unit::Sampler, 12, PG_SFLT, 4, "SFLT.ENV_AMT"),
    R(unit::Sampler, 13, PG_SFLT, 5, "SFLT.HPF"),
    R(unit::Sampler, 14, PG_SAMP, 0, "SAMP.ATTACK"),
    R(unit::Sampler, 15, PG_SAMP, 1, "SAMP.DECAY"),
    R(unit::Sampler, 16, PG_SAMP, 2, "SAMP.SUSTAIN"),
    R(unit::Sampler, 17, PG_SAMP, 3, "SAMP.RELEASE"),
    R(unit::Sampler, 18, PG_SAMP, 4, "SAMP.VEL_SENS"),
    R(unit::Sampler, 19, PG_SAMP, 5, "SAMP.LEVEL"),
    R(unit::Sampler, 20, PG_SAMP, 6, "SAMP.PAN"),
    R(unit::Sampler, 21, PG_SAMP, 7, "SAMP.CHOKE"),
    R(unit::Sampler, 22, PG_MOD, 0, "MOD.LFO_RATE"),
    R(unit::Sampler, 23, PG_MOD, 1, "MOD.LFO_DEPTH"),
    R(unit::Sampler, 24, PG_MOD, 2, "MOD.LFO_DEST"),
    R(unit::Sampler, 25, PG_MOD, 3, "MOD.LFO_SHAPE"),
    R(unit::Sampler, 26, PG_MOD, 4, "MOD.ENV>PD"),
    R(unit::Sampler, 27, PG_MOD, 5, "MOD.ENV_AMT+"),
    R(unit::Sampler, 28, PG_MOD, 6, "MOD.MOD_WHL"),
    R(unit::Sampler, 29, PG_MOD, 7, "MOD.AFTERT"),
    R(unit::Sampler, 30, PG_GRIT, 0, "GRIT.BITS"),
    R(unit::Sampler, 31, PG_GRIT, 1, "GRIT.COMPAND"),
    R(unit::Sampler, 32, PG_GRIT, 2, "GRIT.RATE"),
    R(unit::Sampler, 33, PG_GRIT, 3, "GRIT.DRIFT"),
    R(unit::Sampler, 34, PG_GRIT, 4, "GRIT.LOOP_ERR"),
    R(unit::Sampler, 35, PG_GRIT, 5, "GRIT.WOW"),
    R(unit::Sampler, 36, PG_GRIT, 6, "GRIT.CLIP"),
    R(unit::Sampler, 37, PG_GRIT, 7, "GRIT.MIX"),
    R(unit::Sampler, 38, PG_SLC, 0, "SLC.MODE"),
    R(unit::Sampler, 39, PG_SLC, 1, "SLC.SLICE"),
    R(unit::Sampler, 40, PG_SLC, 2, "SLC.RANDOM"),
    R(unit::Sampler, 41, PG_SLC, 3, "SLC.BEATS"),
    R(unit::Sampler, 42, PG_SLC, 4, "SLC.FIT"),
    R(unit::Sampler, 43, PG_SLC, 5, "SLC.RND_REV"),
    R(unit::Sampler, 44, PG_SLC, 6, "SLC.SENS"),
    R(unit::Sampler, 45, PG_SLC, 7, "SLC.GRID"),
    R(unit::Sampler, 46, PG_LOOP, 0, "LOOP.AUTO"),
    R(unit::Sampler, 47, PG_LOOP, 1, "LOOP.XFADE"),
    R(unit::Sampler, 48, PG_LOOP, 2, "LOOP.UNIT"),
    R(unit::Sampler, 49, PG_LOOP, 3, "LOOP.CURVE"),
    R(unit::Sampler, 50, PG_LOOP, 4, "LOOP.S_FINE"),
    R(unit::Sampler, 51, PG_LOOP, 5, "LOOP.E_FINE"),
    R(unit::Sampler, 52, PG_LOOP, 6, "LOOP.SEARCH"),
    R(unit::Sampler, 53, PG_LOOP, 7, "LOOP.IN"),
    // unit::FxDelay
    R(unit::FxDelay, 0, FX_DELAY, 0, "DELAY.MODE"),
    R(unit::FxDelay, 1, FX_DELAY, 1, "DELAY.TIME"),
    R(unit::FxDelay, 2, FX_DELAY, 2, "DELAY.FEEDBACK"),
    R(unit::FxDelay, 3, FX_DELAY, 3, "DELAY.TONE"),
    R(unit::FxDelay, 4, FX_DELAY, 4, "DELAY.SPREAD"),
    R(unit::FxDelay, 5, FX_DELAY, 5, "DELAY.MOD"),
    R(unit::FxDelay, 6, FX_DELAY, 6, "DELAY.HPF"),
    R(unit::FxDelay, 7, FX_DELAY, 7, "DELAY.RETURN"),
    // unit::FxReverb
    R(unit::FxReverb, 0, FX_REVERB, 0, "REVERB.SIZE"),
    R(unit::FxReverb, 1, FX_REVERB, 1, "REVERB.DECAY"),
    R(unit::FxReverb, 2, FX_REVERB, 2, "REVERB.DAMP"),
    R(unit::FxReverb, 3, FX_REVERB, 3, "REVERB.PRE-DLY"),
    R(unit::FxReverb, 4, FX_REVERB, 4, "REVERB.WIDTH"),
    R(unit::FxReverb, 5, FX_REVERB, 5, "REVERB.MOD"),
    R(unit::FxReverb, 6, FX_REVERB, 6, "REVERB.LOW_CUT"),
    R(unit::FxReverb, 7, FX_REVERB, 7, "REVERB.RETURN"),
    // unit::FxChorus
    R(unit::FxChorus, 0, FX_CHORUS, 0, "CHORUS.RATE"),
    R(unit::FxChorus, 1, FX_CHORUS, 1, "CHORUS.DEPTH"),
    R(unit::FxChorus, 2, FX_CHORUS, 2, "CHORUS.DELAY"),
    R(unit::FxChorus, 3, FX_CHORUS, 3, "CHORUS.FEEDBACK"),
    R(unit::FxChorus, 4, FX_CHORUS, 4, "CHORUS.WIDTH"),
    R(unit::FxChorus, 5, FX_CHORUS, 5, "CHORUS.TONE"),
    R(unit::FxChorus, 6, FX_CHORUS, 6, "CHORUS.HPF"),
    R(unit::FxChorus, 7, FX_CHORUS, 7, "CHORUS.RETURN"),
    // unit::FxComp
    R(unit::FxComp, 0, FX_COMP, 0, "COMP.ACTIVE"),
    R(unit::FxComp, 1, FX_COMP, 1, "COMP.THRESH"),
    R(unit::FxComp, 2, FX_COMP, 2, "COMP.RATIO"),
    R(unit::FxComp, 3, FX_COMP, 3, "COMP.ATTACK"),
    R(unit::FxComp, 4, FX_COMP, 4, "COMP.RELEASE"),
    R(unit::FxComp, 5, FX_COMP, 5, "COMP.MAKEUP"),
    R(unit::FxComp, 6, FX_COMP, 6, "COMP.MIX"),
    R(unit::FxComp, 7, FX_COMP, 7, "COMP.SC_HPF"),
    // unit::FxAmp
    RS(unit::FxAmp, 0, FX_AMP, 0, "AMP.MODEL"),
    R(unit::FxAmp, 1, FX_AMP, 1, "AMP.DRIVE"),
    R(unit::FxAmp, 2, FX_AMP, 2, "AMP.BASS"),
    R(unit::FxAmp, 3, FX_AMP, 3, "AMP.MID"),
    R(unit::FxAmp, 4, FX_AMP, 4, "AMP.TREBLE"),
    R(unit::FxAmp, 5, FX_AMP, 5, "AMP.PRESENCE"),
    RS(unit::FxAmp, 6, FX_AMP, 6, "AMP.CAB"),
    R(unit::FxAmp, 7, FX_AMP, 7, "AMP.LEVEL"),
    // unit::FxSend: retired (the ids are kept, never reused): a sound's sends are its COLOUR (app::sendOf), and since X10b the chorus is a swap-in
    // for a send slot (T25a), fed by that slot's send
    R(unit::FxSend, 0, FX_SENDS, 0, "SENDS.DELAY"),
    R(unit::FxSend, 1, FX_SENDS, 1, "SENDS.REVERB"),
    R(unit::FxSend, 2, FX_SENDS, 2, "SENDS.CHORUS"),
    // X10: each slot's model and its CHARACTER, values 8 and 9 of the effect (no knob on today's eight-knob view: app/FxSettings.h)
    RS(unit::FxDelay, 8, FX_DELAY, kFxModel, "DELAY.MODEL"),
    R(unit::FxDelay, 9, FX_DELAY, kFxCharacter, "DELAY.CHARACTER"),
    RS(unit::FxReverb, 8, FX_REVERB, kFxModel, "REVERB.MODEL"),
    R(unit::FxReverb, 9, FX_REVERB, kFxCharacter, "REVERB.CHARACTER"),
    // N09: DUCK's master, values 8 and 9 of COMP (app/FxSettings.h)
    R(unit::FxComp, 8, FX_COMP, kFxDuckDepth, "COMP.DUCK_DEPTH"),
    R(unit::FxComp, 9, FX_COMP, kFxDuckRelease, "COMP.DUCK_REL"),
    // X10b: the punch slot (MODEL is setup; AMOUNT is the knob, a TEMP twist and a lock target) and the send slots' effects (setup)
    RS(unit::FxPunch, 0, FX_PUNCH, kPunchModel, "PUNCH.MODEL"),
    R(unit::FxPunch, 1, FX_PUNCH, kPunchAmount, "PUNCH.AMOUNT"),
    R(unit::FxPunch, 2, FX_PUNCH, kPunchReso, "PUNCH.RESO"),
    R(unit::FxPunch, 3, FX_PUNCH, kPunchWidth, "PUNCH.WIDTH"),
    R(unit::FxPunch, 4, FX_PUNCH, kPunchLow, "PUNCH.LOW"),   // the mix's tone (fx/FxTone.h)
    R(unit::FxPunch, 5, FX_PUNCH, kPunchMid, "PUNCH.MID"),
    R(unit::FxPunch, 6, FX_PUNCH, kPunchHigh, "PUNCH.HIGH"),
    R(unit::FxPunch, 7, FX_PUNCH, kPunchDrive, "PUNCH.DRIVE"),   // the mix's own, after its filter (fx/MixGrit.h)
    R(unit::FxPunch, 8, FX_PUNCH, kPunchBits, "PUNCH.BITS"),
    R(unit::FxPunch, 9, FX_PUNCH, kPunchRate, "PUNCH.RATE"),
    R(unit::FxPunch, 10, FX_PUNCH, kPunchInto, "PUNCH.INTO_REVERB"),
    R(unit::FxPunch, 11, FX_PUNCH, kPunchLowFreq, "PUNCH.LOW_FREQ"),
    R(unit::FxPunch, 12, FX_PUNCH, kPunchHighFreq, "PUNCH.HIGH_FREQ"),
    R(unit::FxPunch, 13, FX_PUNCH, kPunchLowCut, "PUNCH.LOW_CUT"),
    R(unit::FxPunch, 14, FX_PUNCH, kPunchTilt, "PUNCH.TILT"),
    R(unit::FxPunch, 15, FX_PUNCH, kPunchMonoLow, "PUNCH.MONO_LOW"),
    R(unit::FxPunch, 16, FX_PUNCH, kPunchKeepLow, "PUNCH.KEEP_LOW"),
    R(unit::FxPunch, 17, FX_PUNCH, kPunchGritMix, "PUNCH.GRIT_MIX"),
    RS(unit::FxSlot, 0, FX_SLOTS, 0, "SLOTS.A"),
    RS(unit::FxSlot, 1, FX_SLOTS, 1, "SLOTS.B"),
    RS(unit::FxComp, 10, FX_COMP, kFxDuckSource, "COMP.DUCK_SOURCE"),   // B16: the lane whose hits pump the others
    R(unit::FxComp, 11, FX_COMP, kFxFollow, "COMP.FOLLOW"),   // how much the pump follows the source as it sounds
    R(unit::FxComp, 12, FX_COMP, kFxMost, "COMP.MOST"),
    R(unit::FxComp, 13, FX_COMP, kFxDuckAttack, "COMP.DUCK_ATTACK"),
    R(unit::FxComp, 14, FX_COMP, kFxDuckHold, "COMP.DUCK_HOLD"),
    R(unit::FxComp, 15, FX_COMP, kFxDuckTails, "COMP.DUCK_TAILS"),
};
#undef R
#undef RS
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
        if (!paramUnit(r.id.unit) || r.slot >= (unitIsFx(r.id.unit) ? kPunchValues : kParamsPerPage)) return false;
        if (unitIsFx(r.id.unit) ? r.page >= FX_VIEWS : r.page >= PG_COUNT) return false;
        if (!r.name || !r.name[0]) return false;
        for (const char* c = r.name; *c; ++c) if (*c == ' ' || *c == '\t') return false;   // one token in the committed list
    }
    return true;
}
}  // namespace detail
static_assert(detail::paramRowsUnique(), "a ParamId or a knob appears twice in kParamRows");
static_assert(detail::paramRowsInRange(), "a kParamRows row names a unit missing from kParamUnits, no page or slot, or a name that is not one token");

// ---- lock keys (phase A): a key packs page and slot (page * 8 + slot), the C version of the mockup's "PAGE:i" strings; the step's lock list and the
// project file store it. lockKey(page, param) is the shim the call sites keep until the cutover; paramKey(row) is the same key from the registry.
inline uint8_t lockKey(int page, int param) { return (uint8_t)(page * kParamsPerPage + param); }
inline int lockPage(uint8_t key) { return key / kParamsPerPage; }
inline int lockParam(uint8_t key) { return key % kParamsPerPage; }
inline bool lockIsFx(uint8_t key) { return lockPage(key) >= PG_COUNT; }
// A setup parameter: its row has kRowSetup (an effect's MODEL; the amp's MODEL and CAB: a new model or box is a fade, an amp that is off stays off).
constexpr bool paramIsSetup(ParamId id) {
    for (const ParamRow& r : kParamRows) if (r.id == id) return (r.flags & kRowSetup) != 0;
    return false;
}

// ---- effect locks (X10b part 1): a step locks an effect parameter by its ParamId. In RAM the lock's byte key is a row of kFxLocks, the table
// below, built from the registry: kRtFxLock + row in the run-time key (the sequencer hands it to fxSet), v10::kLockFx + row in a Ground's
// StepLock. The byte never leaves RAM: the file names the ParamId, so the table's order may change whenever a row is added.
// Lockable: an FX parameter that is not setup, except FxSend (retired: a sound's sends are its COLOUR, locked there; the chorus is a slot's).
constexpr bool fxRowLockable(const ParamRow& r) {
    if (!unitIsFx(r.id.unit) || paramIsSetup(r.id)) return false;
    if (r.id.unit == unit::FxSend) return false;   // DELAY, REVERB: the sound's COLOUR; CHORUS: retired (X10b: the chorus is a slot's)
    return true;
}
struct FxLockTable {
    int n;
    ParamId id[kParamRowCount];
    uint8_t view[kParamRowCount], index[kParamRowCount];   // what the resolver writes: fxValues(view, part)[index]
};
constexpr FxLockTable makeFxLocks() {
    FxLockTable t{};
    for (int i = 0; i < kParamRowCount; ++i) {
        const ParamRow& r = kParamRows[i];
        if (!fxRowLockable(r)) continue;
        t.id[t.n] = r.id;
        t.view[t.n] = r.page;
        t.index[t.n] = r.slot;
        ++t.n;
    }
    return t;
}
inline constexpr FxLockTable kFxLocks = makeFxLocks();
constexpr int kFxLockRows = kFxLocks.n;
constexpr int kRtFxLock = (PG_FXSEND + 1) * kParamsPerPage;   // run-time keys kRtFxLock .. + kFxLockRows - 1 (lockIsFx: past the sound pages)
static_assert(kRtFxLock + kFxLockRows <= 256, "a run-time effect lock key is a byte");
// The row of an effect parameter (-1: not lockable). Off the audio path: a search.
constexpr int fxLockRow(ParamId id) {
    for (int i = 0; i < kFxLockRows; ++i) if (kFxLocks.id[i] == id) return i;
    return -1;
}
inline bool rtFxLock(uint8_t key) { return key >= kRtFxLock && key < kRtFxLock + kFxLockRows; }
// The run-time lock key of value `param` of an FX view (-1: not lockable). SENDS DELAY and REVERB keep their page key (the sound's COLOUR).
inline int fxLockKey(int view, int param) {
    if (view == FX_SENDS && (param == 0 || param == 1)) return lockKey(PG_FXSEND, param);
    const ParamRow* r = nullptr;
    for (int i = 0; i < kParamRowCount; ++i)
        if (unitIsFx(kParamRows[i].id.unit) && kParamRows[i].page == view && kParamRows[i].slot == param) r = &kParamRows[i];
    const int row = r ? fxLockRow(r->id) : -1;
    return row < 0 ? -1 : kRtFxLock + row;
}
// Where a lock of this parameter is stored in the run-time key (-1: not lockable).
inline int paramKey(const ParamRow& r) {
    if (!unitIsFx(r.id.unit)) return lockKey(r.page, r.slot);
    return fxLockKey(r.page, r.slot);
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
