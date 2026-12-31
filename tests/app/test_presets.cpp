// The preset library on the card (app/PresetFile.h, the library part of Params.cpp): bad files, a stale index, and that
// a file is read only when asked for.
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "PresetHost.h"
#include "app/FxSettings.h"
#include "app/Params.h"
#include "app/PresetFile.h"
#include "app/Roles.h"
#include "engines/Drum.h"
#include "engines/Prism.h"
#include "engines/Registry.h"

using namespace app;
namespace pr = engines::prism;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

// `cat`: a category, which gives its role
static PresetRecord makeRec(int id, const char* name, int cat = 1, int voices = 2) {
    PresetRecord r;
    memset(&r, 0, sizeof(r));
    r.id = (uint16_t)id;
    r.engine = core::unit::Prism;
    r.role = (uint8_t)roleOfPresetCat(cat);
    r.voices = (uint8_t)voices;
    strncpy(r.name, name, kPresetNameMax);
    int np = 0;   // as makeSound gives a sound (past its count: 0)
    const core::ParamDef* pd = engines::paramsOf(core::unit::Prism, &np);
    for (int i = 0; i < np && i < cap::kSoundParams; ++i) r.v[i] = pd[i].def;
    r.send[0] = 40;
    r.send[1] = 20;
    r.mask = PM_DELAY | PM_AMP;
    for (int k = 0; k < kFxParams; ++k) {
        r.delay[k] = (uint8_t)fxDefault(FX_DELAY, k);
        r.amp[k] = (uint8_t)fxDefault(FX_AMP, k);
    }
    r.amp[0] = 2;
    int n = 0;
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &n);
    for (int i = 0; i < n; ++i) r.colour[i] = cd[i].def;
    return r;
}
static std::vector<uint8_t> bytesOf(const PresetRecord& r) {
    std::vector<uint8_t> b(kPresetSize);
    encodePresetFile(r, b.data());
    return b;
}
static void refix(std::vector<uint8_t>& b) { core::wr32(&b[b.size() - 4], core::crc32(b.data(), b.size() - 4)); }
static PresetParse parseBytes(const std::vector<uint8_t>& b, PresetRecord* out = nullptr) {
    PresetRecord tmp;
    return parsePresetFile(b.data(), b.size(), out ? *out : tmp);
}
static int role(int cat) { return (int)roleOfPresetCat(cat); }
static bool isBuiltin(int id) { return !presetIdOk(id); }
static std::vector<int> cardIds() {
    std::vector<int> v;
    for (int k = 0; k < presetCount(); ++k)
        if (!isBuiltin(presetIdAt(k))) v.push_back(presetIdAt(k));
    return v;
}
static int gBuiltins = 0;

struct MemStore : PresetStorage {
    struct F {
        std::vector<uint8_t> data;
        uint32_t stamp = 1;
    };
    std::map<std::string, F> files;
    std::vector<uint8_t> index;
    bool hasIndex = false, folder = true, failWrite = false, failRead = false;
    int fileReads = 0, indexWrites = 0;
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        if (!folder) return false;
        for (auto& kv : files) fn(ctx, kv.first.c_str(), (uint32_t)kv.second.data.size(), kv.second.stamp);
        return true;
    }
    bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) override {
        ++fileReads;
        n = 0;
        auto it = files.find(name);
        if (failRead || it == files.end()) return false;
        n = it->second.data.size() < cap ? it->second.data.size() : cap;
        memcpy(buf, it->second.data.data(), n);
        return it->second.data.size() <= cap;
    }
    bool indexSize(size_t& n) override {
        n = index.size();
        return hasIndex;
    }
    bool readIndex(size_t off, uint8_t* buf, size_t len) override {
        if (!hasIndex || off + len > index.size()) return false;
        memcpy(buf, index.data() + off, len);
        return true;
    }
    bool failFileWrite = false;
    int fileWrites = 0;
    bool failRemove = false;
    bool removeFile(const char* name) override { return !failRemove && files.erase(name) == 1; }
    bool fileExists(const char* name) override { return files.count(name) != 0; }
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override {
        if (failFileWrite) return false;
        ++fileWrites;
        files[name].data.assign(buf, buf + n);
        files[name].stamp += 1;
        return true;
    }
    bool writeIndex(size_t off, const uint8_t* buf, size_t len) override {
        if (off == 0) {
            ++indexWrites;
            index.clear();
            hasIndex = true;
            if (failWrite) return false;
        }
        if (failWrite) return false;
        if (index.size() < off + len) index.resize(off + len);
        memcpy(index.data() + off, buf, len);
        return true;
    }
    void put(const PresetRecord& r, const std::string& file) { files[file].data = bytesOf(r); }
};

static PresetInfo* gMem = nullptr;
static void freshLibrary(int cap = kPresetCap) { presetsInit(gMem, cap); }

