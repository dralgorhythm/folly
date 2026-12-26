#pragma once
// The Starters (issue C03 #164; design L15, 16.11): a Starter card makes a Ground and deals the kit it plays. The data is each
// Starter's brief in content/deck/cards.json, checked and baked by tools/starters.py into StarterTable.inc; this file is its shape and
// the one function that deals it. Each names its factory kit (C09) and carries its key, scale and progression (H06).
#include <stdint.h>

#include "app/FactoryKits.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// A lane of a Starter: the lane head and steps it plays. Its sound is the kit's (app/FactoryKits.h): lane i plays the kit's sound i.
struct __attribute__((packed)) StarterLane {
    Role role;            // the kit's sound's role: the lane's Energy response (PITCH is resolved from it by tools/starters.py into `pitch`)
    uint8_t mute : 1;
    uint8_t thin : 7;     // the lane head's `rests`, 0..100: how much of it THIN has at rest when the song starts
    int16_t level;        // COLOUR LEVEL when it starts a song, 0.1 dB: the Starter's mix (the sound's trim is only its role's loudness)
    int16_t bare;         // ... on its factory kit, when it names a card kit the card does not have (StarterDef::cardKit)
    int8_t pan;           // where it stands on the card's kit, -100..100: a kit leaves PAN to the player, and a song has a stage
    uint8_t source, world, channel, combine;   // Source; a world source's slot, channel and Combine. No world: EUCLID's hits and rotation, the lane FOLLOW
                          // follows, a phrase's ROTATE and (combine) RATE, or a chord's STRUM; combine is then the lane's ARP: mode, rate << 3, octaves - 1 << 6
    uint8_t len, root, gate, pitch;            // steps, MIDI root, gate in 32nds of a step, app::Follow
    int8_t base;
    uint8_t range;
    int8_t lean;          // the lane head's: every hit that late, ticks, whatever plays it (a late snare)
    int8_t accent;        // the lane head's: every third step lifted, or under 0 the beats (app/Accent.h)
    uint8_t prob;
    uint8_t chord;        // a kChords index locked on every hit (LS_CHORD), 0 none
    const char* hits;     // X accent, x hit, o ghost, 2 3 4 a ratchet, y every second pass, z every fourth, _ holds the hit before it a step more, . rest; repeated over `len` (on a lane a World plays alone: what it plays when it comes out)
    const char* when;     // beside `hits` or the phrase's, step by step: the ENERGY levels a hit plays at (tools/starters.py `when`); "" every level
    uint16_t note0;       // its notes in kStarterNotes: one per hit, repeated
    uint8_t nNotes;
    uint16_t phrase;      // the factory phrase it plays (app/FactoryPhrases.h id, SOURCE = PHRASE), 0 none
    uint8_t rate;         // PhraseRate its own steps play at (SOURCE's RATE), and over its bits the slot it rides, as LaneHead::rates has them
};

struct StarterWorld {
    core::UnitId type;    // kNoUnit: the slot stays empty (a world this build lacks; its lanes play their steps)
    uint8_t knobs[cap::kWorldKnobs];
    uint8_t mischief, quantize, cycle, hear;
    uint32_t seed;
};

struct StarterChords {
    ChordSlot prog[cap::kPhraseChords];
    uint8_t n, rate, stack, spread, wander;
    uint8_t own;   // where its chords' own lengths, pushes, stacks and bass notes begin in kStarterOwns, `n` of them; 0: every chord as the Ground has it
};

// A Starter's next part: the Ground after its first, with the same kit, key and worlds. Its chords and energy, and the lanes that play
// something else there (one with no hits is silent); every other lane plays what it plays in the first.
struct StarterChange {
    uint8_t lane;         // 0-based
    StarterLane plays;
};
struct StarterPart {
    uint8_t rest;
    StarterChords chords;
    uint16_t change0;     // its rows in kStarterChanges
    uint8_t nChanges;
};

