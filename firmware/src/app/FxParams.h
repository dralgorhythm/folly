#ifndef __APP_FX_PARAMS_H
#define __APP_FX_PARAMS_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/FxSettings.h"

// The effects' knobs: how each value a song stores (app/FxSettings.h) is named, shown and turned, and what it is in real units, the same way for the
// screen, the sound and the tests. This file changes often: a header that many files read asks FxSettings.h instead (tests/lint/fx_params_reach.sh).
namespace app {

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
constexpr int kSpringDampTop = 64;          // SPRING's springs carry nothing over 4 kHz (fx/FxSpring.cpp kDampMaxHz), half-way up REVERB's DAMP
double fxReal(const FxParamDef& d, int v);  // the value in real units (a list: the index)
void formatReal(Text& out, FxUnit unit, double real);   // "5.0 kHz", "2.5 s"
void formatFx(Text& out, const FxParamDef& d, int v);

// The delay time in ms for the project tempo.
double delayMs(int mode, int timeValue, int bpm);

bool fxFrozen(const FxSettings& fx);   // a send slot holds a REVERB on FREEZE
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

}  // namespace app

#endif