static void testFormat() {
    PresetRecord base = makeRec(77, "Round Trip", 3, 4);
    base.place[0] = 200;
    base.place[1] = 7;
    std::vector<uint8_t> good = bytesOf(base);
    PresetRecord got;
    ok(parseBytes(good, &got) == PresetParse::Ok && got.id == 77 && strcmp(got.name, "Round Trip") == 0 &&
           got.engine == core::unit::Prism && got.role == role(3) && got.voices == 4 && got.send[0] == 40 &&
           got.mask == (PM_DELAY | PM_AMP) && memcmp(got.v, base.v, sizeof(got.v)) == 0 &&
           memcmp(got.colour, base.colour, sizeof(got.colour)) == 0 && memcmp(got.delay, base.delay, kFxParams) == 0 &&
           memcmp(got.amp, base.amp, kFxParams) == 0 && got.place[0] == 200 && got.place[1] == 7,
       "a preset file reads back as it was written");
    ok(good[0] == 'D' && good[3] == 'R' && good[4] == 2 && good.size() == 256,
       "the file is 256 bytes starting DBPR, version 2");

    int accepted = 0;
    for (size_t i = 0; i < good.size(); ++i) {
        std::vector<uint8_t> b = good;
        b[i] ^= 0x10;
        accepted += parseBytes(b) == PresetParse::Ok;
    }
    ok(accepted == 0, "a changed byte anywhere is refused (header or checksum): " + std::to_string(accepted));
    for (size_t n :
         {(size_t)0, (size_t)1, (size_t)147, (size_t)148, (size_t)149, (size_t)255, (size_t)257, (size_t)296}) {
        std::vector<uint8_t> b(n, 0);
        ok(parsePresetFile(b.data(), n, got) == PresetParse::Size,
           "a file of " + std::to_string(n) + " bytes is refused");
    }
    {
        std::vector<uint8_t> b = good;
        b[0] = 'X';
        refix(b);
        ok(parseBytes(b) == PresetParse::Magic, "wrong magic");
        b = good;
        b[4] = 3;
        refix(b);
        ok(parseBytes(b) == PresetParse::Version, "a newer version is refused");
        b = good;
        b[4] = 1;
        refix(b);
        ok(parseBytes(b) == PresetParse::Version, "version 1 (CATHODE's) is not read any more");
    }

    struct Bad {
        const char* what;
        size_t off;
        uint8_t val;
    };
    const Bad bad[] = {
        {"id 9 (below the library)", 6, 9},
        {"id 0", 6, 0},
        {"engine 0", 8, 0},
        {"engine 1 (CATHODE, gone)", 8, 1},
        {"engine 2 (no table)", 8, 2},
        {"engine 3 (the sampler: its values are not a synth's)", 8, 3},
        {"engine 13 (COLOUR)", 8, 13},
        {"role ARP (a phrase KIND, no sound's role)", 10, (uint8_t)Role::Arp},
        {"role 200", 10, 200},
        {"0 voices", 11, 0},
        {"6 voices", 11, 6},
        {"73 values", 12, 73},
        {"17 COLOUR values", 13, 17},
        {"an empty name", 16, 0},
        {"a name starting with a space", 16, ' '},
        {"a name with a control character", 18, 7},
        {"a name with a high byte", 18, 0xC3},
        {"a 21 character name", 36, 'x'},
        {"stray bytes after the name's end", 16 + 11, 'z'},
        {"a byte in the last two name bytes", 38, 1},
        {"an unknown mask flag", 43, 64},
    };
    for (const Bad& x : bad) {
        std::vector<uint8_t> b = good;
        b[x.off] = x.val;
        if ((x.off == 6 || x.off == 8) && x.val < 16) b[x.off + 1] = 0;
        if (x.off == 36) {
            for (int i = 16; i < 36; ++i) b[i] = 'a';
        }
        if (x.off == 16 + 11) b[16 + 5] = 0;
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, std::string("refused with a good checksum: ") + x.what);
    }
    {
        std::vector<uint8_t> b = good;
        core::wr16(&b[6], 32000);
        refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 32000 is the player's largest");
        core::wr16(&b[6], kPresetFactoryMore);
        refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 32001 is the factory's again");
        core::wr16(&b[6], kPresetFactoryMoreMax);
        refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "to 32767");
        for (const int none : {0, 9, 32768, 65534, 65535}) {
            core::wr16(&b[6], (uint16_t)none);
            refix(b);
            ok(parseBytes(b) == PresetParse::Field, "id " + std::to_string(none) + " is nobody's");
        }
        core::wr16(&b[6], 10);
        refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 10 is the smallest");
        core::wr16(&b[6], kPresetBuiltinFirst);
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, "id 900 is the engines' own (built in): no card file has it");
        core::wr16(&b[6], kPresetFirstUser - 1);
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, "nor 999");
        core::wr16(&b[6], 77);
        b[10] = 0;
        refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "role NONE is allowed (shown under ALL only)");
    }
    {
        std::vector<uint8_t> b = good;
        int count = 0;
        const core::ParamDef* d = engines::paramsOf(core::unit::Prism, &count);
        core::wr16(&b[kPresetOffValues + 2 * 1], (uint16_t)(d[1].hi + 50));
        core::wr16(&b[kPresetOffValues + 2 * 3], (uint16_t)(int16_t)(d[3].lo - 50));
        b[40] = 255;
        b[44] = 250;
        b[53] = 200;
        refix(b);
        PresetRecord r;
        ok(parseBytes(b, &r) == PresetParse::Ok, "out-of-range values do not refuse the file");
        ok(r.v[1] == d[1].hi && r.v[3] == d[3].lo, "a value outside its ParamDef is held to it");
        ok(r.send[0] == 127, "a send above 127 is held to 127");
        ok(r.amp[0] <= fxMax(fxDef(FX_AMP, 0)) && r.delay[1] <= 127, "effect values are held to their parameters");
        b = good;
        b[12] = 10;
        b[13] = 4;
        core::wr16(&b[kPresetOffValues + 2 * 20], 1);
        core::wr16(&b[kPresetOffColour + 2 * 6], 999);
        refix(b);
        int nc = 0;
        const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &nc);
        ok(parseBytes(b, &r) == PresetParse::Ok && r.v[20] == d[20].def && r.v[9] == base.v[9] &&
               r.colour[6] == cd[6].def && r.colour[3] == base.colour[3],
           "an older file's missing values (an engine's appended parameters) take their defaults");
    }
    {
        PresetRecord dr = makeRec(78, "Deep Kick");
        dr.engine = core::unit::Drum;
        dr.role = (uint8_t)Role::Kick;
        memset(dr.v, 0, sizeof(dr.v));
        memcpy(dr.v, engines::drum::kPresets[0].v, sizeof(engines::drum::kPresets[0].v));
        dr.v[1] = 512;
        std::vector<uint8_t> b = bytesOf(dr);
        PresetRecord r;
        ok(parseBytes(b, &r) == PresetParse::Ok && r.engine == core::unit::Drum && r.role == (uint8_t)Role::Kick &&
               memcmp(r.v, dr.v, sizeof(r.v)) == 0 && b[12] == engines::drum::kDesc.nParams,
           "a DRUM preset reads back as written (its TUNE 512 is no int8), with DRUM's value count");
        core::wr16(&b[8], 999);
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, "an engine this build lacks is refused");
    }
    ok(sizeof(PresetInfo) <= (size_t)kPresetIndexEntry,
       "an index entry in memory is at most 64 bytes: " + std::to_string(sizeof(PresetInfo)));
    ok(presetIndexSize(kPresetCap) < 70000, "the largest index is about 64 KB");
}

static void testNames() {
    ok(presetFileNameOk("0010 Acid Roll.PRS") && presetFileNameOk("a.prs") && presetFileNameOk("MY_BASS-2 (b).PRS"),
       "ordinary file names");
    ok(!presetFileNameOk(".PRS") && !presetFileNameOk(".hidden.PRS") && !presetFileNameOk("x.TXT") &&
           !presetFileNameOk("a/b.PRS") && !presetFileNameOk("a\\b.PRS") && !presetFileNameOk("a:b.PRS") &&
           !presetFileNameOk("caf\xC3\xA9.PRS") && !presetFileNameOk("") &&
           !presetFileNameOk("0123456789012345678901234567890.PRS"),
       "names that are refused: no stem, hidden, wrong extension, separators, non-ASCII, empty, too long");
    PresetInfo e;
    memset(&e, 0, sizeof(e));
    e.id = 500;
    e.engine = core::unit::Prism;
    e.role = (uint8_t)Role::Lead;
    e.voices = 3;
    strcpy(e.name, "Entry");
    strcpy(e.file, "0500 Entry.PRS");
    e.place[0] = 9;
    e.place[1] = 255;
    uint8_t buf[kPresetIndexEntry];
    encodePresetIndexEntry(e, buf);
    PresetInfo g;
    ok(decodePresetIndexEntry(buf, g) && g.id == 500 && g.engine == core::unit::Prism &&
           g.role == (uint8_t)Role::Lead && strcmp(g.name, "Entry") == 0 && strcmp(g.file, "0500 Entry.PRS") == 0 &&
           g.place[0] == 9 && g.place[1] == 255,
       "an index entry reads back");
    buf[2] = (uint8_t)Role::Arp;
    ok(!decodePresetIndexEntry(buf, g), "an entry with a role no sound has is refused");
    encodePresetIndexEntry(e, buf);
    buf[60] = 0;
    ok(!decodePresetIndexEntry(buf, g), "an entry with no engine is refused");
    encodePresetIndexEntry(e, buf);
    buf[28] = '/';
    ok(!decodePresetIndexEntry(buf, g), "an entry whose file name has a separator is refused");
    uint8_t h[kPresetIndexHeader];
    uint16_t past[kPresetRuns] = {1007, 20003, 26001};
    encodePresetIndexHeader(131, 0xDEADBEEF, past, h);
    int c = 0;
    uint32_t fp = 0;
    ok(decodePresetIndexHeader(h, c, fp, past) && c == 131 && fp == 0xDEADBEEF && past[0] == 1007 && past[1] == 20003 &&
           past[2] == 26001,
       "the index header reads back");
    encodePresetIndexHeader(kPresetCap + 1, 1, past, h);
    ok(!decodePresetIndexHeader(h, c, fp, past), "a count above the limit is refused");
    h[0] = 'Q';
    ok(!decodePresetIndexHeader(h, c, fp, past), "wrong index magic");
}

static std::string fname(int id, const char* n) {
    char b[64];
    snprintf(b, sizeof b, "%04d %s.PRS", id, n);
    return b;
}

