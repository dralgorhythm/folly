#ifndef __APP_FX_PRESETS_H
#define __APP_FX_PRESETS_H

#include "app/FxSettings.h"

// The shared DELAY, REVERB and CHORUS picked by name. Never sets RETURN: that is the song's level.
namespace app {

struct FxPreset { const char* name; uint8_t v[kFxValues]; };   // in the view's order; RETURN is not read

int fxPresets(int view);                             // 0 for any view but those three
const char* fxPresetName(int view, int i);
int fxPresetNow(const FxSettings& fx, int view);     // -1: none of them
void setFxPreset(FxSettings& fx, int view, int i);   // the caller must hold the audio: the values change together

}  // namespace app

#endif
