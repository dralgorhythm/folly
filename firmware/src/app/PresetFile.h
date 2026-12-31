#ifndef __APP_PRESET_FILE_H
#define __APP_PRESET_FILE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "app/SamplerKnob.h"
#include "core/Bytes.h"
#include "core/Capacity.h"
#include "core/Crc32.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

// The preset library on the card (docs/PRESETS_AND_WAVETABLES.md): /FOLLY/PRESETS, and the player's /MY FOLLY/PRESETS.
// Only the index (INDEX.PIX) stays in memory; it is rebuilt when its fingerprint no longer matches the folder. Little
// endian. Everything read is checked, and a file that fails is skipped. tools/prs.py reads the same format.
namespace app {

constexpr int kPresetSize = 256;
constexpr int kPresetMoving = 320;   // with movers, before the CRC
constexpr int kPresetMaxBytes = kPresetMoving;
constexpr bool presetSizeOk(uint32_t n) { return n == (uint32_t)kPresetSize || n == (uint32_t)kPresetMoving; }
constexpr int kPresetIndexHeader = 20;
constexpr int kPresetIndexEntry = 64;
constexpr int kPresetIndexVersion = 7;   // 6: lists a sampler lane's sounds. 7: LIVE's have numbers of their own
constexpr int kPresetCap = 1024;   // what the firmware lists (64 KB of index)

// A number never changes meaning. Only presetOwner knows the ranges (tools/preset_owner_lint.py).
constexpr int kPresetIdMin = 10;   // 0..9 stay unused
constexpr int kPresetBuiltinFirst = 900;   // the engines' own (app/Params.cpp kEnginePresets); never a card file's
constexpr int kPresetBuiltins = 100;
constexpr int kPresetFirstUser = kPresetBuiltinFirst + kPresetBuiltins;   // a saved preset gets the next id from here
constexpr int kPresetFirstSample =
    20000;   // a sampler lane's: a Folly that skips their files never gives a number twice
// LIVE's, the upper part of the same range. 1.0 skips their files too; 1.1 and 1.2 list them, and go on from the
// largest number they list: one of a sampler's must never lie above LIVE's
constexpr int kPresetFirstLive = 26000;
constexpr int kPresetUserMax = 32000;
constexpr int kPresetFactoryMore = 32001;   // an older build refuses these files
// past it a project's int16 is negative, which means none; 32768..65534 is kept for a third range
constexpr int kPresetFactoryMoreMax = 32767;
enum class PresetOwner : uint8_t { None, Factory, BuiltIn, Player };
constexpr PresetOwner presetOwner(int id) {
    if (id < kPresetIdMin) return PresetOwner::None;
    if (id < kPresetBuiltinFirst) return PresetOwner::Factory;
    if (id < kPresetFirstUser) return PresetOwner::BuiltIn;
    if (id <= kPresetUserMax) return PresetOwner::Player;
    return id >= kPresetFactoryMore && id <= kPresetFactoryMoreMax ? PresetOwner::Factory : PresetOwner::None;
}
// The player's numbers are three runs: a synth's sounds, a sampler lane's, LIVE's.
constexpr int kPresetRuns = 3;
constexpr int kPresetRunFirst[kPresetRuns + 1] = {kPresetFirstUser, kPresetFirstSample, kPresetFirstLive,
                                                  kPresetUserMax + 1};
constexpr int presetRunOf(UnitId engine) {
    return engine == core::unit::Sampler ? 1 : engine == core::unit::Live ? 2 : 0;
}
constexpr int presetRun(int id) { return (id >= kPresetFirstSample) + (id >= kPresetFirstLive); }
// The player's newest is last.
constexpr int32_t presetOrder(int id) { return (int32_t)presetOwner(id) * 65536 + id; }
// 0 for any other number.
constexpr int presetFactorySlot(int id) {
    return presetOwner(id) != PresetOwner::Factory ? 0
        : id < kPresetFactoryMore                  ? id
                                                   : id - kPresetFactoryMore + kPresetBuiltinFirst;
}
constexpr int kPresetFactorySlots = presetFactorySlot(kPresetFactoryMoreMax) + 1;

constexpr int kPresetNameMax = 20;
constexpr int kPresetFileMax = 31;
constexpr int kPresetSampleMax = 63;
constexpr int kPresetVoicesMax = 5;
constexpr int kPresetSends = 3;   // DELAY, REVERB, CHORUS
constexpr int kPresetPlace = 2;   // on the shelf: bright (1 dark..255), length (1 short..255); 0: no place

struct PresetInfo {
    uint16_t id;
    UnitId engine;
    uint8_t role, voices;
    char name[kPresetNameMax + 2];
    char file[kPresetFileMax + 1];
    uint8_t place[kPresetPlace];
};

struct PresetRecord {
    uint16_t id;
    UnitId engine;
    uint8_t role, voices;
    uint8_t place[kPresetPlace];   // as measured (tools/sound_places.py); a saved sound has its origin's
    char name[kPresetNameMax + 2];
    int16_t v[cap::kSoundParams];
    // if playsSample: a card sample's lasting name (SampleLib::keyWithin); "": v[0] is a built-in one's number
    char sample[kPresetSampleMax + 1];
    // its number on this card, -1 none: v[0] plays. Not in the file
    int16_t sampleAt;
    // by ParamDef index. Loading keeps the lane's PAN and LEVEL; with PM_LEVEL this LEVEL is the sound's trim
    int16_t colour[cap::kColourParams];
    uint8_t send[kPresetSends];   // loading sets COLOUR's DELAY and REVERB from these
    uint8_t mask;
    uint8_t amp[kFxParams], delay[kFxParams], reverb[kFxParams], chorus[kFxParams];
    Mover movers[cap::kMovers];
    bool moves() const {
        for (const Mover& m : movers)
            if (ofSound(m)) return true;
        return false;
    }
};
enum : uint8_t {
    PM_DELAY = 1,
    PM_REVERB = 2,
    PM_CHORUS = 4,
    PM_AMP = 8,
    PM_ALL = 15,
    PM_LEVEL = 16,
    // only in a file, never in a record: DRIVE and BITS are on the present scale. A file that uses either without it is
    // refused. Written only where it matters, so other files keep their bytes
    PM_MATCHED = 32
};

enum class PresetParse : uint8_t { Ok, Size, Magic, Version, Crc, Field };

// 1..20 printable ASCII, then zeros.
inline bool presetNameOk(const char* f, int cap) {
    int n = 0;
    while (n < cap && f[n]) {
        if (f[n] < 0x20 || f[n] > 0x7E) return false;
        ++n;
    }
    if (n < 1 || n > kPresetNameMax || f[0] == ' ') return false;
    for (int i = n; i < cap; ++i)
        if (f[i]) return false;
    return true;
}

// Before ".PRS": 1..27 of A-Z a-z 0-9 space _ - . ( ).
inline bool presetFileNameOk(const char* f) {
    const size_t n = strlen(f);
    if (n < 5 || n > (size_t)kPresetFileMax) return false;
    const char* e = f + n - 4;
    if (e[0] != '.' || (e[1] | 32) != 'p' || (e[2] | 32) != 'r' || (e[3] | 32) != 's') return false;
    for (const char* c = f; c < e; ++c) {
        const char ch = *c;
        const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == ' ' ||
            ch == '_' || ch == '-' || ch == '.' || ch == '(' || ch == ')';
        if (!ok) return false;
    }
    return f[0] != '.';
}

inline void presetFileNameFor(int id, const char* name, char out[kPresetFileMax + 1]) {
    int n = 0;
    if (id >= 10000) out[n++] = (char)('0' + (id / 10000) % 10);
    out[n++] = (char)('0' + (id / 1000) % 10);
    out[n++] = (char)('0' + (id / 100) % 10);
    out[n++] = (char)('0' + (id / 10) % 10);
    out[n++] = (char)('0' + id % 10);
    out[n++] = ' ';
    for (int i = 0; name[i] && i < kPresetNameMax && n < kPresetFileMax - 4; ++i) {
        const char ch = name[i];
        const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == ' ' ||
            ch == '_' || ch == '-' || ch == '.' || ch == '(' || ch == ')';
        out[n++] = ok ? ch : '_';
    }
    memcpy(out + n, ".PRS", 5);
}

// A registry row with parameters, not COLOUR.
inline const core::ParamDef* presetDefs(UnitId engine, int& n) {
    n = 0;
    if (engine == core::kNoUnit || engine == core::unit::Colour) return nullptr;
    const core::ParamDef* d = engines::paramsOf(engine, &n);
    if (!d || n > cap::kSoundParams) {
        n = 0;
        return nullptr;
    }
    return d;
}
// A sampler lane's sound: its knobs and its MASTER, a byte each, two to a value's place, so its sample's name fits
// behind them.
constexpr int kPresetSamplerKnobs = kLanePages * kParamsPerPage, kPresetSamplerMaster = PG_GLOB * kParamsPerPage;
constexpr int kPresetSamplerValues = kPresetSamplerKnobs + 1;
constexpr int kPresetSamplerPlaces = (kPresetSamplerValues + 1) / 2;
static_assert(2 * (cap::kSoundParams - kPresetSamplerPlaces) >= kPresetSampleMax + 1, "the sample's name fits");
inline int presetVoicesMax(UnitId engine) {
    return engine == core::unit::Sampler ? lim::voicesMax(true) : kPresetVoicesMax;
}

inline bool presetIdOk(int id) {
    return presetOwner(id) == PresetOwner::Factory || presetOwner(id) == PresetOwner::Player;
}
inline bool presetRoleOk(int role) { return role == (int)Role::None || isSoundRole((uint8_t)role); }

inline bool presetHeadOk(int id, UnitId engine, int role, int voices, const char* name) {
    int n = 0;
    return presetIdOk(id) && (engine == core::unit::Sampler || presetDefs(engine, n)) && presetRoleOk(role) &&
        voices >= 1 && voices <= presetVoicesMax(engine) && presetNameOk(name, kPresetNameMax + 2);
}

// 8 each, clamped.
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

inline void presetColourDefaults(PresetRecord& r) {
    int n = 0;
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &n);
    for (int i = 0; i < cap::kColourParams; ++i) r.colour[i] = cd && i < n ? cd[i].def : 0;
}