static void testLibrary() {
    MemStore st;
    // files named so that the name order is not the id order
    st.put(makeRec(30, "Thirty"), "a_thirty.PRS");
    st.put(makeRec(10, "Ten"), "b_ten.PRS");
    st.put(makeRec(1000, "User One", 5, 1), "c_user.PRS");
    st.put(makeRec(20, "Twenty"), "d_twenty.PRS");
    st.files["readme.txt"].data = {1, 2, 3};

    freshLibrary();
    PresetOpen r = presetsOpen(st);
    ok(r.rebuilt && r.wrote && r.count == 4 && r.ignored == 0, "the first open reads the files and writes the index");
    ok(st.fileReads == 4 && st.indexWrites == 1,
       "each file is read once to build the index: " + std::to_string(st.fileReads));
    ok(presetCount() == gBuiltins + 4 && cardIds() == std::vector<int>({10, 20, 30, 1000}) && presetIdAt(0) == 10 &&
           presetIdAt(2) == 30 && presetIdAt(3) == kPresetBuiltinFirst && presetIdAt(presetCount() - 1) == 1000 &&
           presetIdAt(presetCount()) == -1,
       "the list is the factory's, the engines' own, then the player's, each in id order");
    ok(presetExists(1000) && !presetExists(2) && !presetExists(3) && !presetExists(9) && !presetExists(500) &&
           !presetExists(-1) && !presetExists(11),
       "which numbers exist");
    ok(strcmp(presetName(1000), "User One") == 0 && presetRole(1000) == role(5) &&
           presetEngine(1000) == core::unit::Prism && presetVoices(1000) == 1 && strcmp(presetName(500), "") == 0 &&
           presetRole(500) == 0 && presetEngine(500) == core::kNoUnit && presetVoices(500) == 0,
       "the name, engine, role and voices come from the index; an unknown number has none");

    st.fileReads = 0;
    freshLibrary();
    r = presetsOpen(st);
    ok(!r.rebuilt && r.count == 4 && st.fileReads == 0 && st.indexWrites == 1,
       "the next open uses the index and reads no preset file");
    ok(presetCount() == gBuiltins + 4 && presetIdAt(presetCount() - 1) == 1000 && strcmp(presetName(20), "Twenty") == 0,
       "the same list");

    int16_t pg[cap::kSoundParams], keep[cap::kSoundParams], col[cap::kColourParams];
    for (int i = 0; i < cap::kSoundParams; ++i) pg[i] = 7777;
    for (int16_t& c : col) c = 0;
    memcpy(keep, pg, sizeof(pg));
    FxSettings fx;
    defaultFx(fx);
    const FxSettings fx0 = fx;
    ok(!presetReady(20) && !applyPresetSound(core::unit::Prism, pg, col, 20) && memcmp(pg, keep, sizeof(pg)) == 0 &&
           !applyPresetFx(fx, 0, 20) && memcmp(&fx, &fx0, sizeof(fx)) == 0,
       "a preset whose file has not been read changes nothing when applied");
    ok(presetLoad(20) && st.fileReads == 1 && presetReady(20), "presetLoad reads that one file");
    ok(presetLoad(20) && st.fileReads == 1, "and not again");
    ok(applyPresetSound(core::unit::Prism, pg, col, 20) && memcmp(pg, makeRec(20, "x").v, sizeof(pg)) == 0 &&
           applyPresetFx(fx, 1, 20) && fx.send[1][0] == 40 && fx.send[1][1] == 20 && fx.amp[1][0] == 2,
       "then it applies: its values, sends and amp");
    ok(presetReady(kPresetBuiltinFirst) && presetLoad(kPresetBuiltinFirst) && st.fileReads == 1,
       "a built-in preset is always ready, with no file");
    ok(!presetLoad(500) && !presetLoad(-1) && !presetLoad(11), "a number not on the list cannot be loaded");

    {
        MemStore s2;
        for (int i = 0; i < 20; ++i) s2.put(makeRec(2000 + i, "Many"), fname(2000 + i, "Many"));
        freshLibrary();
        presetsOpen(s2);
        s2.fileReads = 0;
        for (int i = 0; i < 16; ++i) presetLoad(2000 + i);
        ok(s2.fileReads == 16 && presetReady(2000) && presetReady(2015), "sixteen presets fit the cache");
        presetLoad(2000);   // the first becomes the most recent
        presetLoad(2016);
        ok(presetReady(2000) && !presetReady(2001) && presetReady(2016) && s2.fileReads == 17,
           "a seventeenth replaces the least recently used, not the one just touched");
        const int before = s2.fileReads;
        ok(presetLoad(2001) && s2.fileReads == before + 1, "and the replaced one reads again when asked");
        bool all = true;
        for (int i = 0; i < 20; ++i) all = all && presetLoad(2000 + i) && presetReady(2000 + i);
        ok(all, "every one of twenty presets can be loaded in turn");
    }

    auto reopen = [&](MemStore& s) {
        freshLibrary();
        return presetsOpen(s);
    };
    st.put(makeRec(40, "Forty"), "e_forty.PRS");
    r = reopen(st);
    ok(r.rebuilt && r.count == 5 && presetExists(40) && presetIdAt(3) == 40, "a file added: found at the next open");
    r = reopen(st);
    ok(!r.rebuilt && r.count == 5, "and the index was rewritten");
    st.put(makeRec(40, "Forty Two"), "e_forty.PRS");
    st.files["e_forty.PRS"].stamp += 1;
    r = reopen(st);
    ok(r.rebuilt && strcmp(presetName(40), "Forty Two") == 0, "a file replaced (its date changed): read again");
    st.files["e_forty.PRS"].stamp += 7;
    r = reopen(st);
    ok(r.rebuilt && r.count == 5, "a changed date alone is enough");
    st.files.erase("e_forty.PRS");
    r = reopen(st);
    ok(r.rebuilt && r.count == 4 && !presetExists(40), "a file removed: gone at the next open");
    {
        auto node = st.files.extract("d_twenty.PRS");
        node.key() = "z_twenty.PRS";
        st.files.insert(std::move(node));
        r = reopen(st);
        ok(r.rebuilt && r.count == 4 && presetExists(20), "a file renamed: read again");
    }

    for (int what = 0; what < 5; ++what) {
        reopen(st);
        const char* why = "";
        if (what == 0) {
            st.index[st.index.size() / 2] ^= 0x01;
            why = "a flipped byte";
        }
        if (what == 1) {
            st.index.resize(st.index.size() - 10);
            why = "a short file";
        }
        if (what == 2) {
            st.index.push_back(0);
            why = "a long file";
        }
        if (what == 3) {
            st.hasIndex = false;
            why = "no file";
        }
        if (what == 4) {
            st.index.assign(st.index.size(), 0xFF);
            why = "garbage";
        }
        r = reopen(st);
        ok(r.rebuilt && r.count == 4 && presetExists(1000) && strcmp(presetName(30), "Thirty") == 0,
           std::string("an index with ") + why + " is built again");
    }
    {
        reopen(st);
        // swap two entries and fix the checksum
        std::vector<uint8_t> ix = st.index;
        uint8_t tmp[kPresetIndexEntry];
        memcpy(tmp, &ix[kPresetIndexHeader], kPresetIndexEntry);
        memcpy(&ix[kPresetIndexHeader], &ix[kPresetIndexHeader + kPresetIndexEntry], kPresetIndexEntry);
        memcpy(&ix[kPresetIndexHeader + kPresetIndexEntry], tmp, kPresetIndexEntry);
        core::wr32(&ix[ix.size() - 4], core::crc32(ix.data(), ix.size() - 4));
        st.index = ix;
        r = reopen(st);
        ok(r.rebuilt && presetIdAt(0) == 10 && presetIdAt(1) == 20,
           "an index whose ids are out of order is built again");
    }

    {
        MemStore s3;
        s3.put(makeRec(50, "Fifty"), fname(50, "Fifty"));
        s3.failWrite = true;
        r = reopen(s3);
        ok(r.rebuilt && !r.wrote && r.count == 1 && presetExists(50),
           "a card that cannot be written still gives its presets");
        r = reopen(s3);
        ok(r.rebuilt && r.count == 1, "and reads them again next time");
    }

    {
        MemStore s4;
        s4.put(makeRec(60, "Good"), fname(60, "Good"));
        s4.put(makeRec(61, "Dup B"), "0061 b.PRS");
        s4.put(makeRec(61, "Dup A"), "0061 a.PRS");
        std::vector<uint8_t> crc = bytesOf(makeRec(62, "Bad Crc"));
        crc[50] ^= 1;
        s4.files["0062 crc.PRS"].data = crc;
        s4.files["0063 short.PRS"].data = std::vector<uint8_t>(100, 0);
        s4.put(makeRec(64, "Bad File Name"), "0064|x.PRS");
        std::vector<uint8_t> low = bytesOf(makeRec(65, "Low"));
        low[6] = 2;
        low[7] = 0;
        refix(low);
        s4.files["0065 factory id.PRS"].data = low;
        s4.files["notes.txt"].data = std::vector<uint8_t>(500, 'x');
        s4.files["INDEX.OLD"].data = std::vector<uint8_t>(500, 'x');
        r = reopen(s4);
        ok(r.count == 2 && r.ignored == 5 && presetExists(60) && presetExists(61) && !presetExists(62) &&
               !presetExists(64) && !presetExists(3 + 1000),
           "bad files are left out and counted: " + std::to_string(r.count) + "/" + std::to_string(r.ignored));
        ok(strcmp(presetName(61), "Dup A") == 0, "of two files with one id, the one with the smaller name keeps it");
        ok(!presetExists(2), "a file claiming a number below the library is not listed");
        s4.fileReads = 0;
        r = reopen(s4);
        ok(!r.rebuilt && r.count == 2 && s4.fileReads == 0, "the bad files do not cause a rebuild at every start");
    }

    {
        MemStore s5;
        for (int i = 0; i < 8; ++i) s5.put(makeRec(70 + i, "Cap"), fname(70 + i, "Cap"));
        freshLibrary(3);
        r = presetsOpen(s5);
        ok(r.count == 3 && r.ignored == 5 && presetCount() == gBuiltins + 3,
           "the list holds what it has room for, the rest is counted: " + std::to_string(r.count) + "/" +
               std::to_string(r.ignored));
        freshLibrary(3);
        r = presetsOpen(s5);
        ok(!r.rebuilt && r.count == 3, "and the index is good for that list");
        freshLibrary(2);
        r = presetsOpen(s5);
        ok(r.rebuilt && r.count == 2, "a smaller list than the index holds rebuilds it");
    }

    {
        MemStore s6;
        s6.folder = false;
        freshLibrary();
        r = presetsOpen(s6);
        ok(r.count == 0 && !r.rebuilt && presetCount() == gBuiltins && !presetExists(2) &&
               presetExists(kPresetBuiltinFirst) && !presetExists(5) && !presetLoad(10),
           "no folder: the built-in presets");
        presetsForget();
        ok(presetCount() == gBuiltins, "forgotten");
    }

    {
        MemStore s7;
        s7.put(makeRec(90, "Reader"), fname(90, "Reader"));
        s7.put(makeRec(91, "Mover"), fname(91, "Mover"));
        freshLibrary();
        presetsOpen(s7);
        freshLibrary();
        presetsOpen(s7);   // from the index; the cache is empty
        s7.failRead = true;
        int16_t p2[cap::kSoundParams] = {}, c2[cap::kColourParams] = {};
        ok(!presetLoad(90) && !presetReady(90) && !applyPresetSound(core::unit::Prism, p2, c2, 90),
           "a file that cannot be read: not loaded, nothing applied");
        s7.failRead = false;
        // another preset's content, the same size and date: the index is stale
        s7.files[fname(91, "Mover")].data = bytesOf(makeRec(92, "Other"));
        ok(!presetLoad(91) && !presetReady(91) && !presetReady(92), "a file whose id is not the index's is refused");
        ok(presetLoad(90), "and the others still load");
    }
}

