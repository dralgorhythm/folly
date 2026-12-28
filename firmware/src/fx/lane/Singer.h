// What SINGER's page asks of it beyond the registry's row (Singer.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

constexpr int kSingers = 4;
// The MIDI note each voice sings, kSingers of them, over the notes the lane struck last (Place::notes, LaneRack::notes)
void singerNotes(const int16_t* v, const Song& song, const uint8_t* played, uint8_t* notes);

}   // namespace lane
}   // namespace fx
