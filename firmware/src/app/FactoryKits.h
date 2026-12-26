#pragma once
// The factory kits (issue C09 #337; design 16.3, 16.7a, 16.11): one sound world per Starter, named as its Starter. The data is
// content/kits/factory.json, checked and baked by tools/starters.py into KitTable.inc; this file is its shape and the functions that build
// a kit from it. A factory kit costs no RAM: it is built from flash when a Starter deals it, or into a Kit (app/Kit.h) when one is wanted whole.
#include <stdint.h>

#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// One value a kit sets on a sound after its preset: `key` below kSetColour is the engine's ParamDef index, above it COLOUR's.
constexpr uint8_t kSetColour = 0x80;
static_assert(cap::kSoundParams <= kSetColour && cap::kColourParams <= 0x100 - kSetColour, "a set's key holds either index");
// Packed (the set, sound and Starter lane tables): read once per deal, never on the audio path, smaller on the board.
struct __attribute__((packed)) KitSet {
    uint8_t key;
    int16_t value;   // ParamDef units, as the sound stores them
};

// A sound of a factory kit: an engine's own preset by name (engines/<Engine>.cpp kPresets), then its sets.
struct __attribute__((packed)) KitSoundDef {
    core::UnitId engine;
    const char* preset;
    Role role;
    uint8_t voices;
    uint16_t set0;   // its sets in kKitSets
    uint8_t nSets;
    uint8_t loud;    // COLOUR's LOUD (engines/ColourParams.h)
};

// One value of a kit's effects over their defaults, as the project stores it (app/FxSettings.h: the view, its value index, the number).
struct __attribute__((packed)) KitFx {
    uint8_t view, index, value;
};

struct FactoryKitDef {
    uint8_t id;          // stable, append-only (a Starter's brief names it)
    const char* name;    // as the kit's name on the device
    uint16_t sound0;     // its sounds in kKitSounds, lane 1 first; the lanes after them have none: silent in a song made from the kit, their own when it is swapped in (app/Kit.h)
    uint16_t fx0;        // its effects in kKitFx
    uint8_t nSounds;
    uint8_t nStarter;    // the first of them, that the Starters were written for: a lane a Starter plays past them is silent (app/Starters.cpp)
    uint8_t nFx;
    uint8_t group;       // kKitGroups (app/Kit.h)
};

#include "app/KitTable.inc"   // kKitSets, kKitSounds, kKitFx, kFactoryKits: generated, never edited by hand

constexpr int kFactoryKitCount = (int)(sizeof(kFactoryKits) / sizeof(kFactoryKits[0]));

// A new sound playing the engine's own preset `name`. False when there is none: the sound is then the engine's plain one. A new engine needs
// its line in presetValues (FactoryKits.cpp).
bool enginePreset(Sound& s, core::UnitId engine, const char* name);
// PRISM has no LFO. The vibrato that a row of its presets or a kit's data asks for (LFO RATE, LFO DEPTH) is one of the lane's movers: a sine on PITCH from
// each note. Whoever makes a sound from such data calls this once.
void vibratoMoves(Sound& s);
void defaultSampler(int16_t* params);   // a new sampler sound's values (Sound::params): the lane pages, and GLOBAL (its level and bend range)
const FactoryKitDef* factoryKit(int id);   // nullptr: no such kit
// Lane `lane`'s sound of kit `k` (silent past its sounds), with a new sound's MIDI channel and note (applyKitSound keeps the lane's own).
// False when its preset is not found: the sound is then the engine's plain one.
bool factoryKitSound(const FactoryKitDef& k, int lane, Sound& out);
// Kit `k`'s effects: the defaults, then what it sets.
void factoryKitFx(const FactoryKitDef& k, FxSettings& out);
// The whole kit, its effects too. False when there is no kit `id`.
bool factoryKitInto(int id, Kit& out);

}  // namespace app