static void testReadErrors() {
    MemStore st;
    for (int i = 0; i < 5; ++i) st.put(makeRec(100 + i, "Item"), fname(100 + i, "Item"));
    freshLibrary();
    st.failRead = true;
    PresetOpen r = presetsOpen(st);
    ok(r.rebuilt && r.count == 0 && r.readErrors == 5 && !r.wrote && !st.hasIndex,
       "a card that gives no file: no index is written (" + std::to_string(r.readErrors) + " errors)");
    st.failRead = false;
    freshLibrary();
    r = presetsOpen(st);
    ok(r.rebuilt && r.count == 5 && r.readErrors == 0 && r.wrote, "the next start reads them all and writes the index");
    st.index.clear();
    st.hasIndex = false;
    struct Flaky : PresetStorage {
        MemStore& m;
        int failOn;
        Flaky(MemStore& s, int f) : m(s), failOn(f) {}
        int n = 0;
        bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* c) override { return m.list(fn, c); }
        bool readFile(const char* name, uint8_t* b, size_t cap, size_t& k) override {
            return ++n == failOn ? (k = 0, false) : m.readFile(name, b, cap, k);
        }
        bool indexSize(size_t& k) override { return m.indexSize(k); }
        bool readIndex(size_t o, uint8_t* b, size_t l) override { return m.readIndex(o, b, l); }
        bool writeIndex(size_t o, const uint8_t* b, size_t l) override { return m.writeIndex(o, b, l); }
        bool writeFile(const char* a, const uint8_t* b, size_t l) override { return m.writeFile(a, b, l); }
        bool fileExists(const char* a) override { return m.fileExists(a); }
    } flaky(st, 3);
    freshLibrary();
    r = presetsOpen(flaky);
    ok(r.count == 4 && r.readErrors == 1 && !r.wrote && !st.hasIndex,
       "one file the card failed on: the others are listed, no index written");
    flaky.failOn = 0;
    freshLibrary();
    r = presetsOpen(flaky);
    ok(r.count == 5 && r.wrote, "and the next start has all five");
}

static void testCapacity() {
    std::vector<int> ids = {500, 20, 300, 40, 100, 60, 90, 11};
    for (int round = 0; round < 3; ++round) {
        MemStore st;
        for (size_t i = 0; i < ids.size(); ++i) {
            const size_t k = round == 0 ? i : round == 1 ? ids.size() - 1 - i : (i * 3) % ids.size();
            st.put(makeRec(ids[k], "Cap"),
                   "f" + std::to_string(round == 2 ? (int)i : (int)k) + " " + std::to_string(ids[k]) + ".PRS");
        }
        freshLibrary(4);
        PresetOpen r = presetsOpen(st);
        ok(r.count == 4 && presetIdAt(0) == 11 && presetIdAt(1) == 20 && presetIdAt(2) == 40 && presetIdAt(3) == 60 &&
               r.ignored == 4,
           "four places, eight files (order " + std::to_string(round) + "): the four smallest ids stay, " +
               std::to_string(r.ignored) + " counted");
    }
}

// hidden, system, macOS's ._ copies
static void testJunk() {
    MemStore st;
    st.put(makeRec(10, "Good"), fname(10, "Good"));
    freshLibrary();
    PresetOpen r = presetsOpen(st);
    const int fpFiles = r.count;
    st.put(makeRec(11, "Junk"), "._0011 Junk.PRS");
    st.files["._0011 Junk.PRS"].data.assign(4096, 0);
    st.put(makeRec(12, "Dot"), ".hidden.PRS");
    freshLibrary();
    r = presetsOpen(st);
    ok(!r.rebuilt && r.count == fpFiles && r.ignored == 0,
       "a dot file is neither listed nor does it change the folder");
}

// an index gone stale: a file replaced with the same name, size and date
static void testStale() {
    MemStore st;
    st.put(makeRec(30, "Old Name", 2, 3), fname(30, "x"));
    freshLibrary();
    presetsOpen(st);
    PresetRecord changed = makeRec(30, "New Name", 6, 1);
    changed.place[0] = 50;
    changed.v[pr::BANK] = 12;   // WAVETABLE on card bank 12
    st.files[fname(30, "x")].data = bytesOf(changed);   // same size, same date
    freshLibrary();
    presetsOpen(st);
    ok(strcmp(presetName(30), "Old Name") == 0 && presetRole(30) == role(2) && presetVoices(30) == 3,
       "the list still shows the old description");
    ok(presetLoad(30) && strcmp(presetName(30), "New Name") == 0 && presetRole(30) == role(6) &&
           presetVoices(30) == 1 && presetBright(30) == 50,
       "loading takes the file's name, role, voices and place");
}

