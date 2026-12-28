// A World's short name: "FIRE FLY 1" is FIREFLIES' first channel. The screen never shows its place (A to D), and names
// no World that is alone in its Ground.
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
// Four letters; three and a number if the World is there twice; "" for an empty slot
inline Str<8> worldWord(const Ground& g, int slot) {
    constexpr int kLetters = 4;
    Str<8> out;
    const char* const name = worldNameAt(g, slot);
    bool twice = false;
    for (int s = 0; s < cap::kWorldSlots; ++s)
        twice = twice || (s != slot && *name && !strcmp(worldNameAt(g, s), name));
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

}   // namespace app
