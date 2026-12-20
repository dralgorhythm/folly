#include "app/ProjectFile.h"

#include <stddef.h>
#include <string.h>

#include "app/CostBridge.h"

namespace app {

// The layout the file format is written in. If one of these fails, the struct changed: bump kProjectVersion (and accept that older
// files no longer load, or add a converter).
static_assert(sizeof(Lock) == 4, "Lock layout");
static_assert(sizeof(Step) == 42, "Step layout");
static_assert(sizeof(Arp) == 4, "Arp layout");
static_assert(offsetof(Lane, smp) == 14, "Lane layout");
static_assert(sizeof(Lane) == 14 + kLanePages * kParamsPerPage * 2 + kMaxSteps * 42, "Lane layout");
static_assert(sizeof(Part) == 8 + kSynthPages * kParamsPerPage * 2, "Part layout");
static_assert(sizeof(Song) == 2 + kSongRows * 2, "Song layout");
static_assert(offsetof(Step, locks) == 10, "Step layout");
static_assert(offsetof(Part, pages) == 8, "Part layout");
static_assert(offsetof(Project, parts) == 24, "Project layout");
static_assert(offsetof(Project, patterns) == 24 + kParts * sizeof(Part), "Project layout");
static_assert(offsetof(Project, midi) == 24 + kParts * sizeof(Part) + kPatterns * sizeof(Pattern) + kSongs * sizeof(Song), "Project layout");
static_assert(offsetof(Project, fx) == offsetof(Project, midi) + kLanes * sizeof(LaneMidi), "Project layout");
static_assert(offsetof(Project, slices) == offsetof(Project, fx) + sizeof(FxSettings), "Project layout");
static_assert(offsetof(Project, loops) == offsetof(Project, slices) + kSliceMaps * sizeof(SliceMap), "Project layout");
static_assert(sizeof(Project) == offsetof(Project, loops) + kLoopFits * sizeof(LoopFit), "Project layout");
static_assert(sizeof(LoopFit) == 24, "LoopFit layout");
static_assert(sizeof(Slice) == 8 && sizeof(SliceMap) == 8 + kSlices * 8, "SliceMap layout");
static_assert(sizeof(FxSettings) == (4 * kFxParams + kParts * kFxParams + kParts * kSends) * 2, "FxSettings layout");
// What older files looked like. Before version 8 a lane had no LOOP page and a project no loop points; before version 7 no SLICE page and no slices; before
// version 6 a project had three parts: three Parts ahead of the patterns, and the effects' amps and sends for three.
static constexpr int kOldParts = 3;
static constexpr uint32_t laneBytes(int pages) { return sizeof(Lane) - (uint32_t)(kLanePages - pages) * kParamsPerPage * 2; }
static constexpr uint32_t patternBytes(int pages) { return kPatterns * kLanes * laneBytes(pages); }
static constexpr uint32_t kSongBytes = kSongs * sizeof(Song);
static constexpr uint32_t kOldFxShared = 4 * kFxParams * 2, kOldFx = kOldFxShared + kOldParts * (kFxParams + kSends) * 2;
static constexpr uint32_t kPartsAt = offsetof(Project, parts);
// versions 1 and 2 stored the project without its MIDI table and effects, version 3 without the effects
static constexpr uint32_t kPayloadV2 = kPartsAt + kOldParts * sizeof(Part) + patternBytes(5) + kSongBytes;
static constexpr uint32_t kPayloadV3 = kPayloadV2 + kLanes * sizeof(LaneMidi);
static constexpr uint32_t kPayloadV4 = kPayloadV3 + kOldFx;
static constexpr uint32_t kPayloadV6 = kPartsAt + kParts * sizeof(Part) + patternBytes(5) + kSongBytes + kLanes * sizeof(LaneMidi) + sizeof(FxSettings);
static constexpr uint32_t kPayloadV7 = kPartsAt + kParts * sizeof(Part) + patternBytes(6) + kSongBytes + kLanes * sizeof(LaneMidi) + sizeof(FxSettings) + kSliceMaps * sizeof(SliceMap);
static_assert(sizeof(ProjectHeader) == 36, "header layout");
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the project file is little-endian (host and Cortex-M7 both are)"
#endif

uint32_t crc32(const void* data, size_t len, uint32_t crc) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void makeHeader(const Project& pj, ProjectHeader& h) {
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, "DBPJ", 4);
    h.version = kProjectVersion;
    h.headerSize = sizeof(ProjectHeader);
    h.payloadSize = sizeof(Project);
    h.crc = crc32(&pj, sizeof(Project));
    memcpy(h.name, pj.name, sizeof(h.name));
    h.name[sizeof(h.name) - 1] = 0;
    h.bpm = pj.bpm;
    h.usedPatterns = (uint8_t)usedPatterns(pj);
    int songs = 0;
    for (const Song& s : pj.songs) songs += s.nRows > 0;
    h.songs = (uint8_t)songs;
}

// Version 2: after the project, the samples it uses by their lasting name (SampleLib::keyOf), so a card whose sample folders changed
// still finds them: uint16 count, then per sample: int16 number in the saving card's list, uint8 length, the key's bytes. The CRC
// covers the project and this table.
static constexpr size_t kTableMax = 48u * 1024u;
static uint8_t* gTable = nullptr;   // made when first saved (the SDRAM heap on the board: a save is no reason to hold 48 KB of internal RAM)
static bool gUsed[kMaxSamples];
static int16_t gMap[kMaxSamples];

static size_t buildTable(const Project& pj, const SampleLib* lib) {
    if (!gTable) gTable = new uint8_t[kTableMax];
    size_t n = 2;
    uint16_t count = 0;
    if (lib) {
        samplesUsed(pj, gUsed, lib->count);
        char key[256];
        for (int i = 0; i < lib->count; ++i) {
            if (!gUsed[i]) continue;
            lib->keyOf(i, key, sizeof(key));
            const size_t len = strlen(key);
            if (!len || n + 3 + len > kTableMax) continue;
            gTable[n++] = (uint8_t)(i & 0xFF);
            gTable[n++] = (uint8_t)(i >> 8);
            gTable[n++] = (uint8_t)len;
            memcpy(gTable + n, key, len);
            n += len;
            ++count;
        }
    }
    gTable[0] = (uint8_t)(count & 0xFF);
    gTable[1] = (uint8_t)(count >> 8);
    return n;
}

