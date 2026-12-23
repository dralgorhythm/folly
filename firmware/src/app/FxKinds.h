#ifndef __APP_FX_KINDS_H
#define __APP_FX_KINDS_H

#include "app/FxParams.h"

// What an effect's own page (app/modes/EffectMode.h) turns with one knob and the project stores in two values: the KIND of a send slot (its effect
// and that effect's model) and the delay's TIME (its note length, or free time).
namespace app {

struct FxKind { uint8_t effect, model; };   // SlotEffect; its MODEL (CHORUS has one: 0)

// The kinds slot `slot` can hold: every model of every effect the other slot does not (one instance runs of each: fx::FxSection::setSlot), so any
// two effects can be had and no turn changes the other slot. In the effects' order: a delay's kinds and then CHORUS beside a reverb.
int fxKinds(const FxSettings& fx, int slot);
FxKind fxKindAt(const FxSettings& fx, int slot, int i);
int fxKindNow(const FxSettings& fx, int slot);
const char* fxKindName(FxKind k);
void setFxKind(FxSettings& fx, int slot, FxKind k);   // the caller holds the audio: two values change together

// TIME: the note lengths, short to long, then free time, short to long.
constexpr int kDelayNotes = kDelayModes - 1, kDelayTimes = kDelayNotes + 128;   // count-ok: free time is a stored 0..127
struct DelayTime { int16_t mode, time; };   // DELAY's values 0 and 1
int delayTimeAt(DelayTime t);                          // its place on the knob, 0..kDelayTimes - 1
DelayTime delayTimeTurned(DelayTime t, int detents);   // a length a turn, never past the last one at once; then as any time travels
float delayTimeBar(DelayTime t);                       // 0..1: the lengths take the first half

}  // namespace app

#endif
