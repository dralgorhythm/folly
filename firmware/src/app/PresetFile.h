#ifndef __APP_PRESET_FILE_H
#define __APP_PRESET_FILE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/OldSynth.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "app/WaveLib.h"
#include "core/Capacity.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

// The preset library on the card (docs/PRESETS_AND_WAVETABLES.md): one small file per preset (*.PRS), the library's in /FOLLY/PRESETS and the player's in /MY FOLLY/PRESETS, with an INDEX.PIX that
// lists them (id, engine, role, voices, banks, name, file name: 64 bytes each). The firmware keeps only the index in memory and reads a preset's
// file when it is previewed or loaded. The index is a cache of the folder: it records a fingerprint of the folder's listing (names, sizes, dates),
// and when that no longer matches (a file was added, replaced or removed) the firmware reads the files again and rewrites it.
// One format for every engine (C06 #334, design section 16.3): version 2, 256 bytes, the engine's id and its values by ParamDef index, COLOUR, a
// role. Version 1 (148 bytes, CATHODE only) is not read since #368. The DELAY and REVERB sends are what plays until COLOUR's own take over
// (X04 2b): loading a preset writes both (BrowseMode::load). The firmware
// writes version 2 only. tools/prs.py reads both. Every number is little endian. Everything read from the card is checked: a file
// that fails is skipped.
namespace app {

constexpr int kPresetSize = 256;           // a version 2 file: what the firmware writes for a sound with no movers of its own
constexpr int kPresetMoving = 320;         // ... and for one with some: the same, its movers before the CRC (W100)
constexpr int kPresetMaxBytes = kPresetMoving;
constexpr bool presetSizeOk(uint32_t n) { return n == (uint32_t)kPresetSize || n == (uint32_t)kPresetMoving; }
constexpr int kPresetIndexHeader = 16;
constexpr int kPresetIndexEntry = 64;
constexpr int kPresetIndexVersion = 5;      // 5: the factory's second range, which an older build leaves out of an index it writes
constexpr int kPresetCap = 1024;           // presets on the card the firmware lists (64 KB of the index)

// ---- whose a preset is, by its number (docs/PRESETS_AND_WAVETABLES.md has the ranges). presetOwner is the one place that knows: everything else asks
// it (tools/preset_owner_lint.py). A number never changes meaning.
constexpr int kPresetIdMin = 10;           // 0..2 were the first built-in ones (3..9 stay unused)
constexpr int kPresetBuiltinFirst = 900;   // the engines' own presets, built in (app/Params.cpp kEnginePresets); never a card file's
constexpr int kPresetBuiltins = 100;       // ... and the numbers kept for them
constexpr int kPresetFirstUser = kPresetBuiltinFirst + kPresetBuiltins;   // a preset saved on the Drumboy gets the next id from here
constexpr int kPresetUserMax = 32000;
constexpr int kPresetFactoryMore = 32001;  // the factory's second range: every build before it refuses these files, and shows no name for one in a song
constexpr int kPresetFactoryMoreMax = 32767;   // (past it a project's int16 reads as below 0, which is none. 32768..65534 is kept for a third range)
enum class PresetOwner : uint8_t { None, Factory, BuiltIn, Player };
constexpr PresetOwner presetOwner(int id) {
    if (id < kPresetIdMin) return PresetOwner::None;
    if (id < kPresetBuiltinFirst) return PresetOwner::Factory;
    if (id < kPresetFirstUser) return PresetOwner::BuiltIn;
    if (id <= kPresetUserMax) return PresetOwner::Player;
    return id >= kPresetFactoryMore && id <= kPresetFactoryMoreMax ? PresetOwner::Factory : PresetOwner::None;
}
// The list's order: by whose, then by number, so the factory's two ranges stand together and the player's newest is last.
constexpr int32_t presetOrder(int id) { return (int32_t)presetOwner(id) * 65536 + id; }
// A factory number's place in a table of them all; 0 for any other (and for none of them).
constexpr int presetFactorySlot(int id) {
    return presetOwner(id) != PresetOwner::Factory ? 0 : id < kPresetFactoryMore ? id : id - kPresetFactoryMore + kPresetBuiltinFirst;
}
constexpr int kPresetFactorySlots = presetFactorySlot(kPresetFactoryMoreMax) + 1;

constexpr int kPresetNameMax = 20;
constexpr int kPresetFileMax = 31;         // the file name, with its .PRS
constexpr int kPresetSampleMax = 63;       // the lasting name of the card sample a preset plays ("ATTIC RIDE/Cymbal Bell.wav")
constexpr int kPresetVoicesMax = 5;        // a sound's voices a preset may ask for: 1..5
constexpr int kPresetSends = 3;            // DELAY, REVERB, CHORUS
constexpr int kPresetBanks = 2;            // CATHODE's oscillators that can play a wavetable bank: OSC 1, OSC 2
constexpr int kPresetPlace = 2;            // where a sound sits on the shelf: bright (1 dark..255), length (1 short..255); 0: no place
constexpr const char* kPresetIndexName = "INDEX.PIX";

// What the list needs: BROWSE draws these without opening any file.
struct PresetInfo {
    uint16_t id;
    UnitId engine;
    uint8_t role, voices;                  // role: app::Role
    uint8_t bank[kPresetBanks];            // CATHODE: the wavetable bank OSC 1 / OSC 2 plays (catalogue number), 255 none
    char name[kPresetNameMax + 2];
    char file[kPresetFileMax + 1];
    uint8_t place[kPresetPlace];
};

// A preset in full, as the files hold it (a version 1 file converted).
struct PresetRecord {
    uint16_t id;
    UnitId engine;
    uint8_t role, voices;
    uint8_t bank[kPresetBanks];
    uint8_t place[kPresetPlace];           // as measured (tools/sound_places.py); a saved sound: the one it was made from's
    char name[kPresetNameMax + 2];
    int16_t v[cap::kSoundParams];          // the engine's values by ParamDef index, as a Sound holds them (CATHODE: WAVE is 4 + a bank); past its count: 0
    char sample[kPresetSampleMax + 1];     // an engine that plays a sample (playsSample): the lasting name of a card sample (SampleLib::keyOf), "" = v[0] is a built-in one's number
    int16_t sampleAt;                      // ... its number on this card (presetLoad finds it), -1 none: v[0] plays. Not in the file
    int16_t colour[cap::kColourParams];    // COLOUR's, by its ParamDef index (loading keeps the lane's PAN and LEVEL; with PM_LEVEL in mask this LEVEL is the sound's trim)
    uint8_t send[kPresetSends];            // DELAY, REVERB, CHORUS sends (loading sets COLOUR's DELAY and REVERB from these)
    uint8_t mask;                          // PM_*: which of the effect settings below the preset carries, and PM_LEVEL
    uint8_t amp[kFxParams], delay[kFxParams], reverb[kFxParams], chorus[kFxParams];
    Mover movers[cap::kMovers];            // the sound's own (ofSound); the rest OFF
    bool moves() const { for (const Mover& m : movers) if (ofSound(m)) return true; return false; }
};
enum : uint8_t { PM_DELAY = 1, PM_REVERB = 2, PM_CHORUS = 4, PM_AMP = 8, PM_ALL = 15,
                 PM_LEVEL = 16,
                 PM_MATCHED = 32 };   // version 2 only: the preset's COLOUR LEVEL is its loudness match (a factory preset's trim to its role's
                                    // target, design 16.8 E4): loading makes it the sound's trim. LEVEL and PAN are always the lane's

// PM_MATCHED is the file's alone (never in a record): its DRIVE and BITS are today's. One without it that uses either is older, and parsing keeps
// its sound (engines/ColourParams.h). Written only where it matters, so every other file stays as it was.
enum class PresetParse : uint8_t { Ok, Size, Magic, Version, Crc, Field };

// CRC-32 (zlib's), in steps: state = presetCrcUpdate(state, bytes...) from 0xFFFFFFFF, the CRC is the complement.
inline uint32_t presetCrcUpdate(uint32_t c, const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        c ^= d[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
}
inline uint32_t presetCrc(const uint8_t* d, size_t n) { return ~presetCrcUpdate(0xFFFFFFFFu, d, n); }

inline uint16_t presetRd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t presetRd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline void presetWr16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void presetWr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

// A name: 1..20 printable ASCII characters, then zeros to the end of the field.
inline bool presetNameOk(const char* f, int cap) {
    int n = 0;
    while (n < cap && f[n]) {
        if (f[n] < 0x20 || f[n] > 0x7E) return false;
        ++n;
    }
    if (n < 1 || n > kPresetNameMax || f[0] == ' ') return false;
    for (int i = n; i < cap; ++i) if (f[i]) return false;
    return true;
}

// Whether a file name may be listed: 1..27 characters of A-Z a-z 0-9 space _ - . ( ) before ".PRS".
inline bool presetFileNameOk(const char* f) {
    const size_t n = strlen(f);
    if (n < 5 || n > (size_t)kPresetFileMax) return false;
    const char* e = f + n - 4;
    if (e[0] != '.' || (e[1] | 32) != 'p' || (e[2] | 32) != 'r' || (e[3] | 32) != 's') return false;
    for (const char* c = f; c < e; ++c) {
        const char ch = *c;
        const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == ' ' || ch == '_' || ch == '-' || ch == '.' || ch == '(' || ch == ')';
        if (!ok) return false;
    }
    return f[0] != '.';
}

// The file name a new preset is saved under: "<id> <name>.PRS", the name's characters outside the allowed set replaced by "_". At most 30 characters.
inline void presetFileNameFor(int id, const char* name, char out[kPresetFileMax + 1]) {
    int n = 0;
    if (id >= 10000) out[n++] = (char)('0' + (id / 10000) % 10);   // (four digits at least; the largest id has five)
    out[n++] = (char)('0' + (id / 1000) % 10);
    out[n++] = (char)('0' + (id / 100) % 10);
    out[n++] = (char)('0' + (id / 10) % 10);
    out[n++] = (char)('0' + id % 10);
    out[n++] = ' ';
    for (int i = 0; name[i] && i < kPresetNameMax && n < kPresetFileMax - 4; ++i) {
        const char ch = name[i];
        const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == ' ' || ch == '_' || ch == '-' || ch == '.' || ch == '(' || ch == ')';
        out[n++] = ok ? ch : '_';
    }
    memcpy(out + n, ".PRS", 5);
}

// The engines a preset may be for: one with a parameter table (CATHODE or a registry row; not COLOUR, not the sampler until its table lands).
inline const core::ParamDef* presetDefs(UnitId engine, int& n) {
    n = 0;
    if (engine == core::kNoUnit || engine == core::unit::Colour) return nullptr;
    const core::ParamDef* d = engines::paramsOf(engine, &n);
    if (!d || n > cap::kSoundParams) { n = 0; return nullptr; }
    return d;
}
inline bool presetIdOk(int id) { return presetOwner(id) == PresetOwner::Factory || presetOwner(id) == PresetOwner::Player; }   // (a card file's)
inline bool presetRoleOk(int role) { return role == (int)Role::None || isSoundRole((uint8_t)role); }

// The fields every file and index entry shares, checked.
inline bool presetHeadOk(int id, UnitId engine, int role, int voices, const uint8_t bank[kPresetBanks], const char* name) {
    int n = 0;
    return presetIdOk(id) && presetDefs(engine, n) && presetRoleOk(role) && voices >= 1 && voices <= kPresetVoicesMax &&
           (bank[0] == 255 || bank[0] < kWaveBanks) && (bank[1] == 255 || bank[1] < kWaveBanks) && presetNameOk(name, kPresetNameMax + 2);
}

// The record's banks: none (255). They were CATHODE's WAVE banks; a PRISM preset names its card bank in its BANK value.
inline void presetBanksOf(PresetRecord& r) {
    for (uint8_t& b : r.bank) b = 255;
}

// The effects bytes a file carries (amp, delay, reverb, chorus: 8 each), brought into their parameters' ranges.
inline void presetFxIn(const uint8_t* d, PresetRecord& r) {
    FxSettings fx;
    memset(&fx, 0, sizeof(fx));
    for (int i = 0; i < kFxParams; ++i) {
        fx.amp[0][i] = d[i];
        fx.delay[i] = d[kFxParams + i];
        fx.reverb[i] = d[2 * kFxParams + i];
        fx.chorus[i] = d[3 * kFxParams + i];
    }
    sanitizeFx(fx);
    for (int i = 0; i < kFxParams; ++i) {
        r.amp[i] = (uint8_t)fx.amp[0][i];
        r.delay[i] = (uint8_t)fx.delay[i];
        r.reverb[i] = (uint8_t)fx.reverb[i];
        r.chorus[i] = (uint8_t)fx.chorus[i];
    }
}

// COLOUR at its defaults (the built-in presets).
inline void presetColourDefaults(PresetRecord& r) {
    int n = 0;
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &n);
    for (int i = 0; i < cap::kColourParams; ++i) r.colour[i] = cd && i < n ? cd[i].def : 0;
}

// ---- version 1 (148 bytes, CATHODE only) is not read since CATHODE went (N-C5 #368): content/prism-migrated has each such file as version 2.

// ---- version 2: magic "DBPR", 2, id, engine, role, voices, value count, COLOUR count, place[2], name[24], sends[3], mask, amp[8], delay[8],
// reverb[8], chorus[8], COLOUR int16[16], values int16[72], CRC-32. A value or COLOUR entry past its count (a file older than an appended
// parameter) takes its default; every value is brought into its ParamDef's range. An engine that plays a sample (playsSample) keeps the lasting
// name of a card sample after its values, zero-ended: another card numbers its samples its own way. Its value 0 is then the built-in sample
// that plays where the card lacks it. A sound that moves by itself is 64 bytes longer: at 252 its movers' count and the bytes of one, then each
// (source, target, start, follow, depth, rate, skew, phase, fade), zeros to the CRC-32 in the last four.
constexpr int kPresetOffPlace = 14, kPresetOffName = 16, kPresetOffSends = 40, kPresetOffFx = 44, kPresetOffColour = 76;
constexpr int kPresetColours = 16;   // count-ok: COLOUR's room in the file, whatever a sound holds of it
static_assert(engines::colour::kOfSound <= kPresetColours, "a preset file holds the sound's own of COLOUR");
constexpr int kPresetOffValues = kPresetOffColour + 2 * kPresetColours;
static_assert(kPresetOffValues + 2 * cap::kSoundParams + 4 == kPresetSize, "the version 2 layout fills its 256 bytes");

// A file from before DRIVE was level-matched and BITS began at 10 bits, made to sound as it did (engines/ColourParams.h).
inline void presetFromOld(PresetRecord& r) {
    namespace col = engines::colour;
    if (const int t = col::driveTrim(r.colour[col::DRIVE])) {
        const int was = r.mask & PM_LEVEL ? r.colour[col::LEVEL] : 0;
        r.colour[col::LEVEL] = (int16_t)(was + t < lim::kTrim.hi ? was + t : lim::kTrim.hi);
        r.mask |= PM_LEVEL;
    }
    r.colour[col::BITS] = col::bitsFromOld(r.colour[col::BITS]);
}

// A sound the player saved from the synth before PRISM (their own ids only: the library has its translations): the PRISM sound nearest to it.
inline void presetFromOldSynth(PresetRecord& r, const int16_t* old) {
    namespace col = engines::colour;
    int trim = 0;
    old_synth::toPrism(old, r.v, &trim);
    const int level = (r.mask & PM_LEVEL ? r.colour[col::LEVEL] : 0) + trim;
    r.colour[col::LEVEL] = (int16_t)(level < lim::kTrim.lo ? lim::kTrim.lo : level > lim::kTrim.hi ? lim::kTrim.hi : level);
    r.mask |= PM_LEVEL;   // (its pan is not kept: a preset never moves its lane's)
}

constexpr int kPresetOffMovers = kPresetSize - 4, kPresetMoverBytes = 14;
static_assert(kPresetOffMovers + 2 + cap::kMovers * kPresetMoverBytes + 4 <= kPresetMoving, "a preset's movers fit");
inline void presetMoversIn(const uint8_t* d, PresetRecord& r) {
    const int n = d[0], each = d[1];
    if (each < kPresetMoverBytes || 2 + n * each > kPresetMoving - kPresetSize) return;
    for (int i = 0; i < n && i < cap::kMovers; ++i) {
        const uint8_t* p = d + 2 + i * each;
        const auto at = [&](int k) { return (int16_t)presetRd16(p + k); };
        Mover m = {p[0], p[1], p[2], p[3], at(4), at(6), at(8), (uint16_t)at(10), (uint16_t)at(12)};
        sanitize(m);
        if (ofSound(m)) r.movers[i] = m;
    }
}

inline PresetParse parsePresetV2(const uint8_t* d, size_t n, PresetRecord& out) {
    if (!presetSizeOk((uint32_t)n)) return PresetParse::Size;
    if (presetCrc(d, n - 4) != presetRd32(d + n - 4)) return PresetParse::Crc;
    PresetRecord r;
    memset(&r, 0, sizeof(r));
    r.id = presetRd16(d + 6);
    r.engine = presetRd16(d + 8);
    r.role = d[10];
    r.voices = d[11];
    r.sampleAt = -1;
    const int nv = d[12], nc = d[13];
    const bool oldSynth = r.engine == core::unit::Cathode && presetOwner(r.id) == PresetOwner::Player && nv == old_synth::kValues;
    if (oldSynth) r.engine = core::unit::Prism;
    memcpy(r.name, d + kPresetOffName, kPresetNameMax + 2);
    memcpy(r.place, d + kPresetOffPlace, kPresetPlace);
    const uint8_t none[kPresetBanks] = {255, 255};
    if (!presetHeadOk(r.id, r.engine, r.role, r.voices, none, r.name)) return PresetParse::Field;
    if (d[kPresetOffName + kPresetNameMax + 2] != 0 || d[kPresetOffName + kPresetNameMax + 3] != 0) return PresetParse::Field;
    int count = 0, colours = 0;
    const core::ParamDef* defs = presetDefs(r.engine, count);
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &colours);
    if (nv > cap::kSoundParams || nc > kPresetColours || !cd) return PresetParse::Field;
    auto clampDef = [](int v, const core::ParamDef& p) { return (int16_t)(v < p.lo ? p.lo : v > p.hi ? p.hi : v); };
    for (int i = 0; i < count && !oldSynth; ++i)
        r.v[i] = i < nv ? clampDef((int16_t)presetRd16(d + kPresetOffValues + 2 * i), defs[i]) : defs[i].def;
    if (core::playsSample(r.engine)) {
        const int room = 2 * (cap::kSoundParams - nv) < kPresetSampleMax ? 2 * (cap::kSoundParams - nv) : kPresetSampleMax;
        memcpy(r.sample, d + kPresetOffValues + 2 * nv, (size_t)room);   // (r is zeroed and one longer: it ends)
        for (const char* c = r.sample; *c; ++c) if (*c < 0x20) return PresetParse::Field;   // (a signed char: past ASCII is refused too)
    }
    core::ParamDef trim = cd[engines::colour::LEVEL];   // LEVEL as a trim (PM_LEVEL) goes higher than the fader
    trim.hi = (int16_t)lim::kTrim.hi;
    for (int i = 0; i < colours && i < cap::kColourParams; ++i)
        r.colour[i] = i < nc && i < engines::colour::kOfSound ? clampDef((int16_t)presetRd16(d + kPresetOffColour + 2 * i), i == engines::colour::LEVEL ? trim : cd[i]) : cd[i].def;
    for (int i = 0; i < kPresetSends; ++i) r.send[i] = d[kPresetOffSends + i] > 127 ? 127 : d[kPresetOffSends + i];
    r.mask = d[kPresetOffSends + kPresetSends];
    if (r.mask & ~(PM_ALL | PM_LEVEL | PM_MATCHED)) return PresetParse::Field;
    if (!(r.mask & PM_LEVEL)) r.colour[engines::colour::LEVEL] = clampDef(r.colour[engines::colour::LEVEL], cd[engines::colour::LEVEL]);
    if (!(r.mask & PM_MATCHED)) presetFromOld(r);
    if (oldSynth) {
        int16_t old[old_synth::kValues];
        for (int i = 0; i < old_synth::kValues; ++i) old[i] = (int16_t)presetRd16(d + kPresetOffValues + 2 * i);
        presetFromOldSynth(r, old);
    }
    r.mask &= (uint8_t)~PM_MATCHED;
    presetFxIn(d + kPresetOffFx, r);
    if (n == (size_t)kPresetMoving) presetMoversIn(d + kPresetOffMovers, r);
    presetBanksOf(r);
    out = r;
    return PresetParse::Ok;
}