static void testSave() {
    MemStore st;
    st.put(makeRec(10, "Lib A"), fname(10, "Lib A"));
    st.put(makeRec(11, "Lib B"), fname(11, "Lib B"));
    freshLibrary();
    presetsOpen(st);
    const int n0 = presetCount();
    ok(presetNextId() == 1000, "the first new id is 1000");
    PresetRecord rec = makeRec(0, "First Save", 4, 3);
    rec.place[0] = 120;
    rec.place[1] = 60;
    rec.v[pr::BANK] = 33;   // card bank 33, in its BANK value
    int id = -1;
    ok(presetSave(rec, -1, id) == PresetSave::Ok && id == 1000 && presetCount() == n0 + 1 &&
           presetIdAt(presetCount() - 1) == 1000,
       "a new preset gets 1000 and goes last");
    ok(st.files.count("1000 First Save.PRS") == 1, "its file is '<id> <name>.PRS'");
    ok(strcmp(presetName(1000), "First Save") == 0 && presetRole(1000) == role(4) && presetVoices(1000) == 3,
       "the list has its name, role and voices");
    ok(st.files["1000 First Save.PRS"].data.size() == (size_t)kPresetSize &&
           st.files["1000 First Save.PRS"].data[4] == 2,
       "it is written as version 2");
    ok(presetNextId() == 1001, "the next one is 1001");
    st.fileReads = 0;
    freshLibrary();
    PresetOpen r = presetsOpen(st);
    ok(!r.rebuilt && r.count == 3 && st.fileReads == 0 && presetExists(1000), "the index already lists it");
    ok(presetBright(1000) == 120 && presetLength(1000) == 60 && presetBright(555) == 0 && presetLength(-1) == 0,
       "with its place on the shelf; a number that is not there has none");
    int16_t pg[cap::kSoundParams] = {}, col[cap::kColourParams] = {};
    ok(presetLoad(1000) && applyPresetSound(core::unit::Prism, pg, col, 1000) && pg[pr::BANK] == 33,
       "it loads, with its BANK");
    FxSettings fx;
    defaultFx(fx);
    ok(applyPresetFx(fx, 0, 1000) && fx.send[0][0] == 40 && fx.send[0][1] == 20 && fx.amp[0][0] == 2,
       "and its effects");
    {
        PresetRecord mv = makeRec(0, "Moving", 4, 3);
        mv.movers[0] = {moverWave(audio::Wave::Sine), 2, 1, 0, 480, -550, 100, 250, 300};
        mv.movers[2] = moverOn(MSRC_VEL, MTGT_FILTER, -700);
        int at = -1;
        ok(presetSave(mv, -1, at) == PresetSave::Ok && st.files["1001 Moving.PRS"].data.size() == (size_t)kPresetMoving,
           "a sound with movers is saved with them");
        freshLibrary();
        ok(!presetsOpen(st).rebuilt, "(the index lists it)");
        Mover on[cap::kMovers] = {{moverWave(audio::Wave::Saw), 1, 0, 0, 200, 96, 0, 0, 0},
                                  moverOn(moverWorld(0, 1), 0, 300),
                                  {},
                                  moverOn(MSRC_VALUE, 1, 5)};
        ok(presetLoad(at) && presetLoad(1000), "both load");
        applyPresetMovers(on, at);
        ok(!memcmp(&on[0], &mv.movers[0], sizeof on[0]) && on[1].source == moverWorld(0, 1) &&
               !memcmp(&on[2], &mv.movers[2], sizeof on[2]) && on[3].source == MSRC_OFF,
           "loading brings its own, takes the last sound's away and leaves the song's World where it was");
        ok(presetLoad(at) && applyPresetSound(core::unit::Prism, pg, col, at) &&
               soundIsPreset(core::unit::Prism, pg, col, on, at),
           "and the lane plays the preset as it is");
        on[0].depth = 100;
        ok(!soundIsPreset(core::unit::Prism, pg, col, on, at), "a mover turned is a change");
        on[0].source = MSRC_OFF;
        ok(!soundIsPreset(core::unit::Prism, pg, col, on, at), "and so is one switched off");
        applyPresetMovers(on, 1000);
        ok(on[0].source == MSRC_OFF && on[1].source == moverWorld(0, 1) && on[2].source == MSRC_OFF,
           "a sound with none takes them away");
        Mover full[cap::kMovers];
        for (Mover& m : full) m = moverOn(moverWorld(1, 0), 0, 100);
        full[3] = {};
        applyPresetMovers(full, at);
        ok(full[2].source == moverWorld(1, 0) && !memcmp(&full[3], &mv.movers[0], sizeof full[3]),
           "with one slot free the first of them comes");
        // a shorter file
        PresetRecord still = makeRec(0, "Moving", 4, 3);
        ok(presetSave(still, at, at) == PresetSave::Ok &&
               st.files["1001 Moving.PRS"].data.size() == (size_t)kPresetSize,
           "one that stopped moving is saved short");
        freshLibrary();
        ok(!presetsOpen(st).rebuilt && presetLoad(at), "the index follows it");
        std::vector<uint8_t> f(kPresetMoving);
        PresetRecord back;
        mv.id = 1001;
        ok(presetFileOf(mv, f.data()) == f.size() && parseBytes(f, &back) == PresetParse::Ok &&
               !memcmp(back.movers, mv.movers, sizeof back.movers),
           "round trip");
        f[260] ^= 1;
        ok(parseBytes(f) == PresetParse::Crc, "a damaged one is refused");
        f[260] ^= 1;
        f[kPresetOffMovers] = 200;
        refix(f);
        ok(parseBytes(f, &back) == PresetParse::Ok && !back.moves(), "a count that can't be is no movers");
        st.files.erase("1001 Moving.PRS");
        freshLibrary();
        presetsOpen(st);
    }
    PresetRecord odd = makeRec(0, "A/B:C*D?E", 1, 1);
    ok(presetSave(odd, -1, id) == PresetSave::Ok && id == 1001 && st.files.count("1001 A_B_C_D_E.PRS") == 1,
       "odd characters become '_' in the file name only");
    ok(strcmp(presetName(1001), "A/B:C*D?E") == 0, "(the name itself is kept as typed)");
    PresetRecord again = makeRec(0, "Renamed", 5, 2);
    int id2 = -1;
    ok(presetSave(again, 1000, id2) == PresetSave::Ok && id2 == 1000 && presetCount() == n0 + 2,
       "replacing keeps the id and the count");
    ok(st.files.count("1000 First Save.PRS") == 1 && st.files.count("1000 Renamed.PRS") == 0,
       "the file keeps its name (no second file)");
    ok(strcmp(presetName(1000), "Renamed") == 0 && presetRole(1000) == role(5), "the list follows");
    ok(presetLoad(1000) && presetReady(1000), "it loads again");
    applyPresetSound(core::unit::Prism, pg, col, 1000);
    ok(pg[pr::BANK] != 33, "from the new file, not from a cache");
    // the library is the release's, and an update replaces its folder
    PresetRecord lib = makeRec(0, "Lib A Edit", 3, 2);
    ok(presetSave(lib, 10, id) == PresetSave::Missing && strcmp(presetName(10), "Lib A Edit") != 0,
       "a library preset cannot be replaced");
    PresetRecord fac = makeRec(0, "Nope");
    ok(presetSave(fac, 2, id) == PresetSave::Missing && presetSave(fac, 0, id) == PresetSave::Missing &&
           presetSave(fac, 555, id) == PresetSave::Missing &&
           presetSave(fac, kPresetBuiltinFirst, id) == PresetSave::Missing,
       "a built-in preset or an unknown id cannot be replaced");
    ok(strcmp(presetName(kPresetBuiltinFirst), "KICK") == 0, "the built-in preset is as it was");
    PresetRecord bad = makeRec(0, "Bad");
    bad.role = (uint8_t)Role::Arp;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "a role no sound has (ARP) is refused");
    bad = makeRec(0, "Bad");
    bad.engine = core::unit::Live + 100;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "an engine this build lacks is refused");
    bad = makeRec(0, "Bad");
    bad.name[0] = 0;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "an empty name is refused");
    bad = makeRec(0, "Bad");
    bad.voices = 9;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "9 voices is refused");
    const int before = presetCount();
    st.failFileWrite = true;
    PresetRecord w = makeRec(0, "Unwritten");
    ok(presetSave(w, -1, id) == PresetSave::WriteFailed && presetCount() == before && presetNextId() == 1002,
       "a failed write changes nothing");
    st.failFileWrite = false;
    st.files["1002 Taken.PRS"].data = bytesOf(makeRec(7777, "Other"));
    PresetRecord tk = makeRec(0, "Taken");
    ok(presetSave(tk, -1, id) == PresetSave::Exists && presetCount() == before,
       "an existing file of that name is not overwritten");
    st.files.erase("1002 Taken.PRS");
    freshLibrary(3);
    presetsOpen(st);
    ok(presetCount() == gBuiltins + 3 && presetNextId() == -1, "no room: no id");
    PresetRecord full = makeRec(0, "Full");
    ok(presetSave(full, -1, id) == PresetSave::Full, "a new preset is refused");
    presetsForget();
    ok(presetSave(full, -1, id) == PresetSave::NoCard && presetNextId() == -1, "no card");
    freshLibrary();
    MemStore st2;
    st2.put(makeRec(19998, "High"), fname(19998, "High"));
    presetsOpen(st2);
    PresetRecord h = makeRec(0, "H1");
    ok(presetSave(h, -1, id) == PresetSave::Ok && id == 19999, "id 19999 is the last");
    PresetRecord h2 = makeRec(0, "H2");
    ok(presetSave(h2, -1, id) == PresetSave::Ok && id == 1000, "at the top, the first free id from 1000 is used");
    ok(st2.files.count("19999 H1.PRS") == 1, "five-digit ids keep all their digits in the file name");
    {
        MemStore st3;
        st3.put(makeRec(32000, "Top"), fname(32000, "Top"));
        freshLibrary();
        presetsOpen(st3);
        PresetRecord x = makeRec(0, "Below");
        ok(presetNextId() == 1000 && presetSave(x, -1, id) == PresetSave::Ok && id == 1000,
           "one preset at id 32000 does not make the list full");
        PresetRecord a1 = makeRec(12345, "Same"), a2 = makeRec(2345, "Same");
        st3.put(a1, "12345 Same.PRS");
        st3.put(a2, "2345 Same.PRS");
        freshLibrary();
        presetsOpen(st3);
        PresetRecord rep = makeRec(0, "Same", 2, 1);
        ok(presetSave(rep, 12345, id) == PresetSave::Ok && presetLoad(2345) && presetLoad(12345),
           "replacing id 12345 leaves id 2345 alone");
    }
    {
        MemStore st4;
        for (int i = 0; i < 10; ++i) st4.put(makeRec(200 + i, "Many"), fname(200 + i, "Many"));
        freshLibrary(4);
        presetsOpen(st4);
        freshLibrary(12);
        const PresetOpen r4 = presetsOpen(st4);
        ok(r4.rebuilt && r4.count == 10,
           "a larger list than the index was made for reads the files again: " + std::to_string(r4.count));
    }
}

