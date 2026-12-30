#ifndef __APP_SONGNAMES_H
#define __APP_SONGNAMES_H

#include <cstdint>

#include "app/Fmt.h"

// Names made of two words, PAPER TRAM, for songs that have none of their own. All of them stand in one fixed order, in
// which neighbours share no word; a song starts where its mark (app/ProjectMark.h) says. Main loop only.
namespace app {

class CardSlots;

constexpr int kNamesMade = 64 * 64;
// at most 13 letters, so a number still fits. False: this pair is longer
bool nameAt(uint32_t at, Str<16>& out);
// a name the firmware gives a song: DEMO, NEW SONG, a Starter's
bool nameOfFirmware(const char* name);
// not on the card, no word of it in a song there, and not the firmware's
bool nameIsFree(CardSlots& card, const char* name);
// the next one that is free, from `at` on (`step` 1) or back (-1); returns its place
uint32_t nextName(CardSlots& card, uint32_t at, int step, Str<16>& out);

}   // namespace app

#endif