bool writeProject(const Project& pj, ByteSink& out, const SampleLib* lib) {
    ProjectHeader h;
    makeHeader(pj, h);
    const size_t tableLen = buildTable(pj, lib);
    h.crc = crc32(gTable, tableLen, h.crc);
    return out.write(&h, sizeof(h)) && out.write(&pj, sizeof(pj)) && out.write(gTable, tableLen);
}

static bool headerOk(const ProjectHeader& h) {
    if (memcmp(h.magic, "DBPJ", 4) != 0 || h.headerSize != sizeof(ProjectHeader)) return false;
    if (h.version == 1 || h.version == 2) return h.payloadSize == kPayloadV2;
    if (h.version == 3) return h.payloadSize == kPayloadV3;
    if (h.version == 4 || h.version == 5) return h.payloadSize == kPayloadV4;
    if (h.version == 6) return h.payloadSize == kPayloadV6;
    if (h.version == 7) return h.payloadSize == kPayloadV7;
    return (h.version == 8 || h.version == kProjectVersion) && h.payloadSize == sizeof(Project);
}

// A file from before this version, as it was read into the start of `pj`, moved to where a project keeps it now: everything moves up, so it goes from the end.
// The parts it did not have are new parts (no lane plays them), so it sounds as it did.
static void widenOldProject(Project& pj, uint32_t payload, int version) {
    uint8_t* b = reinterpret_cast<uint8_t*>(&pj);
    const int oldParts = version < 6 ? kOldParts : kParts, oldPages = version < 7 ? 5 : 6;
    const uint32_t lane = laneBytes(oldPages), head = offsetof(Lane, st) - (uint32_t)(kLanePages - oldPages) * kParamsPerPage * 2;
    const uint32_t patterns = kPartsAt + oldParts * sizeof(Part), songs = patterns + kPatterns * kLanes * lane, midi = songs + kSongBytes, fx = midi + kLanes * sizeof(LaneMidi);
    const uint32_t slices = fx + sizeof(FxSettings);
    const bool hasMidi = payload > midi, hasFx = payload > fx, hasSlices = version == 7;
    static uint8_t oldFx[sizeof(FxSettings)];
    LaneMidi oldMidi[kLanes];
    if (hasSlices) memmove(pj.slices, b + slices, sizeof(pj.slices));
    if (hasMidi) memcpy(oldMidi, b + midi, sizeof(oldMidi));
    if (hasFx) memcpy(oldFx, b + fx, payload - fx < sizeof(oldFx) ? payload - fx : sizeof(oldFx));
    memmove(pj.songs, b + songs, kSongBytes);
    for (int i = kPatterns * kLanes - 1; i >= 0; --i) {
        Lane& l = pj.patterns[i / kLanes].lanes[i % kLanes];
        const uint8_t* from = b + patterns + (uint32_t)i * lane;
        memmove(l.st, from + head, kMaxSteps * sizeof(Step));
        memmove(&l, from, head);
    }
    int16_t def[kLanePages][kParamsPerPage];
    defaultLanePages(def);
    const int oldPageCount = PG_COUNT - (kLanePages - oldPages);   // the effects' lock keys come after the pages, and there are more pages now
    for (Pattern& p : pj.patterns)
        for (Lane& l : p.lanes) {
            for (int g = oldPages; g < kLanePages; ++g) memcpy(l.smp[g], def[g], sizeof(l.smp[0]));
            if (version < 6 && l.part >= kOldParts) l.part = kOldParts - 1;   // (damaged: such a file never had a part past C)
            for (Step& s : l.st)
                for (int k = 0; k < s.nLocks && k < kLocksPerStep; ++k)
                    if (s.locks[k].key >= oldPageCount * kParamsPerPage) s.locks[k].key = (uint8_t)(s.locks[k].key + (PG_COUNT - oldPageCount) * kParamsPerPage);
        }
    for (int i = oldParts; i < kParts; ++i) makeNewPart(pj.parts[i], i);
    if (hasMidi) memcpy(pj.midi, oldMidi, sizeof(oldMidi));
    else defaultMidi(pj.midi);
    defaultFx(pj.fx);
    if (version >= 6) memcpy(&pj.fx, oldFx, sizeof(FxSettings));
    else if (hasFx) {
        const int16_t* v = reinterpret_cast<const int16_t*>(oldFx);
        memcpy(pj.fx.delay, v, kOldFxShared);
        v += kOldFxShared / 2;
        memcpy(pj.fx.amp, v, kOldParts * kFxParams * 2);
        v += kOldParts * kFxParams;
        memcpy(pj.fx.send, v, kOldParts * kSends * 2);
    }
    if (!hasSlices) {
        memset(pj.slices, 0, sizeof(pj.slices));
        for (SliceMap& m : pj.slices) m.sample = -1;
    }
    memset(pj.loops, 0, sizeof(pj.loops));
    for (LoopFit& f : pj.loops) f.sample = -1;
}

bool readHeader(ByteSource& in, ProjectHeader& h) { return in.read(&h, sizeof(h)) && headerOk(h); }

bool readProject(ByteSource& in, Project& scratch, Project& out, const SampleLib* lib, int* missing) {
    if (missing) *missing = 0;
    ProjectHeader h;
    if (!readHeader(in, h)) return false;
    if (!in.read(&scratch, h.payloadSize)) return false;
    uint32_t crc = crc32(&scratch, h.payloadSize);
    if (h.version < 5)   // before version 5 a part's preset was one signed byte (-1 = none) with padding after it
        for (int i = 0; i < kOldParts; ++i) scratch.parts[i].preset = (int16_t)(int8_t)(scratch.parts[i].preset & 0xFF);
    if (h.version < kProjectVersion) widenOldProject(scratch, h.payloadSize, h.version);   // (an older file has the default lane channels and no effects: it sounds as it did)
    if (h.version >= 2) {
        // the sample table: read, checked with the project, then every reference renumbered for this card
        uint8_t c[2];
        if (!in.read(c, 2)) return false;
        crc = crc32(c, 2, crc);
        const int count = c[0] | (c[1] << 8);
        for (int i = 0; i < kMaxSamples; ++i) gMap[i] = -1;
        char key[256];
        for (int e = 0; e < count; ++e) {
            uint8_t hd[3];
            if (!in.read(hd, 3)) return false;
            crc = crc32(hd, 3, crc);
            const int old = hd[0] | (hd[1] << 8), len = hd[2];
            if (!in.read(key, (size_t)len)) return false;
            crc = crc32(key, (size_t)len, crc);
            key[len] = 0;
            if (!lib || old < 0 || old >= kMaxSamples) continue;
            const int now = lib->find(key);
            if (now >= 0) gMap[old] = (int16_t)now;
            else {
                if (missing) ++*missing;
                gMap[old] = 0;   // a sample that is not on this card: the lane plays the first sample instead of a wrong one
                for (SliceMap& m : scratch.slices) if (m.sample == old) { m.sample = -1; m.count = 0; }   // (but not with its slices)
                for (LoopFit& f : scratch.loops) if (f.sample == old) f.sample = -1;
            }
        }
        if (crc != h.crc) return false;
        if (lib) remapSamples(scratch, gMap, kMaxSamples);
    } else if (crc != h.crc) {
        return false;
    }
    sanitize(scratch);
    // CLOCK is the project's. Before version 9 it did nothing, so what a file holds there means nothing
    const int16_t clock = h.version < 9 ? (int16_t)0 : scratch.parts[0].pages[PG_GLOB][4];
    for (Part& p : scratch.parts) p.pages[PG_GLOB][4] = clock;
    out = scratch;
    return true;
}

