#pragma once
// The factory phrases (issue F04 #310; design section 15, palette 16.11). The data is content/phrases/factory.json, checked and baked
// by tools/phrases.py: the firmware compiles in only a few (PhraseTable.inc: the builtin ones, one of each KIND, so a card-less instrument
// still scrolls, and those a Starter names, so it plays without a card); the rest are card files (/PHRASES/FACTORY/*.PHR) that board::Card::loadPhrases reads with their ids. A host build with
// DBOY_ALL_PHRASES compiles in every one (PhraseTableAll.inc): tests, and the baker of those files. Each phrase is kept as the step
// characters the tool documents (about 50 B, not the 528 B Phrase) and unpacked into a PhraseBank at start-up, never while playing.
#include <stdint.h>

#include "app/Model.h"
#include "app/Roles.h"

namespace app {

class PhraseBank;

// Packed: read once at start-up, never on the audio path, smaller on the board.
struct __attribute__((packed)) FactoryPhraseDef {
    uint16_t id;          // stable, append-only, 1..kFactoryPhraseIdMax
    Role kind;            // a phrase KIND (isPhraseKind)
    const char* name;     // at most kPhraseName - 1 characters
    const char* hits;     // a step a character, its length the phrase's: X x o 2 3 4 . and _ (hold one step more)
    uint16_t note0;       // its notes in kPhraseNotes, one per hit, repeated
    uint8_t nNotes;
    uint16_t micro0;      // its micro in kPhraseMicro, the same way
    uint8_t nMicro;
    uint16_t prob0;       // its chances in kPhraseProb, the same way
    uint8_t nProb;
    uint8_t gate;         // a hit's gate in 32nds of a step; 0: a new lane's
};

constexpr uint16_t kFactoryPhraseIdMax = 999;                    // the factory's ids
constexpr uint16_t kCardPhraseId0 = kFactoryPhraseIdMax + 1;     // the card's (/PHRASES, board::Card::loadPhrases) count up from here

int factoryPhraseCount();
// Phrase `i` (0..factoryPhraseCount() - 1) unpacked into `out`, sanitized. False for an i out of range.
bool factoryPhrase(int i, Phrase& out);
// The phrase with that id, the same way. False when this build doesn't compile it in (a card file holds it).
bool factoryPhraseById(uint16_t id, Phrase& out);
// Every factory phrase into `bank` (the first ids it holds win); how many went in.
int addFactoryPhrases(PhraseBank& bank);

}  // namespace app
