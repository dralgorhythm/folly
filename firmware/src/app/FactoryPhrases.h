#pragma once
// The factory phrases: content/phrases/factory.json, baked by tools/phrases.py. The firmware compiles in one of each KIND and those a Starter names, so both work without a card; the rest are card files (/FOLLY/PHRASES/*.PHR). DBOY_ALL_PHRASES (a host build) has every one.
// Kept packed (about 50 B, not 528 B) and unpacked into a PhraseBank at start-up, never while playing.
#include <stdint.h>

#include "app/Model.h"
#include "app/Roles.h"

namespace app {

class PhraseBank;

// Never read on the audio path.
struct __attribute__((packed)) FactoryPhraseDef {
    uint16_t id;          // stable, append-only, 1..kFactoryPhraseIdMax
    Role kind;            // a phrase KIND (isPhraseKind)
    const char* name;     // at most kPhraseName - 1 characters
    const char* hits;     // a step a character: X x o 2 3 4 . and _ (hold one step more)
    uint16_t note0;       // first in kPhraseNotes, one per hit, repeated
    uint8_t nNotes;
    uint16_t micro0;      // in kPhraseMicro, likewise
    uint8_t nMicro;
    uint16_t prob0;       // in kPhraseProb, likewise
    uint8_t nProb;
    uint8_t gate;         // 32nds of a step; 0: a new lane's
};

constexpr uint16_t kFactoryPhraseIdMax = 999;
constexpr uint16_t kCardPhraseId0 = kFactoryPhraseIdMax + 1;     // the card's /PHRASES count up from here

int factoryPhraseCount();
// Sanitized. False: out of range.
bool factoryPhrase(int i, Phrase& out);
// False: not compiled in.
bool factoryPhraseById(uint16_t id, Phrase& out);
// Ids `bank` already holds win. Returns how many went in.
int addFactoryPhrases(PhraseBank& bank);

}  // namespace app