inline PresetParse parsePresetFile(const uint8_t* d, size_t n, PresetRecord& out) {
    if (!presetSizeOk((uint32_t)n)) return PresetParse::Size;
    if (memcmp(d, "DBPR", 4) != 0) return PresetParse::Magic;
    if (d[5] != 0) return PresetParse::Version;
    if (d[4] == 2) return parsePresetV2(d, n, out);
    return PresetParse::Version;
}

// A record as a version 2 file, but for its movers (presetFileOf). The value and COLOUR counts are the engine's own.
inline void encodePresetFile(const PresetRecord& r, uint8_t out[kPresetSize]) {
    memset(out, 0, kPresetSize);
    memcpy(out, "DBPR", 4);
    out[4] = 2;
    int count = 0;
    presetDefs(r.engine, count);
    presetWr16(out + 6, r.id);
    presetWr16(out + 8, r.engine);
    out[10] = r.role;
    out[11] = r.voices;
    out[12] = (uint8_t)count;
    out[13] = engines::colour::kOfSound;
    memcpy(out + kPresetOffPlace, r.place, kPresetPlace);
    memcpy(out + kPresetOffName, r.name, kPresetNameMax + 2);
    memcpy(out + kPresetOffSends, r.send, kPresetSends);
    const bool matched = r.colour[engines::colour::DRIVE] > 0 || r.colour[engines::colour::BITS] > 0;
    out[kPresetOffSends + kPresetSends] = (uint8_t)(r.mask | (matched ? PM_MATCHED : 0));
    memcpy(out + kPresetOffFx, r.amp, kFxParams);
    memcpy(out + kPresetOffFx + kFxParams, r.delay, kFxParams);
    memcpy(out + kPresetOffFx + 2 * kFxParams, r.reverb, kFxParams);
    memcpy(out + kPresetOffFx + 3 * kFxParams, r.chorus, kFxParams);
    for (int i = 0; i < out[13]; ++i) presetWr16(out + kPresetOffColour + 2 * i, (uint16_t)r.colour[i]);
    for (int i = 0; i < count; ++i) presetWr16(out + kPresetOffValues + 2 * i, (uint16_t)r.v[i]);
    if (core::playsSample(r.engine) && r.sample[0]) {
        memcpy(out + kPresetOffValues + 2 * count, r.sample, sizeof r.sample);
        static_assert(2 * (cap::kSoundParams - 40) >= kPresetSampleMax + 1, "the name fits after 40 values");
    }
    presetWr32(out + kPresetSize - 4, presetCrc(out, kPresetSize - 4));
}

