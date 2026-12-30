// What VOICE TUNE's page asks of it beyond the registry's row (VoiceTune.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

// EffectDesc::level's k. The first four are notes over 128 with their cents, 0: none: the one that comes in, what it is
// sung on now, the two others. Then the note it goes to, over 128; how loud it comes in, 0..1; the notes it may go to,
// a bit a pitch class, over 4096
enum : int { kTuneHeard, kTuneLead, kTuneOther, kTuneOther2, kTuneNotes, kTuneTo = kTuneNotes, kTuneLoud, kTuneMay };
// How far from `note` HARMONY's two others sing, 0: none. `chord`: a bit a pitch class, not 0
void tuneOthers(int harmony, int note, uint32_t chord, int far[2]);

}   // namespace lane
}   // namespace fx