struct StarterDef {
    uint16_t card;        // its id in the deck (app/Cards.h)
    const char* name;     // its name as PROJECTS and the song made from it show it
    uint8_t kit;          // its factory kit (app/FactoryKits.h)
    uint8_t loud;         // how loud it plays (Project::loud), on its card kit where it names one
    const char* cardKit;  // the card's kit it plays instead when the device read one of that name (app/Kit.h KitBank), or null: the same roles on the factory kit's lanes
    uint16_t bpm;
    uint8_t swing, rest, bars;
    uint16_t lane0;       // its lanes in kStarterLanes (lane 1 first); the lanes after them stay empty
    uint8_t nLanes;
    StarterWorld worlds[cap::kWorldSlots];
    uint8_t key, scale;   // the project's, when the Starter starts one (kit): a Ground has no key of its own (H06)
    StarterChords chords;
    uint8_t part0, nParts;   // its next parts in kStarterParts, dealt onto the Grounds after its own when it starts a song
    uint16_t hand[cap::kHandSlots];   // the cards it deals (app/Cards.h ids), lane key 1 first; 0 an empty slot. With `kit` only: a hand is the project's
};

// A Starter Pack: so many Starters, one after the other in kStarters, under one name.
struct StarterPack {
    const char* name;
    uint8_t count;
};

// A note of kStarterNotes: a position as the lane counts, and (a brief's "3#" or "4b") one semitone over or under it, kept apart by kStarterAbove
// so one byte holds both: a position is within lim::kNote.
constexpr int kStarterAbove = 64;   // count-ok: past twice lim::kNote's 24, inside an int8
constexpr int starterAbove(int v) { return v > kStarterAbove / 2 ? 1 : v < -kStarterAbove / 2 ? -1 : 0; }
constexpr int starterNotch(int v) { return v - kStarterAbove * starterAbove(v); }
static_assert(lim::kNote.hi < kStarterAbove / 2 && -lim::kNote.lo < kStarterAbove / 2 && kStarterAbove + lim::kNote.hi <= INT8_MAX, "a position and a semitone over or under it fit one int8 of kStarterNotes");

#include "app/StarterTable.inc"   // kStarterNotes, kStarterLanes, kStarterChanges, kStarterParts, kStarters, kStarterPacks: generated, never edited by hand

constexpr int kStarterCount = (int)(sizeof(kStarters) / sizeof(kStarters[0]));

constexpr int kStarterPackCount = (int)(sizeof(kStarterPacks) / sizeof(kStarterPacks[0]));
// Where Starter `i` (of kStarters) stands: its pack, the pack's first Starter, and how many it holds.
struct PackPlace { int pack, first, count; };
constexpr PackPlace packOf(int i) {
    int first = 0, p = 0;
    while (p < kStarterPackCount - 1 && i >= first + kStarterPacks[p].count) first += kStarterPacks[p++].count;
    return {p, first, kStarterPacks[p].count};
}
constexpr int packFirst(int pack) {
    int first = 0;
    for (int p = 0; p < pack; ++p) first += kStarterPacks[p].count;
    return first;
}

// Gives the hits of the lane's first `len` steps the ENERGY levels `when` says (StarterLane::when), repeated; "" changes nothing.
void dealWindows(Ground& g, int lane, int len, const char* when);
const StarterDef* starterByCard(uint16_t card);   // nullptr: not a Starter
// Starter `card` makes Ground `ground` (progression, worlds, lane heads and steps). With `kit` it starts a song: its
// factory kit on the lanes (sounds and effects, by applyKit's rules; the Starter's mutes), its hand of cards, and the project's key, scale, tempo and
// swing, which every Ground follows; its next parts go on the Grounds after `ground`. `kits` holds the card's, for a Starter that names one. Without `kit`, the Ground has the Starter's tempo and swing as its own and the rest of the song stays. False, and nothing changes, when `card` is not a Starter. Main loop only: the caller
// holds the audio (AudioHold) when the project is playing, as for any load.
bool dealStarter(Project& pj, uint16_t card, int ground, bool kit, const KitBank* kits = nullptr);

// PROJECTS' EMPTY SONG on a new project: a sound to play on every lane, each where its role sits, and sixteen steps with nothing on them.
constexpr int kEmptySongKit = 14;   // VENDING MACHINE: the one factory kit where all ten lanes answer a tap (LAST CAROUSEL has ten too, and its pad is silent on a short one)
void emptySong(Project& pj);

}  // namespace app