// The whole file, and its size.
inline size_t presetFileOf(const PresetRecord& r, uint8_t out[kPresetMoving]) {
    encodePresetFile(r, out);
    if (!r.moves()) return kPresetSize;
    memset(out + kPresetOffMovers, 0, (size_t)(kPresetMoving - kPresetOffMovers));
    uint8_t* p = out + kPresetOffMovers;
    *p++ = cap::kMovers;
    *p++ = kPresetMoverBytes;
    for (const Mover& m : r.movers) {
        const uint8_t head[] = {m.source, m.target, m.start, m.follow};
        memcpy(p, head, sizeof head);
        uint8_t* at = p + sizeof head;
        const int rest[] = {m.depth, m.rate, m.skew, m.phase, m.fade};
        for (const int v : rest) { presetWr16(at, (uint16_t)v); at += sizeof(uint16_t); }
        p += kPresetMoverBytes;
    }
    presetWr32(out + kPresetMoving - 4, presetCrc(out, kPresetMoving - 4));
    return kPresetMoving;
}

// ---- the index: a header ("DBPX", version 5, count, the folder's fingerprint), the entries (id, role, voices, banks, name[22], file[32], engine,
// place[2]), then the CRC-32 of all of it. Written and read one piece at a time, so the 64 KB it can reach never sits in memory. An index
// of another version is not read: the files are, and it is written again. The version moves when files that were left out are listed (3: old-synth ones)
// or an entry says more (4: places).
inline size_t presetIndexSize(int count) { return (size_t)kPresetIndexHeader + (size_t)count * kPresetIndexEntry + 4; }