// A number never changes meaning: a line of kSays may be added, never changed.
static void testOwners() {
    struct {
        int from, to;
        PresetOwner who;
    } const kSays[] = {{-2, 9, PresetOwner::None},           {10, 899, PresetOwner::Factory},
                       {900, 999, PresetOwner::BuiltIn},     {1000, 32000, PresetOwner::Player},
                       {32001, 32767, PresetOwner::Factory}, {32768, 65535, PresetOwner::None}};
    int wrong = 0, slots = 0;
    std::vector<bool> seen(kPresetFactorySlots, false);
    for (const auto& s : kSays)
        for (int id = s.from; id <= s.to; ++id) {
            wrong += presetOwner(id) != s.who;
            const int slot = presetFactorySlot(id);
            if (s.who != PresetOwner::Factory) {
                wrong += slot != 0;
                continue;
            }
            if (slot <= 0 || slot >= kPresetFactorySlots || seen[slot]) {
                ++wrong;
                continue;
            }
            seen[slot] = true;
            ++slots;
        }
    ok(wrong == 0 && slots == 890 + 767,
       "each number is whose it always was, and a factory one has a place of its own: " + std::to_string(wrong) +
           " wrong");

    MemStore st;
    for (const int id : {32767, 1000, 32001, 10, 19000, 899})
        st.put(makeRec(id, ("P" + std::to_string(id)).c_str()), fname(id, "P"));
    freshLibrary();
    presetsOpen(st);
    const std::vector<int> want = {10, 899, 32001, 32767, 1000, 19000};
    ok(cardIds() == want && presetIdAt(4) == kPresetBuiltinFirst && presetIdAt(presetCount() - 1) == 19000,
       "the factory's two ranges stand together, the player's are last");
    bool all = true;
    for (const int id : want)
        all = all && presetExists(id) && presetLoad(id) && "P" + std::to_string(id) == presetName(id);
    ok(all, "each is found by its number and loads");
    ok(presetNextId() == 19001, "the player's next number goes on from the player's own largest");
    int id = -1;
    PresetRecord r = makeRec(0, "Mine");
    ok(presetSave(r, 32001, id) == PresetSave::Missing, "a factory sound of the second range cannot be replaced");
    ok(presetSave(r, -1, id) == PresetSave::Ok && id == 19001, "a save takes it");
    freshLibrary();
    ok(!presetsOpen(st).rebuilt && cardIds() == std::vector<int>({10, 899, 32001, 32767, 1000, 19000, 19001}),
       "the index keeps that order");
    // index version 4: a build before the second range writes one over the same files
    st.index[4] = 4;
    core::wr32(&st.index[st.index.size() - 4], core::crc32(st.index.data(), st.index.size() - 4));
    freshLibrary();
    ok(presetsOpen(st).rebuilt && presetExists(32001), "an older build's index is read again from the files");
    MemStore only;
    only.put(makeRec(32001, "New"), fname(32001, "New"));
    freshLibrary();
    presetsOpen(only);
    ok(presetNextId() == 1000, "the first save is 1000, whatever the factory has");
    only.put(makeRec(19999, "Top"), fname(19999, "Top"));
    only.put(makeRec(1000, "First"), fname(1000, "First"));
    freshLibrary();
    presetsOpen(only);
    ok(presetNextId() == 1001, "at the player's top, the first free number of the player's");
    ok(presetNextId(core::unit::Sampler) == kPresetFirstSample, "a sampler sound has numbers of its own");
    freshLibrary(2);
    presetsOpen(only);
    ok(cardIds() == std::vector<int>({32001, 1000}), "a full list keeps the factory's");
}

