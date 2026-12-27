#ifndef __APP_FX_PARAMS_H
#define __APP_FX_PARAMS_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"
#include "core/Id.h"

// Every parameter is 0..127 (a list: its index), turned into real units here alone. AMP is an insert per part, COMP is on the master bus. Include app/FxSettings.h
// where that is enough.
namespace app {

// PUNCH's AMOUNT as -1000..1000 (fx::FxPunch::set): 63 and 64 both read as 0 (off).
int punchAmount(int stored);
// A side gain, 0 mono .. 2: 63 and 64 read exactly 1 (no stage).
float mixWidth(int stored);
// -12..12 dB: 63 and 64 read exactly 0 (nothing runs).
constexpr float kToneDb = 12.0f;
float toneDb(int stored);
// Hz; `i` is the value index; the default stop reads fx/FxTone.h's own corner exactly.
float toneHz(int i, int stored);

float tiltDb(int stored);   // -6..6: HIGH up by it and LOW down; 63 and 64 read exactly 0
float lowHz(int i, int stored);   // LOW CUT, MONO LOW or KEEP LOW (i) in Hz; 0: off
float compMost(int stored);   // dB, no end at the top

constexpr int kFarFrom = 112;   // where a knob with a `far` leaves its even curve

const char* fxViewName(int view);
int fxCount(int view);                      // knobs that hold a value
int fxValueCount(int view);                 // and those with no knob
constexpr int kSpringDampTop = 64;          // SPRING carries nothing over 4 kHz (fx/FxSpring.cpp kDampMaxHz)
double fxReal(const FxParamDef& d, int v);
void formatReal(Text& out, FxUnit unit, double real);   // "5.0 kHz", "2.5 s"
void formatFx(Text& out, const FxParamDef& d, int v);

// `mode`: FREE, then note lengths.
double delayMs(int mode, int timeValue, int bpm);

// CHARACTER's label and stops are the running model's, and a knob the model does not use is dimmed. PUNCH is named by what it does; PUMP's six lack their DUCK.
const char* fxLabel(const FxSettings& fx, int view, int i);
const char* fxPage(int view, int i);         // "PUMP" of COMP's, "EQ", "FILTER" or "MIX" of PUNCH's
void formatFxValue(Text& out, const FxSettings& fx, int view, int i, int v);
int fxTurned(const FxSettings& fx, int view, int i, int v, int detents);   // a choice or a stop at a time, no further than the model hears
float fxPlace(const FxSettings& fx, int view, int i, int v);               // on the knob's travel, 0..1
int fxStops(const FxSettings& fx, int view, int i);                        // 0: it glides
bool fxIgnored(const FxSettings& fx, int view, int i);
// Also sets CHARACTER to the new model's default.
void setFxModel(FxSettings& fx, int view, int model);
void setPunchModel(FxSettings& fx, int model);   // and its amount to the centre: the same value means another thing in each model
// As the engine's 0..1; the default gives the row's characterDef exactly.
float fxCharacter01(int view, int model, int v);
int fxCharacterDefault(int view, int model);

// "INF" is 100.
double compRatio(int index);

}  // namespace app

#endif
