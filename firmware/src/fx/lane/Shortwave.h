// What SHORTWAVE's page asks of it beyond the registry's row (Shortwave.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

constexpr int kVoiceBands = 11;
// EffectDesc::level's k after the bands: how loud the voice is, how much of it hisses, the notes sung over 128
enum : int { kVoiceLoud = kVoiceBands, kVoiceHiss, kVoiceNotes };

}   // namespace lane
}   // namespace fx
