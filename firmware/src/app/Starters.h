#pragma once
// Data: content/deck/cards.json, baked by tools/starters.py into StarterTable.inc.
#include <stdint.h>

#include "app/FactoryKits.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// Lane i plays the kit's sound i (app/FactoryKits.h).
struct __attribute__((packed)) StarterLane {
    Role role;   // tools/starters.py resolves PITCH from it into `pitch`
    uint8_t mute : 1;
    uint8_t thin : 7;   // the lane head's `rests`, 0..100
    int16_t level;   // COLOUR LEVEL when it starts a song, 0.1 dB
    int16_t bare;   // the same on its factory kit, when the card lacks cardKit
    int8_t pan;   // on the card's kit, -100..100: a kit leaves PAN to the player
    // Source, then by source: a World's slot, channel and Combine; EUCLID's hits and rotation; the lane FOLLOW follows;
    // a phrase's ROTATE and (combine) RATE; steps: a chord's STRUM. With an ARP, combine is its mode, rate << 3 and
    // (octaves - 1) << 6.
    uint8_t source, world, channel, combine;
    uint8_t len, root, gate, pitch;   // steps, MIDI root, gate in 32nds of a step, app::Follow
    int8_t base;
    uint8_t range;
    int8_t lean;   // ticks every hit is late
    int8_t accent;   // every third step lifted, or below 0 the beats (app/Accent.h)
    uint8_t prob;
    uint8_t chord;   // a kChords index locked on every hit, 0 none
    // X accent, x hit, o ghost, 2 3 4 a ratchet, y every second pass, z every fourth, _ holds the hit before it a step
    // more, . rest; repeated over `len`
    const char* hits;
    const char* when;   // the ENERGY levels a hit plays at, one per step; "" every level
    uint16_t note0;   // in kStarterNotes: one per hit, repeated
    uint8_t nNotes;
    uint16_t phrase;   // app/FactoryPhrases.h id, 0 none
    uint8_t rate;   // PhraseRate of its steps, and over its bits the slot it rides, as LaneHead::rates
};

struct StarterWorld {
    core::UnitId type;   // kNoUnit: the slot stays empty and its lanes play their steps
    uint8_t knobs[cap::kWorldKnobs];
    uint8_t mischief, quantize, cycle, hear;
    uint32_t seed;
};

struct StarterChords {
    ChordSlot prog[cap::kPhraseChords];
    uint8_t n, rate, stack, spread, wander;
    // first of its `n` rows in kStarterOwns, its chords' own settings; 0: every chord as the Ground has it
    uint8_t own;
};

// The Starter's next part: the same kit, key and worlds, and the lanes that change (one with no hits is silent).
struct StarterChange {
    uint8_t lane;
    StarterLane plays;
};
struct StarterPart {
    uint8_t rest;
    StarterChords chords;
    uint16_t change0;
    uint8_t nChanges;
};

struct StarterDef {
    uint16_t card;
    const char* name;
    uint8_t kit;
    uint8_t loud;   // Project::loud, on its card kit where it names one
    // the card's kit it plays if there (app/Kit.h KitBank), or null. Same roles as the factory kit's
    const char* cardKit;
    uint16_t bpm;
    uint8_t swing, rest, bars;
    uint8_t hears;   // Project::hears
    uint16_t lane0;
    uint8_t nLanes;
    StarterWorld worlds[cap::kWorldSlots];
    uint8_t key, scale;   // the project's, when it starts a song
    StarterChords chords;
    uint8_t part0, nParts;   // next parts in kStarterParts, for the Grounds after its own
    uint16_t hand[cap::kHandSlots];   // app/Cards.h ids, lane key 1 first; 0 empty. Only when it starts a song
};

struct StarterPack {
    const char* name;
    uint8_t count;
};

// A position, plus or minus kStarterAbove when it is a semitone over or under it ("3#", "4b").
constexpr int kStarterAbove = 64;   // past twice lim::kNote's 24, inside an int8
constexpr int starterAbove(int v) { return v > kStarterAbove / 2 ? 1 : v < -kStarterAbove / 2 ? -1 : 0; }
constexpr int starterNotch(int v) { return v - kStarterAbove * starterAbove(v); }
static_assert(lim::kNote.hi < kStarterAbove / 2 && -lim::kNote.lo < kStarterAbove / 2 &&
                  kStarterAbove + lim::kNote.hi <= INT8_MAX,
              "a position and a semitone over or under it fit one int8 of kStarterNotes");

#include "app/StarterTable.inc"   // generated, never edited by hand

constexpr int kStarterCount = (int)(sizeof(kStarters) / sizeof(kStarters[0]));

constexpr int kStarterPackCount = (int)(sizeof(kStarterPacks) / sizeof(kStarterPacks[0]));
struct PackPlace {
    int pack, first, count;
};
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

// Limits the hits of the lane's first `len` steps to the ENERGY levels of `when`, repeated; "" changes nothing.
void dealWindows(Ground& g, int lane, int len, const char* when);
const StarterDef* starterByCard(uint16_t card);   // nullptr: not a Starter
// With `kit` it starts a song: also its kit (`kits` holds the card's), hand, key, tempo and swing, and its next parts
// on the Grounds after. Without, only Ground `ground` changes. False: `card` is not a Starter. Main loop only: the
// caller must hold the audio (AudioHold) when the project is playing.
bool dealStarter(Project& pj, uint16_t card, int ground, bool kit, const KitBank* kits = nullptr);

constexpr int kEmptySongKit = 14;   // VENDING MACHINE: the one factory kit where all ten lanes answer a short tap
void emptySong(Project& pj);

}   // namespace app
