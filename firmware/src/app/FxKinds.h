#ifndef __APP_FX_KINDS_H
#define __APP_FX_KINDS_H

#include "app/FxSettings.h"

// Two knobs of an effect's page that each store two values: a send slot's KIND (effect and model) and the delay's TIME (note length or free time).
namespace app {

struct FxKind { uint8_t effect, model; };   // SlotEffect; its MODEL (CHORUS: 0)

// Every model of every effect the other slot does not hold: one instance runs of each (fx::FxSection::setSlot), and no turn changes the other slot.
int fxKinds(const FxSettings& fx, int slot);
FxKind fxKindAt(const FxSettings& fx, int slot, int i);
int fxKindNow(const FxSettings& fx, int slot);
const char* fxKindName(FxKind k);
void setFxKind(FxSettings& fx, int slot, FxKind k);   // the caller holds the audio: two values change together

// TIME only gets longer: free time up to the shortest length, the lengths, then free time past the longest. A free time stored between two lengths stays until
// turned.
constexpr int kDelayNotes = kDelayModes - 1;
struct DelayTime { int16_t mode, time; };   // DELAY's values 0 and 1
DelayTime delayTimeTurned(DelayTime t, int detents, int bpm);   // a length a turn, never past the first one at once
float delayTimeBar(DelayTime t, int bpm);                       // 0..1, each doubling as far as the last

}  // namespace app

#endif
