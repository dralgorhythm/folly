// What RESONATOR's page asks of it beyond the registry's row (Resonator.cpp, gfx/pages/SlotPage.cpp).
#pragma once
#include "fx/lane/LaneFx.h"

namespace fx {
namespace lane {

constexpr int kStrings = 4;
void stringNotes(const int16_t* v, const Song& song, uint8_t* notes);   // the MIDI note each is tuned to: kStrings of them

}  // namespace lane
}  // namespace fx