void headerInfo(const ProjectHeader& h, SlotInfo& out) {
    memcpy(out.name, h.name, sizeof(out.name));
    out.name[sizeof(out.name) - 1] = 0;
    out.usedPatterns = h.usedPatterns;
    out.songs = h.songs;
    out.bpm = h.bpm;
}

template <class T>
static void clampField(T& v, int lo, int hi) {
    if ((int)v < lo) v = (T)lo;
    if ((int)v > hi) v = (T)hi;
}

static void sanitizePages(int16_t* v, const uint8_t* pageIds, int pages, int sampleMax) {
    for (int g = 0; g < pages; ++g)
        for (int i = 0; i < kParamsPerPage; ++i) {
            const ParamDef& p = pageDef(pageIds[g]).p[i];
            clampField(v[g * kParamsPerPage + i], p.min, p.unit == Unit::Sample ? sampleMax : p.max);
        }
}

void sanitize(Project& pj) {
    pj.name[sizeof(pj.name) - 1] = 0;
    clampField(pj.bpm, lim::kBpm.lo, lim::kBpm.hi);
    clampField(pj.swing, lim::kSwing.lo, lim::kSwing.hi);
    clampField(pj.key, lim::kKey.lo, lim::kKey.hi);
    clampField(pj.scale, 0, kScaleCount - 1);
    clampField(pj.master, lim::kLevel.lo, lim::kLevel.hi);
    static const uint8_t kSynthIds[kSynthPages] = {PG_OSC1, PG_OSC2, PG_SUB, PG_FLT1, PG_FLT2, PG_GRIT, PG_AMP, PG_MOD, PG_GLOB};
    for (Part& p : pj.parts) {
        clampField(p.type, 0, 1);
        clampField(p.voices, 1, lim::voicesMax(p.type == PT_SAMPLER));
        clampField(p.level, lim::kLevel.lo, lim::kLevel.hi);
        clampField(p.priority, lim::kPrio.lo, lim::kPrio.hi);
        clampField(p.preset, -1, 32000);   // an id; one the card no longer has shows no name
        migratePages(p.pages);
        sanitizePages(&p.pages[0][0], kSynthIds, kSynthPages, 0);
    }
    // the one-heavy-filter rule, as the knobs keep it (a file from elsewhere may break it): FILTER 2 falls back
    for (int i = 0; i < kParts; ++i) {
        const cost::VoiceDesc d = descOf(pj, i);
        if (!cost::heavyRuleOk(d)) pj.parts[i].pages[PG_FLT2][0] = (int16_t)menuOf(cost::lightFallback(d.f2));
    }
    for (Pattern& pat : pj.patterns)
        for (Lane& l : pat.lanes) {
            clampField(l.part, 0, kParts - 1);
            clampField(l.root, lim::kRoot.lo, lim::kRoot.hi);
            clampField(l.n, 1, kMaxSteps);
            clampField(l.k, 0, l.n);
            l.r = (uint8_t)(l.r % l.n);
            l.eu = l.eu ? 1 : 0;
            clampField(l.level, lim::kLevel.lo, lim::kLevel.hi);
            l.mute = l.mute ? 1 : 0;
            clampField(l.gate, lim::kGate.lo, lim::kGate.hi);
            clampField(l.arp.mode, 0, kArpModeCount - 1);
            clampField(l.arp.rate, 0, kArpRateCount - 1);
            clampField(l.arp.oct, lim::kArpOct.lo, lim::kArpOct.hi);
            clampField(l.arp.gate, lim::kArpGate.lo, lim::kArpGate.hi);
            // the sample number is checked against the library at play time (the card's samples may differ from the saving one)
            sanitizePages(&l.smp[0][0], kLanePageIds, kLanePages, 32767);
            for (Step& s : l.st) {
                s.ov = s.ov ? 1 : 0;
                clampField(s.note, lim::kNote.lo, lim::kNote.hi);
                clampField(s.vel, lim::kVel.lo, lim::kVel.hi);
                clampField(s.gate, lim::kGate.lo, lim::kGate.hi);
                clampField(s.prob, lim::kProb.lo, lim::kProb.hi);
                clampField(s.chord, 0, kChordCount - 1);
                clampField(s.inv, lim::kInv.lo, lim::kInv.hi);
                s.spread = s.spread ? 1 : 0;
                clampField(s.strum, lim::kStrum.lo, lim::kStrum.hi);
                clampField(s.nLocks, 0, kLocksPerStep);
                int n = 0;
                for (int i = 0; i < s.nLocks; ++i) {
                    Lock lk = s.locks[i];
                    const int lpg = lockPage(lk.key), lpr = lockParam(lk.key);
                    if (lpg >= PG_COUNT && !fxLockableParam(lpg, lpr)) continue;   // (an effects lock: a send, or one of the amp's knobs)
                    bool dup = false;
                    for (int j = 0; j < n; ++j) dup = dup || s.locks[j].key == lk.key;
                    if (dup) continue;
                    if (lpg >= PG_COUNT) clampField(lk.value, 0, fxMax(fxDef(lpg == PG_FXSEND ? FX_SENDS : FX_AMP, lpr)));
                    else {
                        const ParamDef& p = pageDef(lpg).p[lpr];
                        clampField(lk.value, p.min, p.unit == Unit::Sample ? 32767 : p.max);
                    }
                    s.locks[n++] = lk;
                }
                s.nLocks = (uint8_t)n;
            }
        }
    refreshIdleParts(pj);
    sanitizeFx(pj.fx);
    for (LoopFit& f : pj.loops)
        if (f.sample < 0 || f.start >= f.end || f.end >= f.frames) f.sample = -1;
    for (SliceMap& m : pj.slices) {
        if (m.sample < 0) { m.sample = -1; m.count = 0; continue; }
        clampField(m.count, 0, kSlices);
        uint32_t last = 0;
        int n = 0;
        for (int i = 0; i < m.count; ++i) {   // in order and inside the sample, or not at all
            Slice s = m.s[i];
            if (s.start >= m.frames || (n > 0 && s.start <= last)) continue;
            clampField(s.pitch, lim::kNote.lo, lim::kNote.hi);
            clampField(s.level, 0, 127);
            s.flags &= SLICE_REVERSE | SLICE_MUTED;
            s.pad = 0;
            last = s.start;
            m.s[n++] = s;
        }
        m.count = (uint8_t)n;
    }
    for (LaneMidi& m : pj.midi) {
        if (m.ch > lim::kMidiCh.hi) m.ch = 0;   // a damaged channel: the lane's MIDI off, not some other channel
        clampField(m.note, lim::kMidiNote.lo, lim::kMidiNote.hi);
    }
    for (Song& s : pj.songs) {
        clampField(s.nRows, 0, kSongRows);
        s.loop = s.loop ? 1 : 0;
        for (SongRow& r : s.rows) {
            clampField(r.pat, 0, kPatterns - 1);
            clampField(r.rep, lim::kSongRep.lo, lim::kSongRep.hi);
        }
    }
}