inline void encodePresetIndexHeader(int count, uint32_t fingerprint, uint8_t out[kPresetIndexHeader]) {
    memset(out, 0, kPresetIndexHeader);
    memcpy(out, "DBPX", 4);
    out[4] = kPresetIndexVersion;
    presetWr16(out + 6, (uint32_t)count);
    presetWr32(out + 8, fingerprint);
}
// false: not an index this firmware reads, or a count that is too big
inline bool decodePresetIndexHeader(const uint8_t* d, int& count, uint32_t& fingerprint) {
    if (memcmp(d, "DBPX", 4) != 0 || d[4] != kPresetIndexVersion || d[5] != 0) return false;
    const int c = presetRd16(d + 6);
    if (c > kPresetCap) return false;
    count = c;
    fingerprint = presetRd32(d + 8);
    return true;
}
inline void encodePresetIndexEntry(const PresetInfo& e, uint8_t out[kPresetIndexEntry]) {
    memset(out, 0, kPresetIndexEntry);
    presetWr16(out, e.id);
    out[2] = e.role;
    out[3] = e.voices;
    out[4] = e.bank[0];
    out[5] = e.bank[1];
    memcpy(out + 6, e.name, kPresetNameMax + 2);
    memcpy(out + 28, e.file, kPresetFileMax + 1);
    presetWr16(out + 60, e.engine);
    memcpy(out + 62, e.place, kPresetPlace);
}
// false: the fields are not valid
inline bool decodePresetIndexEntry(const uint8_t* p, PresetInfo& x) {
    memset(&x, 0, sizeof(x));
    x.id = presetRd16(p);
    x.role = p[2];
    x.voices = p[3];
    x.bank[0] = p[4];
    x.bank[1] = p[5];
    memcpy(x.name, p + 6, kPresetNameMax + 2);
    memcpy(x.file, p + 28, kPresetFileMax + 1);
    x.file[kPresetFileMax] = 0;
    x.engine = presetRd16(p + 60);
    memcpy(x.place, p + 62, kPresetPlace);
    return presetHeadOk(x.id, x.engine, x.role, x.voices, x.bank, x.name) && presetFileNameOk(x.file);
}

// One file's share of the folder's fingerprint (FNV-1a over its name, size and date). The shares are added, so the order the folder lists does not matter.
inline uint32_t presetFileStamp(const char* name, uint32_t size, uint32_t stamp) {
    uint32_t h = 2166136261u;
    for (const char* c = name; *c; ++c) { h ^= (uint8_t)*c; h *= 16777619u; }
    const uint32_t w[2] = {size, stamp};
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 4; ++k) { h ^= (w[i] >> (8 * k)) & 0xFF; h *= 16777619u; }
    return h;
}

}  // namespace app

#endif