// Version 2: magic "DBPR", 2, id, engine, role, voices, value count, COLOUR count, place[2], name[24], sends[3], mask,
// amp[8], delay[8], reverb[8], chorus[8], COLOUR int16[16], values int16[72], CRC-32.
// A value past its count takes its default. An engine that plays a sample has the card sample's lasting name after its
// values, zero-ended; value 0 is the built-in one that plays where the card lacks it. The sampler's values are a byte
// each. With movers, 64 bytes more: at 252 their count and record size, then each (source, target, start, follow,
// depth, rate, skew, phase, fade), zeros to the CRC-32 in the last four.
constexpr int kPresetOffPlace = 14, kPresetOffName = 16, kPresetOffSends = 40, kPresetOffFx = 44, kPresetOffColour = 76;
constexpr int kPresetColours = 16;
static_assert(engines::colour::kOfSound <= kPresetColours, "a preset file holds the sound's own of COLOUR");
constexpr int kPresetOffValues = kPresetOffColour + 2 * kPresetColours;
static_assert(kPresetOffValues + 2 * cap::kSoundParams + 4 == kPresetSize, "the version 2 layout fills its 256 bytes");

constexpr int kPresetOffMovers = kPresetSize - 4, kPresetMoverBytes = 14;
static_assert(kPresetOffMovers + 2 + cap::kMovers * kPresetMoverBytes + 4 <= kPresetMoving, "a preset's movers fit");
inline void presetMoversIn(const uint8_t* d, PresetRecord& r) {
    const int n = d[0], each = d[1];
    if (each < kPresetMoverBytes || 2 + n * each > kPresetMoving - kPresetSize) return;
    for (int i = 0; i < n && i < cap::kMovers; ++i) {
        const uint8_t* p = d + 2 + i * each;
        const auto at = [&](int k) { return (int16_t)core::rd16(p + k); };
        Mover m = {p[0], p[1], p[2], p[3], at(4), at(6), at(8), (uint16_t)at(10), (uint16_t)at(12)};
        sanitize(m);
        if (ofSound(m)) r.movers[i] = m;
    }
}