// ==== NMPJ: the v10 project file (see ProjectFile.h)
namespace v10 {
namespace {

static_assert(cap::kLanes <= 255 && cap::kMaxSteps <= 256 && cap::kWorldSlots <= 255 && cap::kGrounds <= 255, "a lane, a step, a slot and a Ground are a byte each");
static_assert(cap::kSoundParams <= 255 && cap::kColourParams <= 255 && cap::kListenPoints <= 255 && cap::kWorldKnobs <= 255, "counts stored as bytes");
static_assert(cap::kGroundSteps <= 65535 && cap::kGroundLocks <= 65535, "a Ground's step and lock counts are 16 bits");
static_assert(kSliceMaps <= 255 && kLoopFits <= 255 && kSlices <= 255, "slice and loop tables are counted in bytes");

// Section versions. A section's payload changes meaning: its version moves and an older reader skips it. Appending a field does not.
constexpr uint16_t kSectionVersion = 1;
// The size of one table record as written now (a reader takes what it knows of a longer one and defaults what a shorter one lacks).
constexpr int kStepBytes = 10, kLockBytes = 8, kListenBytes = 6, kSliceBytes = 7;
enum LockKind : uint8_t { LK_PARAM, LK_STEP };   // append-only: a lock names a ParamId, or a step extra (LockStep)
constexpr int kSkipChunk = 64;

// ---- writing: every encoder runs into an Out. One with no sink only counts, so a record is measured first and its length goes ahead of it,
// and the body's CRC is known before the header is written: no buffer, at the price of encoding a few times (pure CPU, ~40 KB).
struct Out {
    ByteSink* sink = nullptr;
    bool crcOn = false, ok = true;
    uint32_t n = 0, crc = 0;
    void raw(const void* p, size_t len) {
        if (crcOn) crc = crc32(p, len, crc);
        n += (uint32_t)len;
        if (sink && ok) ok = sink->write(p, len);
    }
    void u8(int v) { const uint8_t b = (uint8_t)v; raw(&b, 1); }
    void u16(int v) { u8(v & 0xFF); u8((v >> 8) & 0xFF); }
    void u32(uint32_t v) { u16((int)(v & 0xFFFF)); u16((int)(v >> 16)); }
};
template <class F> void record(Out& o, F&& f) {   // u16 length, then the payload
    Out m;
    f(m);
    o.u16((int)m.n);
    f(o);
}
template <class F> void section(Out& o, uint32_t t, int* count, F&& f) {
    Out m;
    f(m);
    o.u32(t);
    o.u16(kSectionVersion);
    o.u16(0);   // flags: none yet
    o.u32(m.n);
    f(o);
    ++*count;
}

// ---- reading: a cursor over a bounded span of the stream. A read past its end gives the caller's default (a shorter record from an older
// writer); a span that claims more than its parent holds is damage and fails the file. Bytes left in a span are skipped (a newer writer's).
struct In {
    ByteSource* src;
    bool ok;
    uint32_t crc;
    bool raw(void* p, size_t n) {
        if (ok && !src->read(p, n)) ok = false;
        if (ok) crc = crc32(p, n, crc);
        return ok;
    }
};
struct Cur {
    In* in;
    uint32_t left;
    bool take(void* p, size_t n) {
        if (n > left || !in->ok) return false;
        left -= (uint32_t)n;
        return in->raw(p, n);
    }
    int u8(int def) { uint8_t b; return take(&b, 1) ? b : def; }
    int u16(int def) { uint16_t v; return take(&v, 2) ? v : def; }   // (little-endian host: checked above)
    uint32_t u32(uint32_t def) { uint32_t v; return take(&v, 4) ? v : def; }
    int16_t i16(int def) { return (int16_t)u16((uint16_t)def); }
    Cur sub(uint32_t len) {
        if (len > left) { in->ok = false; return {in, 0}; }
        left -= len;
        return {in, len};
    }
    Cur sub16() { return sub((uint32_t)u16(0)); }
    void skip() {
        uint8_t junk[kSkipChunk];
        while (left && in->ok) {
            const uint32_t n = left < (uint32_t)kSkipChunk ? left : (uint32_t)kSkipChunk;
            take(junk, n);
        }
    }
};

// What a fresh Ground is, for "is this Ground worth a section" and "is this step worth a record". Made on the first save (the SDRAM heap on
// the board, as the old format's sample table): exactly makeGround's bytes, so the reader, which starts every Ground from makeGround, agrees.
Ground* gBlank = nullptr;
const Ground& blank() {
    if (!gBlank) {
        gBlank = new Ground;
        makeGround(*gBlank);
    }
    return *gBlank;
}
bool gUsed[kMaxSamples];
int16_t gMap[kMaxSamples];

// How many of a unit's values to write: its table's count when the build knows it (a later firmware gives appended ones their defaults), else
// up to the last non-zero (an unknown unit keeps its values, and a missing value reads as 0).
int textLen(const char* s, int max) {   // (strnlen is POSIX, not in every C library the board builds with)
    int n = 0;
    while (n < max && s[n]) ++n;
    return n;
}

int valueCount(const int16_t* v, int size, UnitId unit, ParamsOf paramsOf) {
    int n = 0;
    if (paramsOf && unit != core::kNoUnit && paramsOf(unit, &n)) return n < size ? n : size;
    n = size;
    while (n > 0 && v[n - 1] == 0) --n;
    return n;
}
void putValues(Out& o, const int16_t* v, int n) {
    o.u8(n);
    for (int i = 0; i < n; ++i) o.u16(v[i]);
}
void getValues(Cur& c, int16_t* v, int size) {
    const int n = c.u8(0);
    for (int i = 0; i < n; ++i) {
        const int16_t x = c.i16(i < size ? v[i] : 0);
        if (i < size) v[i] = x;
    }
}

// ---- META
void putMeta(Out& o, const Project& pj) {
    const int len = textLen(pj.name, (int)sizeof(pj.name) - 1);
    o.u8(len);
    o.raw(pj.name, (size_t)len);
    o.u16(pj.bpm);
    o.u8(pj.swing);
    o.u8(pj.key);
    o.u8(pj.scale);
    o.u8(pj.master);
}
void getMeta(Cur& c, Project& pj) {
    const int len = c.u8(-1);
    if (len >= 0) {
        memset(pj.name, 0, sizeof(pj.name));
        bool end = false;
        for (int i = 0; i < len; ++i) {
            const int ch = c.u8(0);
            end = end || ch == 0;   // the name ends at its first zero
            if (!end && i < (int)sizeof(pj.name) - 1) pj.name[i] = (char)ch;
        }
    }
    pj.bpm = (uint16_t)c.u16(pj.bpm);
    pj.swing = (uint8_t)c.u8(pj.swing);
    pj.key = (uint8_t)c.u8(pj.key);
    pj.scale = (uint8_t)c.u8(pj.scale);
    pj.master = (uint8_t)c.u8(pj.master);
}

// ---- KIT: one record per lane's sound
void putSound(Out& o, const Sound& s, ParamsOf paramsOf) {
    o.u16(s.engine);
    o.u16(s.preset);
    o.u8(s.voices);
    o.u8(s.priority);
    o.u8(s.mute);
    o.u8(s.midiCh);
    o.u8(s.midiNote);
    putValues(o, s.params, valueCount(s.params, cap::kSoundParams, s.engine, paramsOf));
    putValues(o, s.colour, valueCount(s.colour, cap::kColourParams, core::unit::Colour, paramsOf));
    o.u8(cap::kListenPoints);
    o.u8(kListenBytes);
    for (const Listen& l : s.listens) {
        o.u8(l.source);
        o.u8(l.slot);
        o.u8(l.index);
        o.u8(l.mode);
        o.u16(l.depth);
    }
}
void getSound(Cur& c, Sound& s, ParamsOf paramsOf) {
    const uint8_t ch = s.midiCh, note = s.midiNote;   // makeProject's channel map stays unless the file says otherwise
    makeSound(s, (UnitId)c.u16(core::kNoUnit), paramsOf);
    s.preset = c.i16(s.preset);
    s.voices = (uint8_t)c.u8(s.voices);
    s.priority = (uint8_t)c.u8(s.priority);
    s.mute = (uint8_t)c.u8(s.mute);
    s.midiCh = (uint8_t)c.u8(ch);
    s.midiNote = (uint8_t)c.u8(note);
    getValues(c, s.params, cap::kSoundParams);
    getValues(c, s.colour, cap::kColourParams);
    const int n = c.u8(0), bytes = c.u8(0);
    for (int i = 0; i < n; ++i) {
        Cur r = c.sub((uint32_t)bytes);
        if (i < cap::kListenPoints) {
            Listen& l = s.listens[i];
            l.source = (uint8_t)r.u8(l.source);
            l.slot = (uint8_t)r.u8(l.slot);
            l.index = (uint8_t)r.u8(l.index);
            l.mode = (uint8_t)r.u8(l.mode);
            l.depth = r.i16(l.depth);
        }
        r.skip();
    }
}

// ---- FX: blocks keyed by the effect's unit id, each a rows x columns table (X04/X10 re-key them into slots, as new blocks)
struct FxBlock { UnitId unit; int16_t* v; int rows, cols; };
int fxBlocks(FxSettings& fx, FxBlock* out) {
    int n = 0;
    out[n++] = {core::unit::FxDelay, fx.delay, 1, kFxParams};
    out[n++] = {core::unit::FxReverb, fx.reverb, 1, kFxParams};
    out[n++] = {core::unit::FxChorus, fx.chorus, 1, kFxParams};
    out[n++] = {core::unit::FxComp, fx.comp, 1, kFxParams};
    out[n++] = {core::unit::FxAmp, &fx.amp[0][0], kFxParts, kFxParams};
    out[n++] = {core::unit::FxSend, &fx.send[0][0], kFxParts, kSends};
    return n;
}
constexpr int kFxBlocks = 6;
void putFx(Out& o, const FxSettings& fxIn) {
    FxBlock b[kFxBlocks];
    const int n = fxBlocks(const_cast<FxSettings&>(fxIn), b);   // (read only)
    o.u8(n);
    for (int i = 0; i < n; ++i) {
        o.u16(b[i].unit);
        o.u8(b[i].rows);
        o.u8(b[i].cols);
        for (int k = 0; k < b[i].rows * b[i].cols; ++k) o.u16(b[i].v[k]);
    }
}
void getFx(Cur& c, FxSettings& fx) {
    FxBlock b[kFxBlocks];
    const int known = fxBlocks(fx, b), n = c.u8(0);
    for (int i = 0; i < n; ++i) {
        const UnitId unit = (UnitId)c.u16(core::kNoUnit);
        const int rows = c.u8(0), cols = c.u8(0);
        const FxBlock* to = nullptr;
        for (int k = 0; k < known; ++k) if (b[k].unit == unit) to = &b[k];
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < cols; ++k) {
                const bool in = to && r < to->rows && k < to->cols;
                const int16_t v = c.i16(in ? to->v[r * to->cols + k] : 0);
                if (in) to->v[r * to->cols + k] = v;
            }
    }
}

// ---- GRND: one section per Ground that differs from a new one
// A lock goes in as what it names: a ParamId against its lane's engine, or a step extra. One the reader would refuse (an engine lock on a
// silent sound) is false here; the writer leaves it out and a load drops it, so a load and a save give back the same bytes.
struct Named { int lane, step, kind, index; UnitId unit; int16_t value; };
bool nameLock(const StepLock& lk, const Project& pj, Named* out) {
    if (lk.pos >= cap::kGroundSteps) return false;
    const int lane = lk.pos / cap::kMaxSteps;
    const UnitId engine = pj.sounds[lane].engine;
    core::ParamId p;
    *out = {lane, lk.pos % cap::kMaxSteps, LK_PARAM, 0, core::kNoUnit, lk.value};
    if (lockParam(lk.key, engine, &p)) {
        if (lockKeyOf(p, engine) != lk.key) return false;
        out->index = p.index;
        out->unit = p.unit;
        return true;
    }
    const int e = lockStep(lk.key);
    if (e < 0) return false;
    out->kind = LK_STEP;
    out->index = e;
    return true;
}

void putGround(Out& o, const Ground& g, int index, const Project& pj) {
    const Ground& z = blank();
    o.u8(index);
    record(o, [&](Out& r) {
        r.u8(g.bars);
        r.u8(g.swing);
        r.u16(g.bpm);
        r.u8(g.rampBars);
        r.u32(g.seed);
    });
    o.u8(cap::kLanes);
    for (const LaneHead& h : g.lanes)
        record(o, [&](Out& r) {
            r.u8(h.source); r.u8(h.world); r.u8(h.follow); r.u8(h.channel); r.u8(h.combine); r.u8(h.energy);
            r.u8(h.len); r.u8(h.euK); r.u8(h.euR); r.u8(h.root); r.u8(h.gate);
            r.u8(h.arp.mode); r.u8(h.arp.rate); r.u8(h.arp.oct); r.u8(h.arp.gate);
        });
    o.u8(cap::kWorldSlots);
    for (const WorldSetup& w : g.worlds)
        record(o, [&](Out& r) {
            r.u16(w.type);
            r.u8(cap::kWorldKnobs);
            for (uint8_t k : w.knobs) r.u8(k);
            r.u8(w.mischief); r.u8(w.quantize); r.u8(w.cycle); r.u8(w.hear); r.u8(w.grid);
            r.u32(w.seed);
        });
    int steps = 0;
    for (int i = 0; i < cap::kGroundSteps; ++i) steps += memcmp(&g.steps[i], &z.steps[i], sizeof(StepCore)) != 0;
    o.u16(steps);
    o.u8(kStepBytes);
    for (int i = 0; i < cap::kGroundSteps; ++i) {
        const StepCore& s = g.steps[i];
        if (!memcmp(&s, &z.steps[i], sizeof(StepCore))) continue;
        o.u8(i / cap::kMaxSteps); o.u8(i % cap::kMaxSteps);
        o.u8(s.flags); o.u8(s.note); o.u8(s.vel); o.u8(s.gate); o.u8(s.prob); o.u8(s.micro); o.u8(s.energy); o.u8(s.cond);
    }
    const int nLocks = g.nLocks < cap::kGroundLocks ? g.nLocks : cap::kGroundLocks;
    int locks = 0;
    Named l;
    for (int i = 0; i < nLocks; ++i) locks += nameLock(g.locks[i], pj, &l);
    o.u16(locks);
    o.u8(kLockBytes);
    for (int i = 0; i < nLocks; ++i) {
        if (!nameLock(g.locks[i], pj, &l)) continue;
        o.u8(l.lane); o.u8(l.step); o.u8(l.kind); o.u8(l.index); o.u16(l.unit); o.u16(l.value);
    }
}
void getGround(Cur& c, Project& pj) {
    const int index = c.u8(-1);
    if (index < 0 || index >= cap::kGrounds) return;
    Ground& g = pj.grounds[index];
    makeGround(g);   // a second section for the same Ground replaces the first
    {
        Cur r = c.sub16();
        g.bars = (uint8_t)r.u8(g.bars);
        g.swing = (uint8_t)r.u8(g.swing);
        g.bpm = (uint16_t)r.u16(g.bpm);
        g.rampBars = (uint8_t)r.u8(g.rampBars);
        g.seed = r.u32(g.seed);
        r.skip();
    }
    const int lanes = c.u8(0);
    for (int i = 0; i < lanes; ++i) {
        Cur r = c.sub16();
        if (i < cap::kLanes) {
            LaneHead& h = g.lanes[i];
            h.source = (uint8_t)r.u8(h.source); h.world = (uint8_t)r.u8(h.world); h.follow = (uint8_t)r.u8(h.follow);
            h.channel = (uint8_t)r.u8(h.channel); h.combine = (uint8_t)r.u8(h.combine); h.energy = (uint8_t)r.u8(h.energy);
            h.len = (uint8_t)r.u8(h.len); h.euK = (uint8_t)r.u8(h.euK); h.euR = (uint8_t)r.u8(h.euR);
            h.root = (uint8_t)r.u8(h.root); h.gate = (uint8_t)r.u8(h.gate);
            h.arp.mode = (uint8_t)r.u8(h.arp.mode); h.arp.rate = (uint8_t)r.u8(h.arp.rate);
            h.arp.oct = (uint8_t)r.u8(h.arp.oct); h.arp.gate = (uint8_t)r.u8(h.arp.gate);
        }
        r.skip();
    }
    const int worlds = c.u8(0);
    for (int i = 0; i < worlds; ++i) {
        Cur r = c.sub16();
        if (i < cap::kWorldSlots) {
            WorldSetup& w = g.worlds[i];
            w.type = (UnitId)r.u16(w.type);
            const int knobs = r.u8(0);
            for (int k = 0; k < knobs; ++k) {
                const int v = r.u8(k < cap::kWorldKnobs ? w.knobs[k] : 0);
                if (k < cap::kWorldKnobs) w.knobs[k] = (uint8_t)v;
            }
            w.mischief = (uint8_t)r.u8(w.mischief); w.quantize = (uint8_t)r.u8(w.quantize); w.cycle = (uint8_t)r.u8(w.cycle);
            w.hear = (uint8_t)r.u8(w.hear); w.grid = (uint8_t)r.u8(w.grid);
            w.seed = r.u32(w.seed);
        }
        r.skip();
    }
    const int steps = c.u16(0), stepBytes = c.u8(0);
    for (int i = 0; i < steps && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)stepBytes);
        const int lane = r.u8(-1), step = r.u8(-1);
        if (lane >= 0 && lane < cap::kLanes && step >= 0 && step < cap::kMaxSteps) {
            StepCore& s = stepAt(g, lane, step);
            s.flags = (uint8_t)r.u8(s.flags); s.note = (int8_t)r.u8((uint8_t)s.note); s.vel = (uint8_t)r.u8(s.vel);
            s.gate = (uint8_t)r.u8(s.gate); s.prob = (uint8_t)r.u8(s.prob); s.micro = (int8_t)r.u8((uint8_t)s.micro);
            s.energy = (uint8_t)r.u8(s.energy); s.cond = (uint8_t)r.u8(s.cond);
        }
        r.skip();
    }
    // Locks resolve against the lane's engine as KIT gave it (KIT is written first). One that names another unit is dropped.
    const int locks = c.u16(0), lockBytes = c.u8(0);
    for (int i = 0; i < locks && c.in->ok; ++i) {
        Cur r = c.sub((uint32_t)lockBytes);
        const int lane = r.u8(-1), step = r.u8(-1), kind = r.u8(-1), index = r.u8(-1);
        const UnitId unit = (UnitId)r.u16(core::kNoUnit);
        const int16_t value = r.i16(0);
        r.skip();
        if (lane < 0 || lane >= cap::kLanes || step < 0 || step >= cap::kMaxSteps || index < 0) continue;
        int key = -1;
        if (kind == LK_PARAM) key = lockKeyOf({unit, (uint8_t)index}, pj.sounds[lane].engine);
        else if (kind == LK_STEP && index < kLockSteps) key = lockKeyOfStep((LockStep)index);
        if (key >= 0) setLock(g, stepPos(lane, step), (uint8_t)key, value);   // (a full step or pool drops it)
    }
}

