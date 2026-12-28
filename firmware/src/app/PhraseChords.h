// The chords of a card's MIDI file, beside its phrase: a Ground's progression without the player's settings (WANDER,
// STACK, SPREAD).
#pragma once
#include <stdint.h>

#include "app/Model.h"

namespace app {

struct PhraseChords {
    ChordSlot slots[cap::kPhraseChords];
    uint8_t length;   // 0: the file has none
    uint8_t rate;   // bars per chord
};

inline void takeChords(Progression& pg, const PhraseChords& c) {
    for (int i = 0; i < cap::kPhraseChords; ++i) pg.slots[i] = c.slots[i];
    for (ChordOwn& o : pg.own) o = ChordOwn{};   // each a bar, as the Ground stacks them
    pg.length = c.length;
    pg.rate = c.rate;
    pg.advance = ADV_BAR;   // the file says when they change
}

}   // namespace app