inline PresetParse parsePresetV2(const uint8_t* d, size_t n, PresetRecord& r) {
    if (!presetSizeOk((uint32_t)n)) return PresetParse::Size;
    if (core::crc32(d, n - 4) != core::rd32(d + n - 4)) return PresetParse::Crc;
    memset(&r, 0, sizeof(r));
    r.id = core::rd16(d + 6);
    r.engine = core::rd16(d + 8);
    r.role = d[10];
    r.voices = d[11];
    r.sampleAt = -1;
    const int nv = d[12], nc = d[13];
    memcpy(r.name, d + kPresetOffName, kPresetNameMax + 2);
    memcpy(r.place, d + kPresetOffPlace, kPresetPlace);
    if (!presetHeadOk(r.id, r.engine, r.role, r.voices, r.name)) return PresetParse::Field;
    if (d[kPresetOffName + kPresetNameMax + 2] != 0 || d[kPresetOffName + kPresetNameMax + 3] != 0)
        return PresetParse::Field;
    int count = 0, colours = 0;
    const core::ParamDef* defs = presetDefs(r.engine, count);
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &colours);
    if (nv > cap::kSoundParams || nc > kPresetColours || !cd) return PresetParse::Field;
    auto clampDef = [](int v, const core::ParamDef& p) { return (int16_t)(v < p.lo ? p.lo : v > p.hi ? p.hi : v); };
    for (int i = 0; i < count; ++i)
        r.v[i] = i < nv ? clampDef((int16_t)core::rd16(d + kPresetOffValues + 2 * i), defs[i]) : defs[i].def;
    if (r.engine == core::unit::Sampler) {
        if (nv != kPresetSamplerPlaces) return PresetParse::Field;
        for (int i = 0; i < kParamsPerPage; ++i) r.v[kPresetSamplerMaster + i] = pageDef(PG_GLOB).p[i].def;
        for (int i = 0; i < kPresetSamplerKnobs; ++i) {
            const SamplerKnob& k = samplerKnob(i);
            const int v = (int8_t)d[kPresetOffValues + i];
            r.v[i] = v < k.min ? k.min : v > k.max ? k.max : (int16_t)v;
        }
        r.v[kPresetSamplerMaster] = (int16_t)(d[kPresetOffValues + kPresetSamplerKnobs] & 127);
    }
    if (core::playsSample(r.engine)) {
        const int room =
            2 * (cap::kSoundParams - nv) < kPresetSampleMax ? 2 * (cap::kSoundParams - nv) : kPresetSampleMax;
        memcpy(r.sample, d + kPresetOffValues + 2 * nv, (size_t)room);   // r is zeroed and one longer: it ends
        // past ASCII is a letter in the card's code page
        for (const char* c = r.sample; *c; ++c)
            if ((uint8_t)*c < 0x20) return PresetParse::Field;
    }
    core::ParamDef trim = cd[engines::colour::LEVEL];   // a trim (PM_LEVEL) goes higher than the fader
    trim.hi = (int16_t)lim::kTrim.hi;
    for (int i = 0; i < colours && i < cap::kColourParams; ++i)
        r.colour[i] = i < nc && i < engines::colour::kOfSound
            ? clampDef((int16_t)core::rd16(d + kPresetOffColour + 2 * i), i == engines::colour::LEVEL ? trim : cd[i])
            : cd[i].def;
    for (int i = 0; i < kPresetSends; ++i) r.send[i] = d[kPresetOffSends + i] > 127 ? 127 : d[kPresetOffSends + i];
    r.mask = d[kPresetOffSends + kPresetSends];
    if (r.mask & ~(PM_ALL | PM_LEVEL | PM_MATCHED)) return PresetParse::Field;
    if (!(r.mask & PM_LEVEL))
        r.colour[engines::colour::LEVEL] = clampDef(r.colour[engines::colour::LEVEL], cd[engines::colour::LEVEL]);
    if (!(r.mask & PM_MATCHED) && (r.colour[engines::colour::DRIVE] > 0 || r.colour[engines::colour::BITS] > 0))
        return PresetParse::Field;
    r.mask &= (uint8_t)~PM_MATCHED;
    presetFxIn(d + kPresetOffFx, r);
    if (n == (size_t)kPresetMoving) presetMoversIn(d + kPresetOffMovers, r);
    return PresetParse::Ok;
}