// ---- SLIC, LOOP: the used entries, each with its place in the table
void putSlices(Out& o, const Project& pj) {
    int n = 0;
    for (const SliceMap& m : pj.slices) n += m.sample >= 0;
    o.u8(n);
    for (int i = 0; i < kSliceMaps; ++i) {
        const SliceMap& m = pj.slices[i];
        if (m.sample < 0) continue;
        record(o, [&](Out& r) {
            r.u8(i);
            r.u16(m.sample);
            r.u32(m.frames);
            const int count = m.count < kSlices ? m.count : kSlices;
            r.u8(count);
            r.u8(kSliceBytes);
            for (int k = 0; k < count; ++k) {
                r.u32(m.s[k].start);
                r.u8(m.s[k].pitch);
                r.u8(m.s[k].level);
                r.u8(m.s[k].flags);
            }
        });
    }
}
void getSlices(Cur& c, Project& pj) {
    const int n = c.u8(0);
    for (int e = 0; e < n; ++e) {
        Cur r = c.sub16();
        const int i = r.u8(-1);
        if (i >= 0 && i < kSliceMaps) {
            SliceMap& m = pj.slices[i];
            memset(&m, 0, sizeof(m));
            m.sample = r.i16(-1);
            m.frames = r.u32(0);
            const int count = r.u8(0), bytes = r.u8(0);
            int kept = 0;
            for (int k = 0; k < count; ++k) {
                Cur q = r.sub((uint32_t)bytes);
                Slice s = {};
                s.start = q.u32(0);
                s.pitch = (int8_t)q.u8(0);
                s.level = (uint8_t)q.u8(127);
                s.flags = (uint8_t)q.u8(0);
                q.skip();
                if (kept < kSlices) m.s[kept++] = s;
            }
            m.count = (uint8_t)kept;
        }
        r.skip();
    }
}
void putLoops(Out& o, const Project& pj) {
    int n = 0;
    for (const LoopFit& f : pj.loops) n += f.sample >= 0;
    o.u8(n);
    for (int i = 0; i < kLoopFits; ++i) {
        const LoopFit& f = pj.loops[i];
        if (f.sample < 0) continue;
        record(o, [&](Out& r) {
            r.u8(i);
            r.u16(f.sample); r.u16(f.wantS); r.u16(f.wantE);
            r.u8(f.algo); r.u8(f.search); r.u8(f.fadeKey); r.u8(f.corr);
            r.u32(f.frames); r.u32(f.start); r.u32(f.end);
        });
    }
}
void getLoops(Cur& c, Project& pj) {
    const int n = c.u8(0);
    for (int e = 0; e < n; ++e) {
        Cur r = c.sub16();
        const int i = r.u8(-1);
        if (i >= 0 && i < kLoopFits) {
            LoopFit& f = pj.loops[i];
            memset(&f, 0, sizeof(f));
            f.sample = r.i16(-1); f.wantS = r.i16(0); f.wantE = r.i16(0);
            f.algo = (uint8_t)r.u8(0); f.search = (uint8_t)r.u8(0); f.fadeKey = (uint8_t)r.u8(0); f.corr = (uint8_t)r.u8(0);
            f.frames = r.u32(0); f.start = r.u32(0); f.end = r.u32(0);
        }
        r.skip();
    }
}

