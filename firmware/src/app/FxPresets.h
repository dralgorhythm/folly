#ifndef __APP_FX_PRESETS_H
#define __APP_FX_PRESETS_H

#include "app/FxSettings.h"

// The shared DELAY, REVERB and CHORUS as they can be picked by name (PRESET, app/modes/MixPages.h): one for each model, mild to wild, so a turn to
// the right is always more. A preset sets the effect's knobs and its MODEL. RETURN stays: it is the song's level, as the lanes' sends are.
namespace app {

struct FxPreset { const char* name; uint8_t v[kFxValues]; };   // the stored values, in the view's order; RETURN is not read

int fxPresets(int view);                             // how many: 0 for any view but those three
const char* fxPresetName(int view, int i);
int fxPresetNow(const FxSettings& fx, int view);     // the one the effect stands on, -1: none of them
void setFxPreset(FxSettings& fx, int view, int i);   // the caller holds the audio: the values change together

}  // namespace app

#endif