// Only with Ok is `out` a preset: it is filled in place, for the stack's sake.
inline PresetParse parsePresetFile(const uint8_t* d, size_t n, PresetRecord& out) {
    if (!presetSizeOk((uint32_t)n)) return PresetParse::Size;
    if (memcmp(d, "DBPR", 4) != 0) return PresetParse::Magic;
    if (d[5] != 0) return PresetParse::Version;
    if (d[4] == 2) return parsePresetV2(d, n, out);
    return PresetParse::Version;
}

// Without its movers (presetFileOf adds them).
inline void encodePresetFile(const PresetRecord& r, uint8_t out[kPresetSize]) {
    memset(out, 0, kPresetSize);
    memcpy(out, "DBPR", 4);
    out[4] = 2;
    int count = 0;
    presetDefs(r.engine, count);
    core::wr16(out + 6, r.id);
    core::wr16(out + 8, r.engine);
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
    for (int i = 0; i < out[13]; ++i) core::wr16(out + kPresetOffColour + 2 * i, (uint16_t)r.colour[i]);
    for (int i = 0; i < count; ++i) core::wr16(out + kPresetOffValues + 2 * i, (uint16_t)r.v[i]);
    if (r.engine == core::unit::Sampler) {
        count = kPresetSamplerPlaces;
        out[12] = (uint8_t)count;
        for (int i = 0; i < kPresetSamplerKnobs; ++i) out[kPresetOffValues + i] = (uint8_t)r.v[i];
        out[kPresetOffValues + kPresetSamplerKnobs] = (uint8_t)r.v[kPresetSamplerMaster];
    }
    if (core::playsSample(r.engine) && r.sample[0]) {
        memcpy(out + kPresetOffValues + 2 * count, r.sample, sizeof r.sample);
        static_assert(2 * (cap::kSoundParams - 40) >= kPresetSampleMax + 1, "the name fits after 40 values");
    }
    core::wr32(out + kPresetSize - 4, core::crc32(out, kPresetSize - 4));
}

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
        for (const int v : rest) {
            core::wr16(at, (uint16_t)v);
            at += sizeof(uint16_t);
        }
        p += kPresetMoverBytes;
    }
    core::wr32(out + kPresetMoving - 4, core::crc32(out, kPresetMoving - 4));
    return kPresetMoving;
}

