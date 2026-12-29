// What VOICE TUNE's page asks of it beyond the registry's row (VoiceTune.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

// EffectDesc::level's k: the note that comes in, the one it is sung on, the two others, all over 128 and with their
// cents; 0: none
enum : int { kTuneHeard, kTuneLead, kTuneOther, kTuneOther2, kTuneNotes };

}   // namespace lane
}   // namespace fx