// ---- SMPL: the lasting name (SampleLib::keyOf) of every sample number the project uses, so another card's numbering finds them.
// Today slices and loop points; the sampler engine's sample parameter joins here when it is a registry row (X03/X04).
void markSamples(const Project& pj, int count) {
    memset(gUsed, 0, sizeof(gUsed));
    for (const SliceMap& m : pj.slices) if (m.sample >= 0 && m.sample < count) gUsed[m.sample] = true;
    for (const LoopFit& f : pj.loops) if (f.sample >= 0 && f.sample < count) gUsed[f.sample] = true;
}
void putSamples(Out& o, const Project& pj, const SampleLib* lib) {
    const int count = lib ? (lib->count < kMaxSamples ? lib->count : kMaxSamples) : 0;
    markSamples(pj, count);
    char key[256];
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (gUsed[i]) {
            lib->keyOf(i, key, sizeof(key));
            n += key[0] != 0;
        }
    o.u16(n);
    for (int i = 0; i < count; ++i) {
        if (!gUsed[i]) continue;
        lib->keyOf(i, key, sizeof(key));
        const size_t len = (size_t)textLen(key, 255);
        if (!len) continue;
        o.u16(i);
        o.u8((int)len);
        o.raw(key, len);
    }
}
void getSamples(Cur& c, const SampleLib* lib, int* missing) {
    const int n = c.u16(0);
    char key[256];
    for (int e = 0; e < n && c.in->ok; ++e) {
        const int old = c.i16(-1), len = c.u8(0);
        int got = 0;
        for (int k = 0; k < len; ++k) {
            const int ch = c.u8(-1);
            if (ch >= 0) key[got++] = (char)ch;
        }
        key[got] = 0;
        if (!lib || old < 0 || old >= kMaxSamples) continue;
        const int now = lib->find(key);
        gMap[old] = (int16_t)now;
        if (now < 0 && missing) ++*missing;
    }
}
void remap(Project& pj) {   // a number SMPL did not name, or one this card lacks: its slices or loop points go
    auto to = [](int s) { return s >= 0 && s < kMaxSamples ? gMap[s] : (int16_t)-1; };
    for (SliceMap& m : pj.slices)
        if (m.sample >= 0 && (m.sample = to(m.sample)) < 0) m.count = 0;
    for (LoopFit& f : pj.loops)
        if (f.sample >= 0) f.sample = to(f.sample);
}

