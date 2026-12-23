#ifndef __APP_FX_KINDS_H
#define __APP_FX_KINDS_H

#include "app/FxSettings.h"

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

// TIME only ever gets longer: free time up to the shortest length at this tempo, the lengths, then free time from the longest on. A free time a song holds
// between two lengths stays until it is turned, and goes to the next one.
constexpr int kDelayNotes = kDelayModes - 1;   // count-ok: every MODE but FREE
struct DelayTime { int16_t mode, time; };   // DELAY's values 0 and 1
DelayTime delayTimeTurned(DelayTime t, int detents, int bpm);   // a length a turn, never past the first one at once; free time as any time travels
float delayTimeBar(DelayTime t, int bpm);                       // 0..1: how long it is, each doubling as far as the last

}  // namespace app

#endif
