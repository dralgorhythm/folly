#ifndef __APP_FX_PARAMS_H
#define __APP_FX_PARAMS_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "core/Id.h"

// The effects' knobs: DELAY, REVERB and CHORUS are shared effects with a send level per part; AMP is an insert per
// part; COMP is on the master bus. Every parameter is a number 0..127 (a list: its index) that this file turns into real units, the same
// way for the screen, the sound and the tests. What is stored, and each knob's row, are in app/FxSettings.h: include that where it is enough.
namespace app {

// PUNCH's AMOUNT as the engine's -1000..1000 (fx::FxPunch::set): the stored 0..127 has no exact centre, so 63 and 64 both read as 0 (off)
int punchAmount(int stored);
// The master WIDTH (mid/side on the bus after COMP) as a side gain, 0 mono .. 2: the two stored centre stops read exactly 1 (no stage at all)
float mixWidth(int stored);
// LOW, MID or HIGH in dB, -12..12: the two stored centre stops read exactly 0 (nothing runs)
float toneDb(int stored);

constexpr int kFarFrom = 112;   // count-ok: where a knob with a `far` leaves its even curve (DECAY: 7.3 s)

const char* fxViewName(int view);
int fxCount(int view);                      // knobs in the view that hold a value
int fxValueCount(int view);                 // values the view stores: fxCount, plus MODEL and CHARACTER for DELAY and REVERB, PUMP's four for COMP
int16_t decayFromOld(int16_t v);            // REVERB DECAY as songs stored it while it ended at 12 s: the stop nearest that tail now
constexpr int kSpringDampTop = 64;          // SPRING's springs carry nothing over 4 kHz (fx/FxSpring.cpp kDampMaxHz), half-way up REVERB's DAMP
int fxDefault(int view, int i);             // the default as the stored number
double fxReal(const FxParamDef& d, int v);  // the value in real units (a list: the index)
void formatReal(Text& out, FxUnit unit, double real);   // "5.0 kHz", "2.5 s"
void formatFx(Text& out, const FxParamDef& d, int v);

// DELAY: its MODE list is FREE then note lengths. The delay time in ms for the project tempo.
constexpr int kDelayModes = 8;
double delayMs(int mode, int timeValue, int bpm);

void restFx(FxSettings& fx, uint8_t off);   // those effects as they play switched off: nothing sent in, no dip, PUNCH at its centre, the mix's tone flat. What rings, rings out
bool fxFrozen(const FxSettings& fx);   // a send slot holds a REVERB on FREEZE
void defaultFx(FxSettings& fx);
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

// The comp's ratio list entry as a number (the last, "INF", is 100).
double compRatio(int index);
// An effect's value from a file saved before 2026-12-22, as it was heard: COMP's RATIO had three settings under its nine names (2:1, 4:1 and
// 10:1), its ATTACK stopped at 30 ms and its RELEASE at 100, ROOM's EARLY could
// not be heard, and PUNCH's FILTER went on to silence. `fx`: the file's own, for its MODEL.
int16_t fxFromOld(const FxSettings& fx, core::UnitId unit, int i, int16_t v);

}  // namespace app

#endif
