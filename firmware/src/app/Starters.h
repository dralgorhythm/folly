#pragma once
// The twelve Starters (issue C03 #164; design L15, 16.11): a Starter card makes a Ground and deals the kit it plays. The data is each
// Starter's brief in content/deck/cards.json, checked and baked by tools/starters.py into StarterTable.inc; this file is its shape and
// the one function that deals it. Kits are named engine presets until C09 gives kit ids. Each carries its key, scale and progression (H06).
#include <stdint.h>

#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// One value a Starter sets on a sound after its preset: `key` below kSetColour is the engine's ParamDef index, above it COLOUR's.
constexpr uint8_t kSetColour = 0x80;
static_assert(cap::kSoundParams <= kSetColour && cap::kColourParams <= 0x100 - kSetColour, "a set's key holds either index");
// Packed (both tables): read once per deal, never on the audio path, and 0.7 KB smaller on the board.
struct __attribute__((packed)) StarterSet {
    uint8_t key;
    int16_t value;   // ParamDef units, as the sound stores them
};

// A lane of a Starter: its sound (an engine's own preset by name, then its sets) and the lane head and steps it plays.
struct __attribute__((packed)) StarterLane {
    core::UnitId engine;
    const char* preset;   // the engine's own preset (engines/<Engine>.cpp kPresets)
    Role role;            // what PITCH follows (resolved by tools/starters.py into `pitch`)
    uint8_t voices, mute;
    uint8_t source, world, channel, combine;   // Source; a world source's slot, channel and Combine
    uint8_t len, root, gate, pitch;            // steps, MIDI root, gate in 32nds of a step, app::Follow
    int8_t base;
    uint8_t range;
    int8_t micro;         // every hit's timing offset, ticks (a late snare)
    uint8_t prob;
    uint8_t chord;        // a kChords index locked on every hit (LS_CHORD), 0 none
    const char* hits;     // X accent, x hit, o ghost, 2 3 4 a ratchet, . rest; repeated over `len` ("" on a lane the world plays alone)
    uint16_t note0;       // its notes in kStarterNotes: one per hit, repeated
    uint8_t nNotes;
    uint16_t set0;        // its sets in kStarterSets
    uint8_t nSets;
};

struct StarterWorld {
    core::UnitId type;    // kNoUnit: the slot stays empty (a world this build lacks; its lanes play their steps)
    uint8_t knobs[cap::kWorldKnobs];
    uint8_t mischief, quantize, cycle, hear;
    uint32_t seed;
};

struct StarterDef {
    uint16_t card;        // its id in the deck (app/Cards.h)
    uint16_t bpm;
    uint8_t swing, rest, bars;
    uint16_t lane0;       // its lanes in kStarterLanes (lane 1 first); the lanes after them stay empty
    uint8_t nLanes;
    StarterWorld worlds[cap::kWorldSlots];
    uint8_t key, scale;   // the project's, when the Starter starts one (kit): a Ground has no key of its own (H06)
    ChordSlot prog[cap::kChordSlots];
    uint8_t nChords, rate, stack, spread, wander;
};

#include "app/StarterTable.inc"   // kStarterSets, kStarterNotes, kStarterLanes, kStarters: generated, never edited by hand

constexpr int kStarterCount = (int)(sizeof(kStarters) / sizeof(kStarters[0]));

const StarterDef* starterByCard(uint16_t card);   // nullptr: not a Starter
// Starter `card` makes Ground `ground` (its own tempo and swing, progression, worlds, lane heads and steps) and, with `kit`, deals its
// sounds onto the lanes (a lane it leaves empty is silent) and sets the project's key and scale: a song started from it. False, and nothing changes, when `card` is not a Starter. Main loop only: the caller
// holds the audio (AudioHold) when the project is playing, as for any load.
bool dealStarter(Project& pj, uint16_t card, int ground, bool kit);

}  // namespace app