// After sanitize: what no section stores goes back to its new value (a free slice map or loop fit, slices past a map's count), so the project a
// file loads is the one it saves back.
void tidy(Project& pj) {
    for (SliceMap& m : pj.slices) {
        if (m.sample < 0) {
            memset(&m, 0, sizeof(m));
            m.sample = -1;
        } else {
            memset(&m.s[m.count], 0, (size_t)(kSlices - m.count) * sizeof(Slice));
        }
    }
    for (LoopFit& f : pj.loops)
        if (f.sample < 0) {
            memset(&f, 0, sizeof(f));
            f.sample = -1;
        }
    Named l;
    for (Ground& g : pj.grounds)   // a lock a later KIT section left nameless (its lane went silent)
        for (int i = g.nLocks - 1; i >= 0; --i)
            if (!nameLock(g.locks[i], pj, &l)) removeLock(g, g.locks[i].pos, g.locks[i].key);
}

void putBody(Out& o, const Project& pj, ParamsOf paramsOf, const SampleLib* lib, int* sections, int* grounds) {
    *sections = *grounds = 0;
    section(o, kTagMeta, sections, [&](Out& s) { putMeta(s, pj); });
    section(o, kTagKit, sections, [&](Out& s) {   // ahead of every GRND: a lock resolves against its lane's engine
        s.u8(cap::kLanes);
        for (const Sound& snd : pj.sounds) record(s, [&](Out& r) { putSound(r, snd, paramsOf); });
    });
    section(o, kTagFx, sections, [&](Out& s) { putFx(s, pj.fx); });
    for (int i = 0; i < cap::kGrounds; ++i) {
        if (!memcmp(&pj.grounds[i], &blank(), sizeof(Ground))) continue;
        section(o, kTagGround, sections, [&](Out& s) { putGround(s, pj.grounds[i], i, pj); });
        ++*grounds;
    }
    section(o, kTagSlices, sections, [&](Out& s) { putSlices(s, pj); });
    section(o, kTagLoops, sections, [&](Out& s) { putLoops(s, pj); });
    section(o, kTagSamples, sections, [&](Out& s) { putSamples(s, pj, lib); });
}

}  // namespace