// The index: a header ("DBPX", version, count, the folder's fingerprint, one past the highest number deleted of each
// run), entries (id, role, voices, banks, name[22],
// file[32], engine, place[2]), then the CRC-32 of it all. Read and written a piece at a time: its 64 KB is never in
// memory. Another version is rebuilt: raise it when more files are listed or an
// entry says more.
inline size_t presetIndexSize(int count) { return (size_t)kPresetIndexHeader + (size_t)count * kPresetIndexEntry + 4; }

inline void encodePresetIndexHeader(int count, uint32_t fingerprint, const uint16_t past[kPresetRuns],
                                    uint8_t out[kPresetIndexHeader]) {
    memset(out, 0, kPresetIndexHeader);
    memcpy(out, "DBPX", 4);
    out[4] = kPresetIndexVersion;
    core::wr16(out + 6, (uint32_t)count);
    core::wr32(out + 8, fingerprint);
    for (int i = 0; i < kPresetRuns; ++i) core::wr16(out + 12 + 2 * i, past[i]);
}
inline bool decodePresetIndexHeader(const uint8_t* d, int& count, uint32_t& fingerprint, uint16_t past[kPresetRuns]) {
    if (memcmp(d, "DBPX", 4) != 0 || d[4] != kPresetIndexVersion || d[5] != 0) return false;
    const int c = core::rd16(d + 6);
    if (c > kPresetCap) return false;
    count = c;
    fingerprint = core::rd32(d + 8);
    for (int i = 0; i < kPresetRuns; ++i) past[i] = core::rd16(d + 12 + 2 * i);
    return true;
}
inline void encodePresetIndexEntry(const PresetInfo& e, uint8_t out[kPresetIndexEntry]) {
    memset(out, 0, kPresetIndexEntry);
    core::wr16(out, e.id);
    out[2] = e.role;
    out[3] = e.voices;
    memcpy(out + 6, e.name, kPresetNameMax + 2);
    memcpy(out + 28, e.file, kPresetFileMax + 1);
    core::wr16(out + 60, e.engine);
    memcpy(out + 62, e.place, kPresetPlace);
}
inline bool decodePresetIndexEntry(const uint8_t* p, PresetInfo& x) {
    memset(&x, 0, sizeof(x));
    x.id = core::rd16(p);
    x.role = p[2];
    x.voices = p[3];
    memcpy(x.name, p + 6, kPresetNameMax + 2);
    memcpy(x.file, p + 28, kPresetFileMax + 1);
    x.file[kPresetFileMax] = 0;
    x.engine = core::rd16(p + 60);
    memcpy(x.place, p + 62, kPresetPlace);
    return presetHeadOk(x.id, x.engine, x.role, x.voices, x.name) && presetFileNameOk(x.file);
}

// FNV-1a over name, size, date. Files' hashes are added up, so the listing's order does not matter.
inline uint32_t presetFileStamp(const char* name, uint32_t size, uint32_t stamp) {
    uint32_t h = 2166136261u;
    for (const char* c = name; *c; ++c) {
        h ^= (uint8_t)*c;
        h *= 16777619u;
    }
    const uint32_t w[2] = {size, stamp};
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 4; ++k) {
            h ^= (w[i] >> (8 * k)) & 0xFF;
            h *= 16777619u;
        }
    return h;
}

}   // namespace app

#endif
