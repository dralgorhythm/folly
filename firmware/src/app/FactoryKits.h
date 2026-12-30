#pragma once
// The factory kits, one per Starter: content/kits/factory.json, baked into flash by tools/starters.py (KitTable.inc).
#include <stdint.h>

#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace app {

// A change on top of the sound's preset: below kSetColour `key` is the engine's ParamDef index, above it COLOUR's,
// kSetChoke: the CHOKE group.
constexpr uint8_t kSetColour = 0x80, kSetChoke = 0xFF;
static_assert(cap::kSoundParams <= kSetColour && cap::kColourParams <= kSetChoke - kSetColour,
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

// Laid over the defaults, as the project stores it.
struct __attribute__((packed)) KitFx {
    uint8_t view, index, value;
};

struct FactoryKitDef {
    uint8_t id;   // append-only
    const char* name;
    // in kKitSounds, lane 1 first; later lanes are silent in a new song, and keep their sounds in a swap
    uint16_t sound0;
    uint16_t fx0;   // in kKitFx
    uint8_t nSounds;
    uint8_t nStarter;   // how many the Starters were written for: a lane a Starter plays past them is silent
    uint8_t nFx;
    uint8_t group;
};

#include "app/KitTable.inc"   // generated

constexpr int kFactoryKitCount = (int)(sizeof(kFactoryKits) / sizeof(kFactoryKits[0]));

// False: no such preset; the sound is the engine's plain one. A new engine needs a line in presetValues
// (FactoryKits.cpp).
bool enginePreset(Sound& s, core::UnitId engine, const char* name);
// PRISM has no LFO: turns its rows' LFO RATE and DEPTH into a mover on PITCH. Call once on any sound made from such
// data.
void vibratoMoves(Sound& s);
void defaultSampler(int16_t* params);   // Sound::params: the lane pages and GLOBAL
constexpr int kSamplerStartLoud = 18;   // COLOUR LOUD: the middle of the sample packs' (content/kits/card.json)
// 0.1 dB, from the packs' level of a role (tools/sample_pack.py LEVELS) to its level in a song
// (content/engines/presets.json "targets").
int samplerStartTrim(uint8_t role);
const FactoryKitDef* factoryKit(int id);   // or nullptr
// Silent past the kit's sounds; MIDI channel and note are a new sound's. False: preset not found, the engine's plain
// sound.
bool factoryKitSound(const FactoryKitDef& k, int lane, Sound& out);
void factoryKitFx(const FactoryKitDef& k, FxSettings& out);
// False: no kit `id`.
bool factoryKitInto(int id, Kit& out);

}   // namespace app
