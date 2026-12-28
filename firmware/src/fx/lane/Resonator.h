// What RESONATOR's page asks of it beyond the registry's row (Resonator.cpp, gfx/pages/SlotPage.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

constexpr int kStrings = 4;
// the MIDI note each is tuned to: kStrings of them
void stringNotes(const int16_t* v, const Song& song, uint8_t* notes);

}   // namespace lane
}   // namespace fx