static void testEngines() {
    presetsForget();
    struct Row {
        const char* name;
        UnitId engine;
        Role role;
    };
    const Row rows[] = {
        {"KICK", core::unit::Drum, Role::Kick},       {"SNARE", core::unit::Drum, Role::Snare},
        {"CLAP", core::unit::Drum, Role::Snare},      {"TOM", core::unit::Drum, Role::Tom},
        {"CLOSED HAT", core::unit::Metal, Role::Hat}, {"OPEN HAT", core::unit::Metal, Role::Hat},
        {"CYMBAL", core::unit::Metal, Role::Ride},    {"COWBELL", core::unit::Metal, Role::Perc},
        {"BELL", core::unit::Metal, Role::Perc},      {"BELL", core::unit::Fm, Role::Lead},
        {"BASS", core::unit::Fm, Role::Bass},         {"PLUCK", core::unit::Fm, Role::Lead},
        {"CHORD", core::unit::Fm, Role::Chord},       {"TOM", core::unit::Modal, Role::Tom},
        {"CONGA", core::unit::Modal, Role::Perc},     {"WOOD", core::unit::Modal, Role::Perc},
        {"MARIMBA", core::unit::Modal, Role::Lead},   {"BELL", core::unit::Modal, Role::Lead},
        {"PLUCK", core::unit::String, Role::Lead},    {"BASS", core::unit::String, Role::Bass},
        {"PIPE", core::unit::String, Role::Lead},     {"MUTE", core::unit::String, Role::Lead},
        {"FROST", core::unit::Grain, Role::Pad},      {"HAZE", core::unit::Grain, Role::Pad},
        {"STUTTER", core::unit::Grain, Role::Perc},   {"GRAVEL", core::unit::Grain, Role::Perc},
        {"CELLO", core::unit::Bow, Role::Lead},       {"GROWL", core::unit::Bow, Role::Bass},
        {"REED", core::unit::Bow, Role::Lead},        {"FLUTE", core::unit::Bow, Role::Lead},
        {"CHOPPED", core::unit::Live, Role::Perc},    {"OPEN", core::unit::Live, Role::Perc},
        {"PLUCKED", core::unit::Live, Role::Perc},    {"BACKWARDS", core::unit::Live, Role::Perc},
        {"LAST BAR", core::unit::Live, Role::Perc},   {"CELLAR", core::unit::Live, Role::Perc},
        {"BIRDCAGE", core::unit::Live, Role::Perc},   {"SWELL", core::unit::Live, Role::Perc},
    };
    const int n = (int)(sizeof rows / sizeof rows[0]);
    ok(gBuiltins == n, "the built-in presets: the engines' own: " + std::to_string(gBuiltins));
    bool same = true;
    std::string first;
    for (int i = 0; i < n; ++i) {
        const int id = kPresetBuiltinFirst + i;
        const bool r = presetExists(id) && strcmp(presetName(id), rows[i].name) == 0 &&
            presetEngine(id) == rows[i].engine && presetRole(id) == (int)rows[i].role && presetReady(id) &&
            presetLoad(id) && presetVoices(id) == 0 && presetBright(id) > 0 && presetLength(id) > 0;
        if (!r && first.empty()) first = std::to_string(id) + " " + presetName(id);
        same = same && r;
    }
    ok(same, "each engine preset keeps its id, name, engine and role (append only: a project stores the id) " + first);
    ok(!presetExists(kPresetBuiltinFirst + n) && presetIdAt(0) == kPresetBuiltinFirst &&
           presetIdAt(gBuiltins - 1) == kPresetBuiltinFirst + n - 1,
       "with no card, the list is the engines' own");
    ok(presetEngineCount() == 9 && presetEngineAt(0) == core::unit::Prism && presetEngineAt(1) == core::unit::Drum &&
           presetEngineAt(2) == core::unit::Metal && presetEngineAt(3) == core::unit::Fm &&
           presetEngineAt(4) == core::unit::Modal && presetEngineAt(5) == core::unit::String &&
           presetEngineAt(6) == core::unit::Grain && presetEngineAt(7) == core::unit::Bow &&
           presetEngineAt(8) == core::unit::Live && presetEngineAt(9) == core::kNoUnit,
       "the engines the list has presets for, PRISM first (its presets are the card's)");
    ok(strcmp(engineName(core::unit::Drum), "DRUM") == 0 && strcmp(engineName(core::unit::Prism), "PRISM") == 0 &&
           strcmp(engineName(999), "?") == 0,
       "engine names");
    int16_t params[cap::kSoundParams], colour[cap::kColourParams];
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = 7;
    int nc = 0;
    const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &nc);
    for (int i = 0; i < cap::kColourParams; ++i) colour[i] = 11;
    colour[engines::colour::LEVEL] = -55;
    colour[engines::colour::PAN] = 300;
    for (int i = engines::colour::kOfSound; i < nc; ++i) colour[i] = 40;
    ok(applyPresetSound(core::unit::Drum, params, colour, kPresetBuiltinFirst + 1), "SNARE goes on a DRUM sound");
    bool values = true;
    for (int i = 0; i < cap::kSoundParams; ++i)
        values = values && params[i] == (i < engines::drum::kDesc.nParams ? engines::drum::kPresets[1].v[i] : 0);
    bool col = colour[engines::colour::LEVEL] == -55 && colour[engines::colour::PAN] == 300;
    for (int i = 0; i < nc; ++i)
        col = col &&
            (i >= engines::colour::kOfSound ? colour[i] == 40
                                            : i == engines::colour::LEVEL || i == engines::colour::PAN ||
                     i == engines::colour::LOUD || colour[i] == cd[i].def);
    ok(colour[engines::colour::LOUD] > 0, "and how loud it runs into DRIVE");
    ok(values, "all its values, and 0 past DRUM's count");
    ok(col, "COLOUR at its defaults, the lane's LEVEL, PAN, LOW, MID, HIGH and COMP kept");
    int16_t before[cap::kSoundParams];
    memcpy(before, params, sizeof(params));
    ok(!applyPresetSound(core::unit::Metal, params, colour, kPresetBuiltinFirst + 1) &&
           !applyPresetSound(core::unit::Prism, params, colour, kPresetBuiltinFirst) &&
           !applyPresetSound(core::unit::Cathode, params, colour, kPresetBuiltinFirst) &&
           !applyPresetSound(core::unit::Drum, params, colour, 2) &&
           !applyPresetSound(core::unit::Drum, params, colour, 555) && memcmp(before, params, sizeof(params)) == 0,
       "a preset of another engine, or none, changes nothing");
    FxSettings fx;
    defaultFx(fx);
    fx.send[3][0] = 50;
    ok(applyPresetFx(fx, 3, kPresetBuiltinFirst) && fx.send[3][0] == 0 && fx.amp[3][0] == 0,
       "an engine preset's effects: no sends, the amp off");
    MemStore st;
    PresetRecord c = makeRec(40, "Pages");
    c.v[pr::CUTOFF] = 99;
    c.colour[engines::colour::DRIVE] = 444;
    st.put(c, fname(40, "Pages"));
    freshLibrary();
    presetsOpen(st);
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = 0;
    ok(!applyPresetSound(core::unit::Prism, params, colour, 40), "a card preset not read yet changes nothing");
    ok(presetLoad(40) && !applyPresetSound(core::unit::Cathode, params, colour, 40),
       "a PRISM preset does not go on a CATHODE id");
    ok(applyPresetSound(core::unit::Prism, params, colour, 40) && params[pr::CUTOFF] == 99 &&
           memcmp(params, c.v, sizeof(params)) == 0 && colour[engines::colour::DRIVE] == 444 &&
           colour[engines::colour::LEVEL] == -55,
       "a card preset: its values and its COLOUR (the lane's LEVEL kept)");
    {
        PresetRecord t = makeRec(720, "Trimmed");
        t.engine = core::unit::Drum;
        t.role = (uint8_t)Role::Kick;
        memset(t.v, 0, sizeof(t.v));
        memcpy(t.v, engines::drum::kPresets[0].v, sizeof(engines::drum::kPresets[0].v));
        t.colour[engines::colour::LEVEL] = -120;
        t.colour[engines::colour::PAN] = -700;
        t.mask = PM_LEVEL;
        std::vector<uint8_t> b(kPresetSize);
        encodePresetFile(t, b.data());
        PresetRecord back;
        ok(parseBytes(b, &back) == PresetParse::Ok && back.mask == PM_LEVEL,
           "PM_LEVEL reads back from a version 2 file");
        b[kPresetOffSends + kPresetSends] = 64;
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, "a mask bit past PM_MATCHED is refused");
        // the same bytes without PM_MATCHED are an older file
        namespace col = engines::colour;
        t.colour[col::DRIVE] = 500;
        t.colour[col::BITS] = 500;
        encodePresetFile(t, b.data());
        ok(parseBytes(b, &back) == PresetParse::Ok && back.mask == PM_LEVEL &&
               !memcmp(back.colour, t.colour, sizeof t.colour),
           "DRIVE and BITS read back as written");
        for (int only : {col::DRIVE, col::BITS}) {
            PresetRecord one = t;
            one.colour[col::DRIVE + col::BITS - only] = 0;
            encodePresetFile(one, b.data());
            b[kPresetOffSends + kPresetSends] = PM_LEVEL;
            refix(b);
            ok(parseBytes(b) == PresetParse::Field, "an older file that uses either is refused");
        }
        t.colour[col::DRIVE] = t.colour[col::BITS] = 0;
        st.put(t, fname(720, "Trimmed"));
        freshLibrary();
        presetsOpen(st);
        colour[engines::colour::LEVEL] = -55;
        colour[engines::colour::PAN] = 300;
        int16_t trim = 0;
        ok(presetLoad(720) && applyPresetSound(core::unit::Drum, params, colour, 720, &trim) && trim == -120 &&
               colour[engines::colour::LEVEL] == -55 && colour[engines::colour::PAN] == 300,
           "a preset with PM_LEVEL: its LEVEL is the sound's trim, the lane's LEVEL and PAN stay");
        ok(applyPresetSound(core::unit::Drum, params, colour, kPresetBuiltinFirst, &trim) && trim < 0 && trim != -120,
           "a built-in preset has its own trim");
        colour[engines::colour::LEVEL] = -55;
    }
    PresetRecord d = makeRec(0, "My Kick");
    d.engine = core::unit::Drum;
    d.role = (uint8_t)Role::Kick;
    memset(d.v, 0, sizeof(d.v));
    memcpy(d.v, engines::drum::kPresets[0].v, sizeof(engines::drum::kPresets[0].v));
    d.v[1] = 250;
    int id = -1;
    ok(presetSave(d, -1, id) == PresetSave::Ok && id == 1000 && presetEngine(1000) == core::unit::Drum &&
           presetRole(1000) == (int)Role::Kick,
       "a DRUM sound saves as a preset");
    freshLibrary();
    presetsOpen(st);
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = 0;
    ok(presetEngine(1000) == core::unit::Drum && presetLoad(1000) &&
           applyPresetSound(core::unit::Drum, params, colour, 1000) && params[1] == 250 && params[0] == d.v[0],
       "and loads back on a DRUM sound from the index and its file");
}

