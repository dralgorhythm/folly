#ifndef __APP_FX_SETTINGS_H
#define __APP_FX_SETTINGS_H

#include <stdint.h>

#include "core/Capacity.h"

// The effects' values as a project stores them, and how a value and its knob's row are reached. Every file that sees the model reads this one.
// What fewer need (units, labels, stops, old files' values) is in app/FxParams.h, so that an edit there rebuilds little.
namespace app {

constexpr int kFxParams = 8;   // the knobs of an effect's view
// DELAY and REVERB store two values more after their eight knobs (X10, design 12.1a): MODEL (a list: the slot's model registry,
// fx/FxModels.h) and CHARACTER (the model's own knob, 0..127, or its stops). They have no knob on today's eight-knob view: the desk and
// SLOTS faces place them. MODEL is setup: never TEMP, a card or a lock (app/ParamIds.h kRowSetup)
constexpr int kFxModel = 8, kFxCharacter = 9;   // count-ok: the value indices after the eight knobs
constexpr int kFxValues = 10;                   // count-ok: eight knobs + two (DELAY, REVERB: MODEL, CHARACTER)
// COMP stores three values more (N09, B16): DUCK DEPTH and DUCK RELEASE, the master of fx/Duck (each sound's COLOUR DUCK is its amount), and
// DUCK SOURCE, the lane whose hits pump the others (setup). FX's DUCK row has them; DEPTH and RELEASE also move by a lock, a card or TEMP.
constexpr int kFxDuckDepth = 8, kFxDuckRelease = 9, kFxDuckSource = 10, kFxFollow = 11;   // count-ok: COMP's value indices after the eight knobs
// FOLLOW: how much of the pump is the source as it sounds, and not that it started (fx/Duck.h). 0 is the pump of every song made before it had
// one, so that is what a file, a kit or a Starter without it plays; an empty project starts at the top (app/FactoryProjects.cpp).
// ATTACK, HOLD and TAILS shape the pump further: how fast it bows, how long it stays down, and how far what DELAY, REVERB and CHORUS give back bows too.
// MOST is COMP's own: the most it takes off, whatever comes in.
constexpr int kCompActive = 0, kCompMix = 6;   // count-ok: COMP's ACTIVE and MIX value indices (app/FxParams.cpp kComp)
constexpr int kFxMost = 12, kFxDuckAttack = 13, kFxDuckHold = 14, kFxDuckTails = 15;   // count-ok
constexpr int kCompValues = kFxDuckTails + 1;
constexpr int kSends = 4;        // DELAY, REVERB, CHORUS, and one kept for later (always 0)
constexpr int kSendsUsed = 3;
constexpr int kFxParts = cap::kSounds;   // a row per sound

// What the effects over all the lanes do to the sound now
struct MixNow {
    float pump = 1.0f;     // what PUMP leaves of a lane that follows it all the way, 0..1
    float comp = 1.0f;     // what COMP leaves of the mix, 0..1
    float reverb = 0.0f;   // how loud REVERB comes back, 0..1 of full scale
};

// FX_PUNCH (X10b): the punch slot's MODEL (FILTER, REPEAT, TAPE: setup), AMOUNT (the knob, off at the centre) and RESO. FX_SLOTS: which shared effect each
// send slot holds (fx::FxSection::setSlot; setup). SENDS is retired from the panel (a sound's sends are its COLOUR; the chorus is a slot's), its
// ids and file column kept.
enum FxView : uint8_t { FX_DELAY, FX_REVERB, FX_CHORUS, FX_COMP, FX_AMP, FX_SENDS, FX_PUNCH, FX_SLOTS, FX_VIEWS };
constexpr int kPunchModels = 3;   // count-ok: FILTER, REPEAT, TAPE (fx::FxPunch::Model)
constexpr int kPunchValues = 18;   // count-ok: MODEL, AMOUNT, RESO, and the mix's own: WIDTH, LOW, MID, HIGH, DRIVE, BITS, RATE, INTO REVERB, LOW FREQ, HIGH FREQ, LOW CUT, TILT, MONO LOW, KEEP LOW, GRIT MIX
constexpr int kPunchModel = 0, kPunchAmount = 1, kPunchReso = 2, kPunchWidth = 3;   // count-ok: FX_PUNCH's value indices (WIDTH: the master's, on the MIX row)
constexpr int kPunchLow = 4, kPunchMid = 5, kPunchHigh = 6;   // count-ok: the mix's tone (fx/FxTone.h)
constexpr int kPunchDrive = 7, kPunchBits = 8, kPunchRate = 9;   // count-ok: after the filter (fx/MixGrit.h)
constexpr int kPunchInto = 10;   // count-ok: how much of what the shared DELAY gives back goes into REVERB
constexpr int kPunchLowFreq = 11, kPunchHighFreq = 12;   // count-ok: the corners of the mix's tone
constexpr int kPunchLowCut = 13, kPunchTilt = 14, kPunchMonoLow = 15;   // count-ok: the rest of the mix's tone (fx/LowCut.h)
constexpr int kPunchKeepLow = 16;   // count-ok: what is under it goes round PUNCH
constexpr int kPunchGritMix = 17;   // count-ok: how much of the mix DRIVE, BITS and RATE take
constexpr int kDelayModes = 8;   // count-ok: DELAY's MODE: FREE, then note lengths
constexpr int kSlotValues = 2;    // count-ok: slot A, slot B (cap::kSendSlots)
enum SlotEffect : uint8_t { SLOT_DELAY, SLOT_REVERB, SLOT_CHORUS, SLOT_EFFECTS };   // = fx::FxSection::Eff

enum class FxUnit : uint8_t { Pct, Ms, Sec, Hz, Db, List };

struct FxParamDef {
    const char* name;
    FxUnit unit;
    bool exp;                 // real = a * (b / a)^(v/127)  (else linear a + (b - a) * v/127)
    int8_t nList;
    float a, b;               // the real value at 0 and at 127
    float defReal;            // the default, in real units (a list: its index)
    const char* const* list;  // a list: its names; the value is the index
    const char* top = nullptr;   // shown instead of the value at the top stop (127): REVERB DECAY's FREEZE
    float far = 0.0f;            // the value at the last stop under that word: from kFarFrom on, the stops reach for it instead of `b` (0: they do not)
    const char* foot = nullptr;  // shown instead of the value at 0
};
const FxParamDef& fxDef(int view, int i);   // (FX_SENDS: i 0..2 are DELAY, REVERB, CHORUS)
inline int fxMax(const FxParamDef& d) { return d.list ? d.nList - 1 : 127; }
int fxDefault(int view, int i);             // the default as the stored number

struct FxSettings {
    int16_t delay[kFxValues], reverb[kFxValues], chorus[kFxParams], comp[kCompValues];
    int16_t punch[kPunchValues], slots[kSlotValues];   // X10b: the punch slot; each send slot's effect (SlotEffect, never both the same)
    int16_t amp[kFxParts][kFxParams];
    // The sends as FxSection reads them (0..127): column s feeds send slot s. A project stores none of them (the file keeps the block): each
    // sound's two sends are its COLOUR (app::sendOf), and the resolver fills them in for the section (audio/Resolver.h fx()).
    int16_t send[kFxParts][kSends];
};
// What a Ground can switch off while it plays (Ground::fxOff, a bit each; append-only, projects store them): a send slot's effect by what it is,
// whichever slot holds it, DUCK, PUNCH, COMP and EQ (the mix's and every lane's). The knobs keep their values.
enum FxOff : uint8_t { OFF_DELAY, OFF_REVERB, OFF_CHORUS, OFF_DUCK, OFF_PUNCH, OFF_COMP, OFF_EQ, kFxOffs };
static_assert((int)OFF_DELAY == (int)SLOT_DELAY && (int)OFF_REVERB == (int)SLOT_REVERB && (int)OFF_CHORUS == (int)SLOT_CHORUS, "a slot's effect is its own bit");
constexpr uint8_t kFxOffAll = (1u << kFxOffs) - 1;
void sanitizeFx(FxSettings& fx);
void defaultFx(FxSettings& fx);
void restFx(FxSettings& fx, uint8_t off);   // those effects as they play switched off: nothing sent in, no dip, PUNCH at its centre, the mix's tone flat. What rings, rings out

// The stored array and length of a view's values for part `part` (AMP and SENDS are per part).
int16_t* fxValues(FxSettings& fx, int view, int part);
const int16_t* fxValues(const FxSettings& fx, int view, int part);

}  // namespace app

#endif
