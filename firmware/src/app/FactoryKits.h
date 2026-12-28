#pragma once
// The factory kits, one per Starter: content/kits/factory.json, baked by tools/starters.py into KitTable.inc. Built
// from flash, no RAM.
#include <stdint.h>

#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// Set after the sound's preset: `key` below kSetColour is the engine's ParamDef index, above it COLOUR's.
constexpr uint8_t kSetColour = 0x80;
static_assert(cap::kSoundParams <= kSetColour && cap::kColourParams <= 0x100 - kSetColour,
              "a set's key holds either index");
// Packed: read once per deal, never on the audio path.
struct __attribute__((packed)) KitSet {
    uint8_t key;
    int16_t value;   // ParamDef units
};

// An engine's own preset by name, then its sets.
struct __attribute__((packed)) KitSoundDef {
    core::UnitId engine;
    const char* preset;
    Role role;
    uint8_t voices;
    uint16_t set0;   // in kKitSets
    uint8_t nSets;
    uint8_t loud;
};

// Over the defaults, as the project stores it.
struct __attribute__((packed)) KitFx {
    uint8_t view, index, value;
};

struct FactoryKitDef {
    uint8_t id;   // append-only
    const char* name;
    // in kKitSounds, lane 1 first; the lanes after them are silent in a new song, and keep their own in a swap
    uint16_t sound0;
    uint16_t fx0;   // in kKitFx
    uint8_t nSounds;
    uint8_t nStarter;   // those the Starters were written for: a lane a Starter plays past them is silent
    uint8_t nFx;
    uint8_t group;
};

#include "app/KitTable.inc"   // generated

constexpr int kFactoryKitCount = (int)(sizeof(kFactoryKits) / sizeof(kFactoryKits[0]));

// False: no such preset, and the sound is the engine's plain one. A new engine needs its line in presetValues
// (FactoryKits.cpp).
bool enginePreset(Sound& s, core::UnitId engine, const char* name);
// PRISM has no LFO: its rows' LFO RATE and DEPTH become a mover on PITCH. Whoever makes a sound from such data must
// call this once.
void vibratoMoves(Sound& s);
void defaultSampler(int16_t* params);   // Sound::params: the lane pages and GLOBAL
const FactoryKitDef* factoryKit(int id);   // or nullptr
// Silent past the kit's sounds. MIDI channel and note are a new sound's. False: its preset is not found, and the sound
// is the engine's plain one.
bool factoryKitSound(const FactoryKitDef& k, int lane, Sound& out);
void factoryKitFx(const FactoryKitDef& k, FxSettings& out);
// False: there is no kit `id`.
bool factoryKitInto(int id, Kit& out);

}   // namespace app