// A sampler lane's sound: every knob, MASTER and the sample's whole name; and a sound deleted and put back.
static PresetRecord sampled(const char* name, const char* sample) {
    PresetRecord r = makeRec(0, name);
    r.engine = core::unit::Sampler;
    r.voices = 8;
    memset(r.v, 0, sizeof r.v);
    for (int i = 0; i < kPresetSamplerKnobs; ++i) {
        const SamplerKnob& k = samplerKnob(i);
        r.v[i] = i == 0 ? 0 : i % 2 ? k.min : k.max;
    }
    for (int i = 0; i < kParamsPerPage; ++i) r.v[kPresetSamplerMaster + i] = pageDef(PG_GLOB).p[i].def;
    r.v[kPresetSamplerMaster] = 71;
    strcpy(r.sample, sample);
    return r;
}
static void testSampled() {
    bool byte = true;
    for (int i = 1; i < kPresetSamplerKnobs; ++i)
        byte = byte && samplerKnob(i).min >= -128 && samplerKnob(i).max <= 127;
    ok(byte, "each knob of a sampler fits its byte");
    const std::string longest(kPresetSampleMax, 'w');
    const PresetRecord a = sampled("Clap", longest.c_str());
    PresetRecord got;
    PresetRecord as = a;
    as.id = kPresetFirstSample;
    const std::vector<uint8_t> bytes = bytesOf(as);
    ok(parseBytes(bytes, &got) == PresetParse::Ok && !memcmp(got.v, a.v, sizeof a.v) && got.sample == longest &&
           got.voices == 8 && got.engine == core::unit::Sampler,
       "a sampler's sound reads back as it was written, with the longest name");
    int wild = 0;
    for (int i = 0; i < kPresetSamplerValues; ++i)
        for (const int v : {0, 0x7f, 0x80, 0xff}) {
            std::vector<uint8_t> b = bytes;
            b[(size_t)(kPresetOffValues + i)] = (uint8_t)v;
            refix(b);
            if (parseBytes(b, &got) != PresetParse::Ok) continue;
            for (int k = 0; k < kPresetSamplerKnobs; ++k)
                wild += got.v[k] < samplerKnob(k).min || got.v[k] > samplerKnob(k).max;
            wild += got.v[kPresetSamplerMaster] < 0 || got.v[kPresetSamplerMaster] > 127;
        }
    ok(!wild, "no byte takes a knob past its ends: " + std::to_string(wild));

    MemStore st;
    freshLibrary();
    presetsOpen(st);
    int id = -1, synth = -1;
    PresetRecord rec = sampled("Clap", "CLAP/one.wav"), plain = makeRec(0, "Bass");
    ok(presetSave(rec, -1, id) == PresetSave::Ok && id == kPresetFirstSample, "its number is of its own range");
    ok(presetSave(plain, -1, synth) == PresetSave::Ok && synth == kPresetFirstUser, "a synth's goes on in the other");
    ok(presetLoad(id) && presetEngine(id) == core::unit::Sampler && !strcmp(presetName(id), "Clap"), "it is listed");
    const auto files = st.files.size();
    st.failRemove = true;
    ok(presetDrop(id) == PresetDrop::Failed && presetExists(id) && st.files.size() == files,
       "a card that refuses keeps it");
    st.failRemove = false;
    ok(presetDrop(id) == PresetDrop::Gone && !presetExists(id) && presetExists(synth) && st.files.size() == files - 1,
       "deleted: its file and its row");
    ok(presetNextId(core::unit::Sampler) == kPresetFirstSample + 1,
       "its number is not given again: a song may name it");
    freshLibrary();
    ok(!presetsOpen(st).rebuilt && !presetExists(id) && presetExists(synth), "the index says so too");
    st.files["1500 New.PRS"] = st.files["1000 Bass.PRS"];   // from a computer: the index no longer fits
    freshLibrary();
    ok(presetsOpen(st).rebuilt && presetNextId(core::unit::Sampler) == kPresetFirstSample + 1,
       "nor after another start");
    ok(presetBack() == -1, "another start has nothing to put back");
    PresetRecord again = sampled("Clap", "CLAP/one.wav");
    ok(presetSave(again, -1, id) == PresetSave::Ok, "saved");
    const std::vector<uint8_t> second = st.files["20001 Clap.PRS"].data;
    ok(presetDrop(id) == PresetDrop::Gone, "and deleted");
    st.failFileWrite = true;
    ok(presetBack() == -1 && !presetExists(id), "a card that refuses puts nothing back");
    st.failFileWrite = false;
    ok(presetBack() == id && presetLoad(id) && st.files["20001 Clap.PRS"].data == second, "back, byte for byte");
    ok(presetBack() == -1, "once");
    ok(presetDrop(kPresetBuiltinFirst) == PresetDrop::Unread, "the built-in ones stay");
    freshLibrary();
    ok(!presetsOpen(st).rebuilt && presetExists(id), "the index has it again");
}

// LIVE's sounds count apart from a synth's, as a sampler's do: a release that skips their files would give a synth's
// new sound the number of one.
static void testLiveNumbers() {
    const auto live = [](int id, const char* name) {
        PresetRecord r = makeRec(id, name);
        r.engine = core::unit::Live;
        memset(r.v, 0, sizeof r.v);
        return r;
    };
    const auto save = [](PresetRecord r) {
        int id = -1;
        ok(presetSave(r, -1, id) == PresetSave::Ok, "saved");
        return id;
    };
    MemStore st;
    freshLibrary();
    presetsOpen(st);
    ok(save(sampled("Clap", "CLAP/one.wav")) == kPresetFirstSample && save(live(0, "Humm")) == kPresetFirstLive &&
           save(sampled("Tick", "CLAP/two.wav")) == kPresetFirstSample + 1 &&
           save(makeRec(0, "Bass")) == kPresetFirstUser && save(live(0, "Beat")) == kPresetFirstLive + 1,
       "three runs, whatever was kept between");
    ok(presetLoad(kPresetFirstLive) && presetEngine(kPresetFirstLive) == core::unit::Live &&
           !strcmp(presetName(kPresetFirstLive), "Humm"),
       "a LIVE sound loads under its number");

    // The releases before: each gives one past the largest number it lists. 1.0 skips the files of both engines, 1.1
    // and 1.2 a sampler's.
    for (const bool listsLive : {false, true}) {
        MemStore card = st;
        std::vector<int> had, listed;
        for (int k = 0; k < presetCount(); ++k) {
            const int id = presetIdAt(k);
            if (presetOwner(id) != PresetOwner::Player) continue;
            had.push_back(id);
            const UnitId e = presetEngine(id);
            if (e != core::unit::Sampler && (listsLive || e != core::unit::Live)) listed.push_back(id);
        }
        const int next = *std::max_element(listed.begin(), listed.end()) + 1;
        ok(!std::count(had.begin(), had.end(), next),
           "an older release gives no number twice: " + std::to_string(next));
        card.put(makeRec(next, "Older"), fname(next, "Older"));
        freshLibrary();
        presetsOpen(card);
        ok(presetExists(next) && cardIds().size() == had.size() + 1, "back here, all are listed");
        for (const UnitId e : {core::unit::Sampler, core::unit::Live, core::unit::Drum}) {
            const int id = presetNextId(e);
            ok(id > 0 && !presetExists(id), "and a new one gets a number of its own: " + std::to_string(id));
        }
        freshLibrary();
        presetsOpen(st);
    }

    // one kept by a build that numbered LIVE's among the synths'
    st.put(live(1007, "Old hum"), fname(1007, "Old hum"));
    freshLibrary();
    ok(presetsOpen(st).rebuilt && presetExists(1007) && presetLoad(1007) && presetEngine(1007) == core::unit::Live &&
           !strcmp(presetName(1007), "Old hum"),
       "an old LIVE number is listed and loads");
    ok(presetNextId(core::unit::Live) == kPresetFirstLive + 2 && presetNextId() == 1008,
       "new ones go on in their own runs");
    ok(presetDrop(1007) == PresetDrop::Gone && !presetExists(1007) && !st.files.count(fname(1007, "Old hum")),
       "it can be deleted");
    ok(presetNextId() == 1008, "and its number isn't given to a synth's sound");
    freshLibrary();
    ok(!presetsOpen(st).rebuilt && presetNextId() == 1008, "nor after a start");
    PresetRecord over = live(0, "Old hum");
    ok(presetDrop(kPresetFirstLive + 1) == PresetDrop::Gone && save(over) == kPresetFirstLive + 2,
       "nor is a new LIVE one's");

    // where the index is not kept, as on the web page
    MemStore page;
    freshLibrary();
    presetsOpen(page);
    for (const int gone : {1004, 20002, 26003, 1001}) presetPassed(gone);
    ok(presetNextId() == 1005 && presetNextId(core::unit::Sampler) == 20003 && presetNextId(core::unit::Live) == 26004,
       "numbers said to be deleted are not given again");
}

// For tools/preset_owner_lint.py --against
static int printOwners() {
    const char* const names[] = {"none", "factory", "built in", "player"};   // in PresetOwner's order
    int from = 0;
    for (int id = 0; id <= 65535; ++id)
        if (id == 65535 || presetOwner(id + 1) != presetOwner(id)) {
            printf("%d %d %s\n", from, id, names[(int)presetOwner(id)]);
            from = id + 1;
        }
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--owners") == 0) return printOwners();
    gMem = new PresetInfo[kPresetCap];
    freshLibrary();
    gBuiltins = presetCount();
    testFormat();
    testNames();
    testLibrary();
    testReadErrors();
    testCapacity();
    testJunk();
    testStale();
    testSave();
    testOwners();
    testEngines();
    testSampled();
    testLiveNumbers();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
