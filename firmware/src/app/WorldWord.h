// A World in a word, where a value names one of its channels or readings: "FIRE FLY 1" is FIREFLIES' first. A Ground has two at the most, and players know them by
// name: which place one sits in (A and B in songs and cards) is nowhere on the screen. With one World in the Ground nothing needs saying.
#pragma once
#include <string.h>

#include "app/Fmt.h"
#include "app/Model.h"
#include "worlds/Registry.h"

namespace app {

inline const char* worldNameAt(const Ground& g, int slot) {
    const worlds::WorldDesc* w = slot >= 0 && slot < cap::kWorldSlots ? worlds::find(g.worlds[slot].type) : nullptr;
    return w ? w->name : "";
}
// Its first four letters. The same World twice: three and a number. "" for an empty slot
inline Str<8> worldWord(const Ground& g, int slot) {
    constexpr int kLetters = 4;
    Str<8> out;
    const char* const name = worldNameAt(g, slot);
    bool twice = false;
    for (int s = 0; s < cap::kWorldSlots; ++s) twice = twice || (s != slot && *name && !strcmp(worldNameAt(g, s), name));
    char letters[kLetters + 1] = {};
    strncpy(letters, name, (size_t)(kLetters - twice));
    out.upper(letters);
    if (twice) out.num(slot + 1);
    return out;
}
inline bool manyWorlds(const Ground& g) {
    int n = 0;
    for (int s = 0; s < cap::kWorldSlots; ++s) n += *worldNameAt(g, s) != 0;
    return n > 1;
}

}  // namespace app
