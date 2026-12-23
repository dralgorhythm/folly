#ifndef __APP_FX_PARAMS_H
#define __APP_FX_PARAMS_H

#include <stdint.h>

#include "app/Fmt.h"
#include "core/Capacity.h"
#include "core/Id.h"

// The effects' knobs: DELAY, REVERB and CHORUS are shared effects with a send level per part; AMP is an insert per
// part; COMP is on the master bus. Every parameter is a number 0..127 (a list: its index) that this file turns into real units, the same
// way for the screen, the sound and the tests.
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
constexpr int kCompValues = kFxFollow + 1;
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
constexpr int kPunchValues = 11;   // count-ok: MODEL, AMOUNT, RESO, and the mix's own: WIDTH, LOW, MID, HIGH, DRIVE, BITS, RATE, INTO REVERB
constexpr int kPunchModel = 0, kPunchAmount = 1, kPunchReso = 2, kPunchWidth = 3;   // count-ok: FX_PUNCH's value indices (WIDTH: the master's, on the MIX row)
constexpr int kPunchLow = 4, kPunchMid = 5, kPunchHigh = 6;   // count-ok: the mix's tone (fx/FxTone.h)
constexpr int kPunchDrive = 7, kPunchBits = 8, kPunchRate = 9;   // count-ok: after the filter (fx/MixGrit.h)
constexpr int kPunchInto = 10;   // count-ok: how much of what the shared DELAY gives back goes into REVERB
constexpr int kSlotValues = 2;    // count-ok: slot A, slot B (cap::kSendSlots)
enum SlotEffect : uint8_t { SLOT_DELAY, SLOT_REVERB, SLOT_CHORUS, SLOT_EFFECTS };   // = fx::FxSection::Eff
// PUNCH's AMOUNT as the engine's -1000..1000 (fx::FxPunch::set): the stored 0..127 has no exact centre, so 63 and 64 both read as 0 (off)
int punchAmount(int stored);
// The master WIDTH (mid/side on the bus after COMP) as a side gain, 0 mono .. 2: the two stored centre stops read exactly 1 (no stage at all)
float mixWidth(int stored);
// LOW, MID or HIGH in dB, -12..12: the two stored centre stops read exactly 0 (nothing runs)
float toneDb(int stored);

enum class FxUnit : uint8_t { Pct, Ms, Sec, Hz, Db, List };

constexpr int kFarFrom = 112;   // count-ok: where a knob with a `far` leaves its even curve (DECAY: 7.3 s)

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
};

const char* fxViewName(int view);
const FxParamDef& fxDef(int view, int i);   // (FX_SENDS: i 0..2 are DELAY, REVERB, CHORUS)
int fxCount(int view);                      // knobs in the view that hold a value
int fxValueCount(int view);                 // values the view stores: fxCount, plus MODEL and CHARACTER for DELAY and REVERB, PUMP's four for COMP
inline int fxMax(const FxParamDef& d) { return d.list ? d.nList - 1 : 127; }
int16_t decayFromOld(int16_t v);            // REVERB DECAY as songs stored it while it ended at 12 s: the stop nearest that tail now
constexpr int kSpringDampTop = 64;          // SPRING's springs carry nothing over 4 kHz (fx/FxSpring.cpp kDampMaxHz), half-way up REVERB's DAMP
int fxDefault(int view, int i);             // the default as the stored number
double fxReal(const FxParamDef& d, int v);  // the value in real units (a list: the index)
void formatReal(Text& out, FxUnit unit, double real);   // "5.0 kHz", "2.5 s"
void formatFx(Text& out, const FxParamDef& d, int v);

// DELAY: its MODE list is FREE then note lengths. The delay time in ms for the project tempo.
constexpr int kDelayModes = 8;
double delayMs(int mode, int timeValue, int bpm);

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
void restFx(FxSettings& fx, uint8_t off);   // those effects as they play switched off: nothing sent in, no dip, PUNCH at its centre, the mix's tone flat. What rings, rings out
bool fxFrozen(const FxSettings& fx);   // a send slot holds a REVERB on FREEZE
void defaultFx(FxSettings& fx);
void sanitizeFx(FxSettings& fx);
// The model-aware face of DELAY and REVERB (X10): the CHARACTER knob's label is the running model's, its value may be a stop, and a shared
// knob the model does not use is dimmed. Any other view or index: the plain definition.
const char* fxLabel(const FxSettings& fx, int view, int i);
void formatFxValue(Text& out, const FxSettings& fx, int view, int i, int v);
int fxTurned(const FxSettings& fx, int view, int i, int v, int detents);   // v after a turn: a choice or a stop at a time, and no further than the model hears
float fxPlace(const FxSettings& fx, int view, int i, int v);               // where v stands on the knob's travel, 0..1
int fxStops(const FxSettings& fx, int view, int i);                        // the places the knob rests at; 0: it glides
bool fxIgnored(const FxSettings& fx, int view, int i);
// MODEL changes CHARACTER to the new model's default (the engine does the same: FxDelay/FxReverb::setModel)
void setFxModel(FxSettings& fx, int view, int model);
void setPunchModel(FxSettings& fx, int model);   // and its amount to the centre: a little of FILTER is a loop of REPEAT's, and a stopped tape of TAPE's
// CHARACTER's stored value as the engine's 0..1 for model row `model` (its default gives the row's characterDef exactly)
float fxCharacter01(int view, int model, int v);
int fxCharacterDefault(int view, int model);
// The stored array and length of a view's values for part `part` (AMP and SENDS are per part).
int16_t* fxValues(FxSettings& fx, int view, int part);
const int16_t* fxValues(const FxSettings& fx, int view, int part);

// The comp's ratio list entry as a number (the last, "INF", is 100).
double compRatio(int index);
// An effect's value from a file saved before 2026-12-22, as it was heard: COMP's RATIO had three settings under its nine names (2:1, 4:1 and
// 10:1), its ATTACK stopped at 30 ms and its RELEASE at 100, ROOM's EARLY could
// not be heard, and PUNCH's FILTER went on to silence. `fx`: the file's own, for its MODEL.
int16_t fxFromOld(const FxSettings& fx, core::UnitId unit, int i, int16_t v);

}  // namespace app

#endif