bool writeProject(const Project& pj, ByteSink& sink, ParamsOf paramsOf, const SampleLib* lib) {
    int sections = 0, grounds = 0;
    Out m;
    m.crcOn = true;
    putBody(m, pj, paramsOf, lib, &sections, &grounds);
    Out o;
    o.sink = &sink;
    o.raw("NMPJ", 4);
    o.u16(kFormatVersion);
    o.u16(sections);
    o.u32((uint32_t)kFileHeaderBytes + m.n);
    o.u32(m.crc);
    char name[sizeof(pj.name)] = {};
    memcpy(name, pj.name, (size_t)textLen(pj.name, (int)sizeof(name) - 1));
    o.raw(name, sizeof(name));
    o.u16(pj.bpm);
    o.u8(grounds);
    o.u8(0);
    putBody(o, pj, paramsOf, lib, &sections, &grounds);
    return o.ok && o.n == (uint32_t)kFileHeaderBytes + m.n;
}

bool readHeader(ByteSource& in, FileHeader& h) {
    uint8_t b[kFileHeaderBytes];
    if (!in.read(b, sizeof(b))) return false;
    auto u16 = [&](int at) { return (uint16_t)(b[at] | b[at + 1] << 8); };
    auto u32 = [&](int at) { return (uint32_t)u16(at) | (uint32_t)u16(at + 2) << 16; };
    memcpy(h.magic, b, 4);
    h.version = u16(4);
    h.sections = u16(6);
    h.size = u32(8);
    h.crc = u32(12);
    memcpy(h.name, b + 16, sizeof(h.name));
    h.name[sizeof(h.name) - 1] = 0;
    h.bpm = u16(32);
    h.grounds = b[34];
    h.songs = b[35];
    return !memcmp(h.magic, "NMPJ", 4) && h.version == kFormatVersion && h.size >= (uint32_t)kFileHeaderBytes && h.size <= kMaxFileBytes;
}

bool readProject(ByteSource& src, Project& scratch, Project& out, ParamsOf paramsOf, const SampleLib* lib, int* missing) {
    if (missing) *missing = 0;
    FileHeader h;
    if (!readHeader(src, h)) return false;
    makeProject(scratch, paramsOf);   // what no section says stays new
    for (int16_t& m : gMap) m = -1;
    bool samples = false;
    In in{&src, true, 0};
    Cur body{&in, h.size - (uint32_t)kFileHeaderBytes};
    for (int i = 0; i < h.sections && in.ok; ++i) {
        if (body.left < 12) return false;   // count-ok: a section's frame is 12 bytes
        const uint32_t t = body.u32(0);
        const int version = body.u16(0);
        body.u16(0);   // flags (none yet)
        Cur s = body.sub(body.u32(0));
        if (version == kSectionVersion) {
            if (t == kTagMeta) getMeta(s, scratch);
            else if (t == kTagKit) {
                const int n = s.u8(0);
                for (int k = 0; k < n && in.ok; ++k) {
                    Cur r = s.sub16();
                    if (k < cap::kLanes) getSound(r, scratch.sounds[k], paramsOf);
                    r.skip();
                }
            } else if (t == kTagFx) getFx(s, scratch.fx);
            else if (t == kTagGround) getGround(s, scratch);
            else if (t == kTagSlices) getSlices(s, scratch);
            else if (t == kTagLoops) getLoops(s, scratch);
            else if (t == kTagSamples) { getSamples(s, lib, missing); samples = true; }
        }
        s.skip();   // the rest of a known section, or all of one this build does not know
    }
    if (!in.ok || body.left != 0 || in.crc != h.crc) return false;
    if (lib && samples) remap(scratch);
    sanitize(scratch, paramsOf);
    tidy(scratch);
    out = scratch;
    return true;
}

void headerInfo(const FileHeader& h, SlotInfo& out) {
    memcpy(out.name, h.name, sizeof(out.name));
    out.name[sizeof(out.name) - 1] = 0;
    out.usedPatterns = h.grounds;
    out.songs = h.songs;
    out.bpm = h.bpm;
}

}  // namespace v10

}  // namespace app
