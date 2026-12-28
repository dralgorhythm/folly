#ifndef __APP_FX_SETTINGS_H
#define __APP_FX_SETTINGS_H

#include <stdint.h>

#include "core/Capacity.h"

// The effects' values as a project stores them. Every file that sees the model includes this: what fewer need goes in
// app/FxParams.h.
namespace app {

constexpr int kFxParams = 8;   // the knobs of a view
// DELAY's and REVERB's past their eight knobs: MODEL (setup) and CHARACTER (the model's own knob, 0..127, or its
// stops).
constexpr int kFxModel = 8, kFxCharacter = 9;
constexpr int kFxValues = 10;
// COMP's past its eight. DUCK DEPTH and RELEASE are fx/Duck's master (a sound's COLOUR DUCK is its amount); DUCK SOURCE
// (setup) is the lane that pumps the others.
constexpr int kFxDuckDepth = 8, kFxDuckRelease = 9, kFxDuckSource = 10, kFxFollow = 11;
// FOLLOW: how much of the pump is the source as it sounds, not that it started (fx/Duck.h); 0 where a file lacks it.
// ATTACK, HOLD: how fast it bows and how long it stays down. TAILS: the effects' returns bow too. MOST: the most COMP
// takes off.
constexpr int kCompActive = 0, kCompMix = 6;   // app/FxParams.cpp kComp
constexpr int kFxMost = 12, kFxDuckAttack = 13, kFxDuckHold = 14, kFxDuckTails = 15;
constexpr int kCompValues = kFxDuckTails + 1;
constexpr int kSends = 4;   // DELAY, REVERB, CHORUS, and one kept for later (always 0)
constexpr int kSendsUsed = 3;
constexpr int kFxParts = cap::kSounds;

// What the shared effects do to the sound now.
struct MixNow {
    float pump = 1.0f;   // what PUMP leaves of a lane that follows all the way, 0..1
    float comp = 1.0f;   // what COMP leaves, 0..1
    float reverb = 0.0f;   // the return's level, 0..1 of full scale
};

// FX_PUNCH: MODEL (setup), AMOUNT (off at the centre) and RESO. FX_SLOTS: the effect each send slot holds (setup).
// SENDS is retired, its ids and file column kept.
enum FxView : uint8_t { FX_DELAY, FX_REVERB, FX_CHORUS, FX_COMP, FX_AMP, FX_SENDS, FX_PUNCH, FX_SLOTS, FX_VIEWS };
constexpr int kPunchModels = 3;   // fx::FxPunch::Model
constexpr int kPunchValues = 18;
constexpr int kPunchModel = 0, kPunchAmount = 1, kPunchReso = 2, kPunchWidth = 3;
constexpr int kPunchLow = 4, kPunchMid = 5, kPunchHigh = 6;   // fx/FxTone.h
constexpr int kPunchDrive = 7, kPunchBits = 8, kPunchRate = 9;   // after the filter (fx/MixGrit.h)
constexpr int kPunchInto = 10;   // the shared DELAY's return into REVERB
constexpr int kPunchLowFreq = 11, kPunchHighFreq = 12;   // the tone's corners
constexpr int kPunchLowCut = 13, kPunchTilt = 14, kPunchMonoLow = 15;   // fx/LowCut.h
constexpr int kPunchKeepLow = 16;   // what is under it goes round PUNCH
constexpr int kPunchGritMix = 17;   // how much of the mix the grit takes
constexpr int kDelayModes = 8;   // FREE, then note lengths
constexpr int kSlotValues = 2;   // cap::kSendSlots
enum SlotEffect : uint8_t { SLOT_DELAY, SLOT_REVERB, SLOT_CHORUS, SLOT_EFFECTS };   // = fx::FxSection::Eff

enum class FxUnit : uint8_t { Pct, Ms, Sec, Hz, Db, List };

struct FxParamDef {
    const char* name;
    FxUnit unit;
    bool exp;   // real = a * (b / a)^(v/127), else linear
    int8_t nList;
    float a, b;   // at 0 and at 127
    float defReal;   // in real units (a list: its index)
    const char* const* list;   // the value is the index
    const char* top = nullptr;   // shown at the top stop (127): REVERB DECAY's FREEZE
    // the value at the last stop under that word: from kFarFrom on, the stops reach for it instead of `b` (0: they do
    // not)
    float far = 0.0f;
    const char* foot = nullptr;   // shown at 0
};
const FxParamDef& fxDef(int view, int i);   // FX_SENDS: i 0..2 are DELAY, REVERB, CHORUS
inline int fxMax(const FxParamDef& d) { return d.list ? d.nList - 1 : 127; }
int fxDefault(int view, int i);

struct FxSettings {
    int16_t delay[kFxValues], reverb[kFxValues], chorus[kFxParams], comp[kCompValues];
    int16_t punch[kPunchValues], slots[kSlotValues];   // each send slot's SlotEffect, never both the same
    int16_t amp[kFxParts][kFxParams];
    // 0..127, column s feeds send slot s. Not stored: the resolver fills them from each sound's COLOUR
    // (audio/Resolver.h fx()).
    int16_t send[kFxParts][kSends];
};
// What a Ground can switch off (Ground::fxOff, a bit each; append-only, projects store them): a send effect whichever
// slot holds it, DUCK, PUNCH, COMP and EQ (the mix's and every lane's). The knobs keep their values.
enum FxOff : uint8_t { OFF_DELAY, OFF_REVERB, OFF_CHORUS, OFF_DUCK, OFF_PUNCH, OFF_COMP, OFF_EQ, kFxOffs };
static_assert((int)OFF_DELAY == (int)SLOT_DELAY && (int)OFF_REVERB == (int)SLOT_REVERB &&
                  (int)OFF_CHORUS == (int)SLOT_CHORUS,
              "a slot's effect is its own bit");
constexpr uint8_t kFxOffAll = (1u << kFxOffs) - 1;
void sanitizeFx(FxSettings& fx);
void defaultFx(FxSettings& fx);
// those effects switched off: nothing sent in, no dip, PUNCH centred, the tone flat. What rings, rings out
void restFx(FxSettings& fx, uint8_t off);

// `part`: AMP and SENDS are per part.
int16_t* fxValues(FxSettings& fx, int view, int part);
const int16_t* fxValues(const FxSettings& fx, int view, int part);

}   // namespace app

#endif
