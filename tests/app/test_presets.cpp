// The preset library on the card (firmware/src/app/PresetFile.h and the library part of Params.cpp): the file format and what is done with bad files, the
// index and when it is read again, and that a preset's file is read only when it is asked for.
#include <stdio.h>
#include <string.h>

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
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// ---- helpers
// A PRISM preset record at PRISM's defaults (makeSound's) (cat: a category, which gives its role).
static PresetRecord makeRec(int id, const char* name, int cat = 1, int voices = 2) {
    PresetRecord r;
    memset(&r, 0, sizeof(r));
    r.id = (uint16_t)id;
    r.engine = core::unit::Prism;
    r.role = (uint8_t)roleOfPresetCat(cat);
    r.voices = (uint8_t)voices;
    r.bank[0] = r.bank[1] = 255;
    strncpy(r.name, name, kPresetNameMax);
    int np = 0;   // PRISM's defaults, as makeSound gives a sound (past its count: 0)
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
static void refix(std::vector<uint8_t>& b) { presetWr32(&b[b.size() - 4], presetCrc(b.data(), b.size() - 4)); }
static PresetParse parseBytes(const std::vector<uint8_t>& b, PresetRecord* out = nullptr) {
    PresetRecord tmp;
    return parsePresetFile(b.data(), b.size(), out ? *out : tmp);
}
static int role(int cat) { return (int)roleOfPresetCat(cat); }
static bool isBuiltin(int id) { return !presetIdOk(id); }
// the card's presets as the list walks them (the built-in ones left out)
static std::vector<int> cardIds() {
    std::vector<int> v;
    for (int k = 0; k < presetCount(); ++k) if (!isBuiltin(presetIdAt(k))) v.push_back(presetIdAt(k));
    return v;
}
static int gBuiltins = 0;   // the built-in presets: the engines' own

// A card in memory.
struct MemStore : PresetStorage {
    struct F { std::vector<uint8_t> data; uint32_t stamp = 1; };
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
    bool indexSize(size_t& n) override { n = index.size(); return hasIndex; }
    bool readIndex(size_t off, uint8_t* buf, size_t len) override {
        if (!hasIndex || off + len > index.size()) return false;
        memcpy(buf, index.data() + off, len);
        return true;
    }
    bool failFileWrite = false;
    int fileWrites = 0;
    bool fileExists(const char* name) override { return files.count(name) != 0; }
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override {
        if (failFileWrite) return false;
        ++fileWrites;
        files[name].data.assign(buf, buf + n);
        files[name].stamp += 1;
        return true;
    }
    bool writeIndex(size_t off, const uint8_t* buf, size_t len) override {
        if (off == 0) { ++indexWrites; index.clear(); hasIndex = true; if (failWrite) return false; }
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
    ok(parseBytes(good, &got) == PresetParse::Ok && got.id == 77 && strcmp(got.name, "Round Trip") == 0 && got.engine == core::unit::Prism && got.role == role(3) &&
           got.voices == 4 && got.bank[0] == 255 && got.send[0] == 40 && got.mask == (PM_DELAY | PM_AMP) && memcmp(got.v, base.v, sizeof(got.v)) == 0 &&
           memcmp(got.colour, base.colour, sizeof(got.colour)) == 0 && memcmp(got.delay, base.delay, kFxParams) == 0 && memcmp(got.amp, base.amp, kFxParams) == 0 &&
           got.place[0] == 200 && got.place[1] == 7,
       "a preset file reads back as it was written");
    ok(good[0] == 'D' && good[3] == 'R' && good[4] == 2 && good.size() == 256, "the file is 256 bytes starting DBPR, version 2");

    int accepted = 0;
    for (size_t i = 0; i < good.size(); ++i) {
        std::vector<uint8_t> b = good;
        b[i] ^= 0x10;
        accepted += parseBytes(b) == PresetParse::Ok;
    }
    ok(accepted == 0, "a changed byte anywhere is refused (header or checksum): " + std::to_string(accepted));
    for (size_t n : {(size_t)0, (size_t)1, (size_t)147, (size_t)148, (size_t)149, (size_t)255, (size_t)257, (size_t)296}) {
        std::vector<uint8_t> b(n, 0);
        ok(parsePresetFile(b.data(), n, got) == PresetParse::Size, "a file of " + std::to_string(n) + " bytes is refused");
    }
    {
        std::vector<uint8_t> b = good;
        b[0] = 'X'; refix(b);
        ok(parseBytes(b) == PresetParse::Magic, "wrong magic");
        b = good; b[4] = 3; refix(b);
        ok(parseBytes(b) == PresetParse::Version, "a newer version is refused");
        b = good; b[4] = 1; refix(b);
        ok(parseBytes(b) == PresetParse::Version, "version 1 (CATHODE's) is not read any more");
    }

    struct Bad { const char* what; size_t off; uint8_t val; };
    const Bad bad[] = {
        {"id 9 (below the library)", 6, 9}, {"id 0", 6, 0}, {"engine 0", 8, 0}, {"engine 1 (CATHODE, gone)", 8, 1}, {"engine 2 (no table)", 8, 2}, {"engine 3 (the sampler, no table yet)", 8, 3},
        {"engine 13 (COLOUR)", 8, 13}, {"role ARP (a phrase KIND, no sound's role)", 10, (uint8_t)Role::Arp}, {"role 200", 10, 200},
        {"0 voices", 11, 0}, {"6 voices", 11, 6}, {"73 values", 12, 73}, {"17 COLOUR values", 13, 17},
        {"an empty name", 16, 0}, {"a name starting with a space", 16, ' '}, {"a name with a control character", 18, 7}, {"a name with a high byte", 18, 0xC3},
        {"a 21 character name", 36, 'x'}, {"stray bytes after the name's end", 16 + 11, 'z'}, {"a byte in the last two name bytes", 38, 1}, {"an unknown mask flag", 43, 64},
    };
    for (const Bad& x : bad) {
        std::vector<uint8_t> b = good;
        b[x.off] = x.val;
        if ((x.off == 6 || x.off == 8) && x.val < 16) b[x.off + 1] = 0;
        if (x.off == 36) { for (int i = 16; i < 36; ++i) b[i] = 'a'; }
        if (x.off == 16 + 11) b[16 + 5] = 0;   // the name ends at 5, a stray byte follows
        refix(b);
        ok(parseBytes(b) == PresetParse::Field, std::string("refused with a good checksum: ") + x.what);
    }
    {
        std::vector<uint8_t> b = good;
        presetWr16(&b[6], 32000); refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 32000 is the player's largest");
        presetWr16(&b[6], kPresetFactoryMore); refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 32001 is the factory's again");
        presetWr16(&b[6], kPresetFactoryMoreMax); refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "to 32767");
        for (const int none : {0, 9, 32768, 65534, 65535}) {
            presetWr16(&b[6], (uint16_t)none); refix(b);
            ok(parseBytes(b) == PresetParse::Field, "id " + std::to_string(none) + " is nobody's");
        }
        presetWr16(&b[6], 10); refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "id 10 is the smallest");
        presetWr16(&b[6], kPresetBuiltinFirst); refix(b);
        ok(parseBytes(b) == PresetParse::Field, "id 900 is the engines' own (built in): no card file has it");
        presetWr16(&b[6], kPresetFirstUser - 1); refix(b);
        ok(parseBytes(b) == PresetParse::Field, "nor 999");
        presetWr16(&b[6], 77); b[10] = 0; refix(b);
        ok(parseBytes(b) == PresetParse::Ok, "role NONE is allowed (shown under ALL only)");
    }
    {   // values are brought into their ParamDef's range; a value or COLOUR entry past the file's count takes its default
        std::vector<uint8_t> b = good;
        int count = 0;
        const core::ParamDef* d = engines::paramsOf(core::unit::Prism, &count);
        presetWr16(&b[kPresetOffValues + 2 * 1], (uint16_t)(d[1].hi + 50));
        presetWr16(&b[kPresetOffValues + 2 * 3], (uint16_t)(int16_t)(d[3].lo - 50));
        b[40] = 255;
        b[44] = 250; b[53] = 200;
        refix(b);
        PresetRecord r;
        ok(parseBytes(b, &r) == PresetParse::Ok, "out-of-range values do not refuse the file");
        ok(r.v[1] == d[1].hi && r.v[3] == d[3].lo, "a value outside its ParamDef is held to it");
        ok(r.send[0] == 127, "a send above 127 is held to 127");
        ok(r.amp[0] <= fxMax(fxDef(FX_AMP, 0)) && r.delay[1] <= 127, "effect values are held to their parameters");
        b = good;
        b[12] = 10; b[13] = 4;
        presetWr16(&b[kPresetOffValues + 2 * 20], 1); presetWr16(&b[kPresetOffColour + 2 * 6], 999);
        refix(b);
        int nc = 0;
        const core::ParamDef* cd = engines::paramsOf(core::unit::Colour, &nc);
        ok(parseBytes(b, &r) == PresetParse::Ok && r.v[20] == d[20].def && r.v[9] == base.v[9] && r.colour[6] == cd[6].def && r.colour[3] == base.colour[3],
           "an older file's missing values (an engine's appended parameters) take their defaults");
    }
    {   // another engine: values outside int8, the engine's own count
        PresetRecord dr = makeRec(78, "Deep Kick");
        dr.engine = core::unit::Drum;
        dr.role = (uint8_t)Role::Kick;
        memset(dr.v, 0, sizeof(dr.v));
        memcpy(dr.v, engines::drum::kPresets[0].v, sizeof(engines::drum::kPresets[0].v));
        dr.v[1] = 512;
        std::vector<uint8_t> b = bytesOf(dr);
        PresetRecord r;
        ok(parseBytes(b, &r) == PresetParse::Ok && r.engine == core::unit::Drum && r.role == (uint8_t)Role::Kick && memcmp(r.v, dr.v, sizeof(r.v)) == 0 &&
               r.bank[0] == 255 && r.bank[1] == 255 && b[12] == engines::drum::kDesc.nParams,
           "a DRUM preset reads back as written (its TUNE 512 is no int8), with DRUM's value count");
        presetWr16(&b[8], 999); refix(b);
        ok(parseBytes(b) == PresetParse::Field, "an engine this build lacks is refused");
    }
    ok(sizeof(PresetInfo) <= (size_t)kPresetIndexEntry, "an index entry in memory is at most 64 bytes: " + std::to_string(sizeof(PresetInfo)));
    ok(presetIndexSize(kPresetCap) < 70000, "the largest index is about 64 KB");
}

static void testNames() {
    ok(presetFileNameOk("0010 Acid Roll.PRS") && presetFileNameOk("a.prs") && presetFileNameOk("MY_BASS-2 (b).PRS"), "ordinary file names");
    ok(!presetFileNameOk(".PRS") && !presetFileNameOk(".hidden.PRS") && !presetFileNameOk("x.TXT") && !presetFileNameOk("a/b.PRS") && !presetFileNameOk("a\\b.PRS") &&
           !presetFileNameOk("a:b.PRS") && !presetFileNameOk("caf\xC3\xA9.PRS") && !presetFileNameOk("") && !presetFileNameOk("0123456789012345678901234567890.PRS"),
       "names that are refused: no stem, hidden, wrong extension, separators, non-ASCII, empty, too long");
    PresetInfo e;
    memset(&e, 0, sizeof(e));
    e.id = 500; e.engine = core::unit::Prism; e.role = (uint8_t)Role::Lead; e.voices = 3; e.bank[0] = 12; e.bank[1] = 255;
    strcpy(e.name, "Entry"); strcpy(e.file, "0500 Entry.PRS");
    e.place[0] = 9; e.place[1] = 255;
    uint8_t buf[kPresetIndexEntry];
    encodePresetIndexEntry(e, buf);
    PresetInfo g;
    ok(decodePresetIndexEntry(buf, g) && g.id == 500 && g.engine == core::unit::Prism && g.role == (uint8_t)Role::Lead && strcmp(g.name, "Entry") == 0 &&
           strcmp(g.file, "0500 Entry.PRS") == 0 && g.bank[0] == 12 && g.place[0] == 9 && g.place[1] == 255, "an index entry reads back");
    buf[2] = (uint8_t)Role::Arp;
    ok(!decodePresetIndexEntry(buf, g), "an entry with a role no sound has is refused");
    encodePresetIndexEntry(e, buf);
    buf[60] = 0;
    ok(!decodePresetIndexEntry(buf, g), "an entry with no engine is refused");
    encodePresetIndexEntry(e, buf);
    buf[28] = '/';
    ok(!decodePresetIndexEntry(buf, g), "an entry whose file name has a separator is refused");
    uint8_t h[kPresetIndexHeader];
    encodePresetIndexHeader(131, 0xDEADBEEF, h);
    int c = 0;
    uint32_t fp = 0;
    ok(decodePresetIndexHeader(h, c, fp) && c == 131 && fp == 0xDEADBEEF, "the index header reads back");
    encodePresetIndexHeader(kPresetCap + 1, 1, h);
    ok(!decodePresetIndexHeader(h, c, fp), "a count above the limit is refused");
    h[0] = 'Q';
    ok(!decodePresetIndexHeader(h, c, fp), "wrong index magic");
}

static std::string fname(int id, const char* n) { char b[64]; snprintf(b, sizeof b, "%04d %s.PRS", id, n); return b; }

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
    ok(st.fileReads == 4 && st.indexWrites == 1, "each file is read once to build the index: " + std::to_string(st.fileReads));
    ok(presetCount() == gBuiltins + 4 && cardIds() == std::vector<int>({10, 20, 30, 1000}) && presetIdAt(0) == 10 && presetIdAt(2) == 30 &&
           presetIdAt(3) == kPresetBuiltinFirst && presetIdAt(presetCount() - 1) == 1000 && presetIdAt(presetCount()) == -1,
       "the list is the factory's, the engines' own, then the player's, each in id order");
    ok(presetExists(1000) && !presetExists(2) && !presetExists(3) && !presetExists(9) && !presetExists(500) && !presetExists(-1) && !presetExists(11), "which numbers exist");
    ok(strcmp(presetName(1000), "User One") == 0 && presetRole(1000) == role(5) && presetEngine(1000) == core::unit::Prism && presetVoices(1000) == 1 &&
           strcmp(presetName(500), "") == 0 && presetRole(500) == 0 && presetEngine(500) == core::kNoUnit && presetVoices(500) == 0,
       "the name, engine, role and voices come from the index; an unknown number has none");
    int b[2];
    presetBanks(500, b);
    ok(b[0] == -1 && b[1] == -1, "an unknown number plays no banks");

    // opening again: the index is enough, no file is read
    st.fileReads = 0;
    freshLibrary();
    r = presetsOpen(st);
    ok(!r.rebuilt && r.count == 4 && st.fileReads == 0 && st.indexWrites == 1, "the next open uses the index and reads no preset file");
    ok(presetCount() == gBuiltins + 4 && presetIdAt(presetCount() - 1) == 1000 && strcmp(presetName(20), "Twenty") == 0, "the same list");

    // lazy: a file is read when the preset is asked for, once
    int16_t pg[cap::kSoundParams], keep[cap::kSoundParams], col[cap::kColourParams];
    for (int i = 0; i < cap::kSoundParams; ++i) pg[i] = 7777;
    for (int16_t& c : col) c = 0;
    memcpy(keep, pg, sizeof(pg));
    FxSettings fx;
    defaultFx(fx);
    const FxSettings fx0 = fx;
    ok(!presetReady(20) && !applyPresetSound(core::unit::Prism, pg, col, 20) && memcmp(pg, keep, sizeof(pg)) == 0 && !applyPresetFx(fx, 0, 20) && memcmp(&fx, &fx0, sizeof(fx)) == 0,
       "a preset whose file has not been read changes nothing when applied");
    ok(presetLoad(20) && st.fileReads == 1 && presetReady(20), "presetLoad reads that one file");
    ok(presetLoad(20) && st.fileReads == 1, "and not again");
    ok(applyPresetSound(core::unit::Prism, pg, col, 20) && memcmp(pg, makeRec(20, "x").v, sizeof(pg)) == 0 && applyPresetFx(fx, 1, 20) && fx.send[1][0] == 40 && fx.send[1][1] == 20 && fx.amp[1][0] == 2,
       "then it applies: its values, sends and amp");
    ok(presetReady(kPresetBuiltinFirst) && presetLoad(kPresetBuiltinFirst) && st.fileReads == 1, "a built-in preset is always ready, with no file");
    ok(!presetLoad(500) && !presetLoad(-1) && !presetLoad(11), "a number not on the list cannot be loaded");

    // the cache: the least recently used goes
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
        ok(presetReady(2000) && !presetReady(2001) && presetReady(2016) && s2.fileReads == 17, "a seventeenth replaces the least recently used, not the one just touched");
        const int before = s2.fileReads;
        ok(presetLoad(2001) && s2.fileReads == before + 1, "and the replaced one reads again when asked");
        bool all = true;
        for (int i = 0; i < 20; ++i) all = all && presetLoad(2000 + i) && presetReady(2000 + i);
        ok(all, "every one of twenty presets can be loaded in turn");
    }

    // the folder changes: the index is built again
    auto reopen = [&](MemStore& s) { freshLibrary(); return presetsOpen(s); };
    st.put(makeRec(40, "Forty"), "e_forty.PRS");
    r = reopen(st);
    ok(r.rebuilt && r.count == 5 && presetExists(40) && presetIdAt(3) == 40, "a file added: found at the next open");
    r = reopen(st);
    ok(!r.rebuilt && r.count == 5, "and the index was rewritten");
    st.put(makeRec(40, "Forty Two"), "e_forty.PRS");
    st.files["e_forty.PRS"].stamp += 1;   // writing a file sets its date
    r = reopen(st);
    ok(r.rebuilt && strcmp(presetName(40), "Forty Two") == 0, "a file replaced (its date changed): read again");
    st.files["e_forty.PRS"].stamp += 7;
    r = reopen(st);
    ok(r.rebuilt && r.count == 5, "a changed date alone is enough");
    st.files.erase("e_forty.PRS");
    r = reopen(st);
    ok(r.rebuilt && r.count == 4 && !presetExists(40), "a file removed: gone at the next open");
    {   // renamed: same content, another name
        auto node = st.files.extract("d_twenty.PRS");
        node.key() = "z_twenty.PRS";
        st.files.insert(std::move(node));
        r = reopen(st);
        ok(r.rebuilt && r.count == 4 && presetExists(20), "a file renamed: read again");
    }

    // a damaged index is rebuilt, never trusted
    for (int what = 0; what < 5; ++what) {
        reopen(st);
        std::vector<uint8_t> saved = st.index;
        const char* why = "";
        if (what == 0) { st.index[st.index.size() / 2] ^= 0x01; why = "a flipped byte"; }
        if (what == 1) { st.index.resize(st.index.size() - 10); why = "a short file"; }
        if (what == 2) { st.index.push_back(0); why = "a long file"; }
        if (what == 3) { st.hasIndex = false; why = "no file"; }
        if (what == 4) { st.index.assign(st.index.size(), 0xFF); why = "garbage"; }
        r = reopen(st);
        ok(r.rebuilt && r.count == 4 && presetExists(1000) && strcmp(presetName(30), "Thirty") == 0, std::string("an index with ") + why + " is built again");
        (void)saved;
    }
    {   // an index that checks out but lists ids out of order, or a name that fails: refused
        reopen(st);
        // swap two entries and fix the checksum
        std::vector<uint8_t> ix = st.index;
        uint8_t tmp[kPresetIndexEntry];
        memcpy(tmp, &ix[kPresetIndexHeader], kPresetIndexEntry);
        memcpy(&ix[kPresetIndexHeader], &ix[kPresetIndexHeader + kPresetIndexEntry], kPresetIndexEntry);
        memcpy(&ix[kPresetIndexHeader + kPresetIndexEntry], tmp, kPresetIndexEntry);
        presetWr32(&ix[ix.size() - 4], presetCrc(ix.data(), ix.size() - 4));
        st.index = ix;
        r = reopen(st);
        ok(r.rebuilt && presetIdAt(0) == 10 && presetIdAt(1) == 20, "an index whose ids are out of order is built again");
    }

    // a card that cannot be written: the list still works, the files are read at each start
    {
        MemStore s3;
        s3.put(makeRec(50, "Fifty"), fname(50, "Fifty"));
        s3.failWrite = true;
        r = reopen(s3);
        ok(r.rebuilt && !r.wrote && r.count == 1 && presetExists(50), "a card that cannot be written still gives its presets");
        r = reopen(s3);
        ok(r.rebuilt && r.count == 1, "and reads them again next time");
    }

    // bad and duplicate files are left out, and counted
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
        low[6] = 2; low[7] = 0; refix(low);
        s4.files["0065 factory id.PRS"].data = low;
        s4.files["notes.txt"].data = std::vector<uint8_t>(500, 'x');
        s4.files["INDEX.OLD"].data = std::vector<uint8_t>(500, 'x');
        r = reopen(s4);
        ok(r.count == 2 && r.ignored == 5 && presetExists(60) && presetExists(61) && !presetExists(62) && !presetExists(64) && !presetExists(3 + 1000), "bad files are left out and counted: " + std::to_string(r.count) + "/" + std::to_string(r.ignored));
        ok(strcmp(presetName(61), "Dup A") == 0, "of two files with one id, the one with the smaller name keeps it");
        ok(!presetExists(2), "a file claiming a number below the library is not listed");
        s4.fileReads = 0;
        r = reopen(s4);
        ok(!r.rebuilt && r.count == 2 && s4.fileReads == 0, "the bad files do not cause a rebuild at every start");
    }

    // a full list
    {
        MemStore s5;
        for (int i = 0; i < 8; ++i) s5.put(makeRec(70 + i, "Cap"), fname(70 + i, "Cap"));
        freshLibrary(3);
        r = presetsOpen(s5);
        ok(r.count == 3 && r.ignored == 5 && presetCount() == gBuiltins + 3, "the list holds what it has room for, the rest is counted: " + std::to_string(r.count) + "/" + std::to_string(r.ignored));
        freshLibrary(3);
        r = presetsOpen(s5);
        ok(!r.rebuilt && r.count == 3, "and the index is good for that list");
        freshLibrary(2);
        r = presetsOpen(s5);
        ok(r.rebuilt && r.count == 2, "a smaller list than the index holds rebuilds it");
    }

    // no folder, no card
    {
        MemStore s6;
        s6.folder = false;
        freshLibrary();
        r = presetsOpen(s6);
        ok(r.count == 0 && !r.rebuilt && presetCount() == gBuiltins && !presetExists(2) && presetExists(kPresetBuiltinFirst) && !presetExists(5) && !presetLoad(10),
           "no folder: the built-in presets");
        presetsForget();
        ok(presetCount() == gBuiltins, "forgotten");
    }

    // files that cannot be read when the preset is asked for; or that changed under the index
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
        ok(!presetLoad(90) && !presetReady(90) && !applyPresetSound(core::unit::Prism, p2, c2, 90), "a file that cannot be read: not loaded, nothing applied");
        s7.failRead = false;
        // replaced with another preset's content but the same size and date: the index is stale; the id in the file must match
        s7.files[fname(91, "Mover")].data = bytesOf(makeRec(92, "Other"));
        ok(!presetLoad(91) && !presetReady(91) && !presetReady(92), "a file whose id is not the index's is refused");
        ok(presetLoad(90), "and the others still load");
    }
}


// a read error while the files are read for the index must not become a permanent hole in the list
static void testReadErrors() {
    MemStore st;
    for (int i = 0; i < 5; ++i) st.put(makeRec(100 + i, "Item"), fname(100 + i, "Item"));
    freshLibrary();
    st.failRead = true;
    PresetOpen r = presetsOpen(st);
    ok(r.rebuilt && r.count == 0 && r.readErrors == 5 && !r.wrote && !st.hasIndex, "a card that gives no file: no index is written (" + std::to_string(r.readErrors) + " errors)");
    st.failRead = false;
    freshLibrary();
    r = presetsOpen(st);
    ok(r.rebuilt && r.count == 5 && r.readErrors == 0 && r.wrote, "the next start reads them all and writes the index");
    // a file the card fails on among good ones
    st.index.clear(); st.hasIndex = false;
    struct Flaky : PresetStorage {
        MemStore& m; int failOn;
        Flaky(MemStore& s, int f) : m(s), failOn(f) {}
        int n = 0;
        bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* c) override { return m.list(fn, c); }
        bool readFile(const char* name, uint8_t* b, size_t cap, size_t& k) override { return ++n == failOn ? (k = 0, false) : m.readFile(name, b, cap, k); }
        bool indexSize(size_t& k) override { return m.indexSize(k); }
        bool readIndex(size_t o, uint8_t* b, size_t l) override { return m.readIndex(o, b, l); }
        bool writeIndex(size_t o, const uint8_t* b, size_t l) override { return m.writeIndex(o, b, l); }
        bool writeFile(const char* a, const uint8_t* b, size_t l) override { return m.writeFile(a, b, l); }
        bool fileExists(const char* a) override { return m.fileExists(a); }
    } flaky(st, 3);
    freshLibrary();
    r = presetsOpen(flaky);
    ok(r.count == 4 && r.readErrors == 1 && !r.wrote && !st.hasIndex, "one file the card failed on: the others are listed, no index written");
    flaky.failOn = 0;
    freshLibrary();
    r = presetsOpen(flaky);
    ok(r.count == 5 && r.wrote, "and the next start has all five");
}

// a full list keeps the smallest ids whatever order the files come in
static void testCapacity() {
    std::vector<int> ids = {500, 20, 300, 40, 100, 60, 90, 11};
    for (int round = 0; round < 3; ++round) {
        MemStore st;
        for (size_t i = 0; i < ids.size(); ++i) {
            const size_t k = round == 0 ? i : round == 1 ? ids.size() - 1 - i : (i * 3) % ids.size();
            st.put(makeRec(ids[k], "Cap"), "f" + std::to_string(round == 2 ? (int)i : (int)k) + " " + std::to_string(ids[k]) + ".PRS");
        }
        freshLibrary(4);
        PresetOpen r = presetsOpen(st);
        ok(r.count == 4 && presetIdAt(0) == 11 && presetIdAt(1) == 20 && presetIdAt(2) == 40 && presetIdAt(3) == 60 && r.ignored == 4,
           "four places, eight files (order " + std::to_string(round) + "): the four smallest ids stay, " + std::to_string(r.ignored) + " counted");
    }
}

// files that are not presets (hidden, system, macOS's ._ copies) are not part of the folder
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
    ok(!r.rebuilt && r.count == fpFiles && r.ignored == 0, "a dot file is neither listed nor does it change the folder");
}

// a stale index (a file replaced with the same name, size and date) takes the file's description when the preset is loaded
static void testStale() {
    MemStore st;
    st.put(makeRec(30, "Old Name", 2, 3), fname(30, "x"));
    freshLibrary();
    presetsOpen(st);
    PresetRecord changed = makeRec(30, "New Name", 6, 1);
    changed.place[0] = 50;
    changed.v[pr::BANK] = 12;   // (WAVETABLE on card bank 12: its BANK value, not the record's bank field)
    st.files[fname(30, "x")].data = bytesOf(changed);   // (same size, same date)
    freshLibrary();
    presetsOpen(st);
    ok(strcmp(presetName(30), "Old Name") == 0 && presetRole(30) == role(2) && presetVoices(30) == 3, "the list still shows the old description");
    ok(presetLoad(30) && strcmp(presetName(30), "New Name") == 0 && presetRole(30) == role(6) && presetVoices(30) == 1 && presetBright(30) == 50,
       "loading takes the file's name, role, voices and place");
    int b[2];
    presetBanks(30, b);
    ok(b[0] == -1 && b[1] == -1, "and no banks in the list (CATHODE's; a PRISM preset names its bank in BANK)");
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
    rec.v[pr::BANK] = 33;   // (card bank 33: in its BANK value)
    int id = -1;
    ok(presetSave(rec, -1, id) == PresetSave::Ok && id == 1000 && presetCount() == n0 + 1 && presetIdAt(presetCount() - 1) == 1000, "a new preset gets 1000 and goes last");
    ok(st.files.count("1000 First Save.PRS") == 1, "its file is '<id> <name>.PRS'");
    ok(strcmp(presetName(1000), "First Save") == 0 && presetRole(1000) == role(4) && presetVoices(1000) == 3, "the list has its name, role and voices");
    ok(st.files["1000 First Save.PRS"].data.size() == (size_t)kPresetSize && st.files["1000 First Save.PRS"].data[4] == 2, "it is written as version 2");
    int b[2];
    presetBanks(1000, b);
    ok(b[0] == -1 && b[1] == -1, "and no list banks");
    ok(presetNextId() == 1001, "the next one is 1001");
    // the index was brought up to date: the next start does not read the files
    st.fileReads = 0;
    freshLibrary();
    PresetOpen r = presetsOpen(st);
    ok(!r.rebuilt && r.count == 3 && st.fileReads == 0 && presetExists(1000), "the index already lists it");
    ok(presetBright(1000) == 120 && presetLength(1000) == 60 && presetBright(555) == 0 && presetLength(-1) == 0, "with its place on the shelf; a number that is not there has none");
    // the saved file is a good preset file: it loads, and holds what was saved
    int16_t pg[cap::kSoundParams] = {}, col[cap::kColourParams] = {};
    ok(presetLoad(1000) && applyPresetSound(core::unit::Prism, pg, col, 1000) && pg[pr::BANK] == 33, "it loads, with its BANK");
    FxSettings fx;
    defaultFx(fx);
    ok(applyPresetFx(fx, 0, 1000) && fx.send[0][0] == 40 && fx.send[0][1] == 20 && fx.amp[0][0] == 2, "and its effects");
    // a sound that moves by itself (W100)
    {
        PresetRecord mv = makeRec(0, "Moving", 4, 3);
        mv.movers[0] = {moverWave(audio::Wave::Sine), 2, 1, 0, 480, -550, 100, 250, 300};
        mv.movers[2] = moverOn(MSRC_VEL, MTGT_FILTER, -700);
        int at = -1;
        ok(presetSave(mv, -1, at) == PresetSave::Ok && st.files["1001 Moving.PRS"].data.size() == (size_t)kPresetMoving, "a sound with movers is saved with them");
        freshLibrary();
        ok(!presetsOpen(st).rebuilt, "(the index lists it)");
        Mover on[cap::kMovers] = {{moverWave(audio::Wave::Saw), 1, 0, 0, 200, 96, 0, 0, 0}, moverOn(moverWorld(0, 1), 0, 300), {}, moverOn(MSRC_VALUE, 1, 5)};
        ok(presetLoad(at) && presetLoad(1000), "both load");
        applyPresetMovers(on, at);
        ok(!memcmp(&on[0], &mv.movers[0], sizeof on[0]) && on[1].source == moverWorld(0, 1) && !memcmp(&on[2], &mv.movers[2], sizeof on[2]) && on[3].source == MSRC_OFF,
           "loading brings its own, takes the last sound's away and leaves the song's World where it was");
        ok(presetLoad(at) && applyPresetSound(core::unit::Prism, pg, col, at) && soundIsPreset(core::unit::Prism, pg, col, on, at), "and the lane plays the preset as it is");
        on[0].depth = 100;
        ok(!soundIsPreset(core::unit::Prism, pg, col, on, at), "a mover turned is a change");
        on[0].source = MSRC_OFF;
        ok(!soundIsPreset(core::unit::Prism, pg, col, on, at), "and so is one switched off");
        applyPresetMovers(on, 1000);
        ok(on[0].source == MSRC_OFF && on[1].source == moverWorld(0, 1) && on[2].source == MSRC_OFF, "a sound with none takes them away");
        Mover full[cap::kMovers];
        for (Mover& m : full) m = moverOn(moverWorld(1, 0), 0, 100);
        full[3] = {};
        applyPresetMovers(full, at);
        ok(full[2].source == moverWorld(1, 0) && !memcmp(&full[3], &mv.movers[0], sizeof full[3]), "with one slot free the first of them comes");
        // replaced by one that stands still: the file is shorter, and the index follows
        PresetRecord still = makeRec(0, "Moving", 4, 3);
        ok(presetSave(still, at, at) == PresetSave::Ok && st.files["1001 Moving.PRS"].data.size() == (size_t)kPresetSize, "one that stopped moving is saved short");
        freshLibrary();
        ok(!presetsOpen(st).rebuilt && presetLoad(at), "the index follows it");
        std::vector<uint8_t> f(kPresetMoving);
        PresetRecord back;
        mv.id = 1001;
        ok(presetFileOf(mv, f.data()) == f.size() && parseBytes(f, &back) == PresetParse::Ok && !memcmp(back.movers, mv.movers, sizeof back.movers), "round trip");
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
    // names with characters a file name cannot have
    PresetRecord odd = makeRec(0, "A/B:C*D?E", 1, 1);
    ok(presetSave(odd, -1, id) == PresetSave::Ok && id == 1001 && st.files.count("1001 A_B_C_D_E.PRS") == 1, "odd characters become '_' in the file name only");
    ok(strcmp(presetName(1001), "A/B:C*D?E") == 0, "(the name itself is kept as typed)");
    // replace: same id, new name; the file keeps its name
    PresetRecord again = makeRec(0, "Renamed", 5, 2);
    int id2 = -1;
    ok(presetSave(again, 1000, id2) == PresetSave::Ok && id2 == 1000 && presetCount() == n0 + 2, "replacing keeps the id and the count");
    ok(st.files.count("1000 First Save.PRS") == 1 && st.files.count("1000 Renamed.PRS") == 0, "the file keeps its name (no second file)");
    ok(strcmp(presetName(1000), "Renamed") == 0 && presetRole(1000) == role(5), "the list follows");
    ok(presetLoad(1000) && presetReady(1000), "it loads again");
    applyPresetSound(core::unit::Prism, pg, col, 1000);
    ok(pg[pr::BANK] != 33, "from the new file, not from a cache");
    // only the player's own: the library is the release's, and an update replaces its folder
    PresetRecord lib = makeRec(0, "Lib A Edit", 3, 2);
    ok(presetSave(lib, 10, id) == PresetSave::Missing && strcmp(presetName(10), "Lib A Edit") != 0, "a library preset cannot be replaced");
    PresetRecord fac = makeRec(0, "Nope");
    ok(presetSave(fac, 2, id) == PresetSave::Missing && presetSave(fac, 0, id) == PresetSave::Missing && presetSave(fac, 555, id) == PresetSave::Missing &&
           presetSave(fac, kPresetBuiltinFirst, id) == PresetSave::Missing, "a built-in preset or an unknown id cannot be replaced");
    ok(strcmp(presetName(kPresetBuiltinFirst), "KICK") == 0, "the built-in preset is as it was");
    // bad presets
    PresetRecord bad = makeRec(0, "Bad");
    bad.role = (uint8_t)Role::Arp;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "a role no sound has (ARP) is refused");
    bad = makeRec(0, "Bad"); bad.engine = core::unit::Sampler;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "a sampler sound is refused (no table yet)");
    bad = makeRec(0, "Bad"); bad.name[0] = 0;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "an empty name is refused");
    bad = makeRec(0, "Bad"); bad.voices = 9;
    ok(presetSave(bad, -1, id) == PresetSave::BadPreset, "9 voices is refused");
    // the card cannot be written
    const int before = presetCount();
    st.failFileWrite = true;
    PresetRecord w = makeRec(0, "Unwritten");
    ok(presetSave(w, -1, id) == PresetSave::WriteFailed && presetCount() == before && presetNextId() == 1002, "a failed write changes nothing");
    st.failFileWrite = false;
    // a name that is already a file: not overwritten
    st.files["1002 Taken.PRS"].data = bytesOf(makeRec(7777, "Other"));
    PresetRecord tk = makeRec(0, "Taken");
    ok(presetSave(tk, -1, id) == PresetSave::Exists && presetCount() == before, "an existing file of that name is not overwritten");
    st.files.erase("1002 Taken.PRS");
    // the list is full
    freshLibrary(3);
    presetsOpen(st);
    ok(presetCount() == gBuiltins + 3 && presetNextId() == -1, "no room: no id");
    PresetRecord full = makeRec(0, "Full");
    ok(presetSave(full, -1, id) == PresetSave::Full, "a new preset is refused");
    // no card
    presetsForget();
    ok(presetSave(full, -1, id) == PresetSave::NoCard && presetNextId() == -1, "no card");
    // the highest ids
    freshLibrary();
    MemStore st2;
    st2.put(makeRec(31999, "High"), fname(31999, "High"));
    presetsOpen(st2);
    PresetRecord h = makeRec(0, "H1");
    ok(presetSave(h, -1, id) == PresetSave::Ok && id == 32000, "id 32000 is the last");
    PresetRecord h2 = makeRec(0, "H2");
    ok(presetSave(h2, -1, id) == PresetSave::Ok && id == 1000, "at the top, the first free id from 1000 is used");
    ok(st2.files.count("32000 H1.PRS") == 1, "five-digit ids keep all their digits in the file name");
    {   // a hand-made preset at the very top does not block saving
        MemStore st3;
        st3.put(makeRec(32000, "Top"), fname(32000, "Top"));
        freshLibrary();
        presetsOpen(st3);
        PresetRecord x = makeRec(0, "Below");
        ok(presetNextId() == 1000 && presetSave(x, -1, id) == PresetSave::Ok && id == 1000, "one preset at id 32000 does not make the list full");
        // ids of 10000 and more do not collide with ids below
        PresetRecord a1 = makeRec(12345, "Same"), a2 = makeRec(2345, "Same");
        st3.put(a1, "12345 Same.PRS");
        st3.put(a2, "2345 Same.PRS");
        freshLibrary();
        presetsOpen(st3);
        PresetRecord rep = makeRec(0, "Same", 2, 1);
        ok(presetSave(rep, 12345, id) == PresetSave::Ok && presetLoad(2345) && presetLoad(12345), "replacing id 12345 leaves id 2345 alone");
    }
    // an index written for a small list is not used for a bigger one
    {
        MemStore st4;
        for (int i = 0; i < 10; ++i) st4.put(makeRec(200 + i, "Many"), fname(200 + i, "Many"));
        freshLibrary(4);
        presetsOpen(st4);
        freshLibrary(12);
        const PresetOpen r4 = presetsOpen(st4);
        ok(r4.rebuilt && r4.count == 10, "a larger list than the index was made for reads the files again: " + std::to_string(r4.count));
    }
}

// the engines' own presets: built-in rows of the same list (ids 900...), and a sound of any engine takes a preset of its engine
// Whose a number is. A number never changes meaning: a line here may be added, never changed.
static void testOwners() {
    struct { int from, to; PresetOwner who; } const kSays[] = {
        {-2, 9, PresetOwner::None}, {10, 899, PresetOwner::Factory}, {900, 999, PresetOwner::BuiltIn}, {1000, 32000, PresetOwner::Player},
        {32001, 32767, PresetOwner::Factory}, {32768, 65535, PresetOwner::None}};
    int wrong = 0, slots = 0;
    std::vector<bool> seen(kPresetFactorySlots, false);
    for (const auto& s : kSays)
        for (int id = s.from; id <= s.to; ++id) {
            wrong += presetOwner(id) != s.who;
            const int slot = presetFactorySlot(id);
            if (s.who != PresetOwner::Factory) { wrong += slot != 0; continue; }
            if (slot <= 0 || slot >= kPresetFactorySlots || seen[slot]) { ++wrong; continue; }
            seen[slot] = true;
            ++slots;
        }
    ok(wrong == 0 && slots == 890 + 767, "each number is whose it always was, and a factory one has a place of its own: " + std::to_string(wrong) + " wrong");

    // the factory's second range on a card, with the player's own
    MemStore st;
    for (const int id : {32767, 1000, 32001, 10, 31000, 899}) st.put(makeRec(id, ("P" + std::to_string(id)).c_str()), fname(id, "P"));
    freshLibrary();
    presetsOpen(st);
    const std::vector<int> want = {10, 899, 32001, 32767, 1000, 31000};
    ok(cardIds() == want && presetIdAt(4) == kPresetBuiltinFirst && presetIdAt(presetCount() - 1) == 31000, "the factory's two ranges stand together, the player's are last");
    bool all = true;
    for (const int id : want) all = all && presetExists(id) && presetLoad(id) && "P" + std::to_string(id) == presetName(id);
    ok(all, "each is found by its number and loads");
    ok(presetNextId() == 31001, "the player's next number goes on from the player's own largest");
    int id = -1;
    PresetRecord r = makeRec(0, "Mine");
    ok(presetSave(r, 32001, id) == PresetSave::Missing, "a factory sound of the second range cannot be replaced");
    ok(presetSave(r, -1, id) == PresetSave::Ok && id == 31001, "a save takes it");
    freshLibrary();
    ok(!presetsOpen(st).rebuilt && cardIds() == std::vector<int>({10, 899, 32001, 32767, 1000, 31000, 31001}), "the index keeps that order");
    // a build before the second range writes an index without it, over the same files: not believed
    st.index[4] = 4;
    presetWr32(&st.index[st.index.size() - 4], presetCrc(st.index.data(), st.index.size() - 4));
    freshLibrary();
    ok(presetsOpen(st).rebuilt && presetExists(32001), "an older build's index is read again from the files");
    // no player's sound yet; and the player's range full to the top
    MemStore only;
    only.put(makeRec(32001, "New"), fname(32001, "New"));
    freshLibrary();
    presetsOpen(only);
    ok(presetNextId() == 1000, "the first save is 1000, whatever the factory has");
    only.put(makeRec(32000, "Top"), fname(32000, "Top"));
    only.put(makeRec(1000, "First"), fname(1000, "First"));
    freshLibrary();
    presetsOpen(only);
    ok(presetNextId() == 1001, "at the player's top, the first free number of the player's");
    // a list with no room leaves out the player's newest, as it always did
    freshLibrary(2);
    presetsOpen(only);
    ok(cardIds() == std::vector<int>({32001, 1000}), "a full list keeps the factory's");
}

static void testEngines() {
    presetsForget();
    struct Row { const char* name; UnitId engine; Role role; };
    const Row rows[] = {
        {"KICK", core::unit::Drum, Role::Kick}, {"SNARE", core::unit::Drum, Role::Snare}, {"CLAP", core::unit::Drum, Role::Snare}, {"TOM", core::unit::Drum, Role::Tom},
        {"CLOSED HAT", core::unit::Metal, Role::Hat}, {"OPEN HAT", core::unit::Metal, Role::Hat}, {"CYMBAL", core::unit::Metal, Role::Ride},
        {"COWBELL", core::unit::Metal, Role::Perc}, {"BELL", core::unit::Metal, Role::Perc},
        {"BELL", core::unit::Fm, Role::Lead}, {"BASS", core::unit::Fm, Role::Bass}, {"PLUCK", core::unit::Fm, Role::Lead}, {"CHORD", core::unit::Fm, Role::Chord},
        {"TOM", core::unit::Modal, Role::Tom}, {"CONGA", core::unit::Modal, Role::Perc}, {"WOOD", core::unit::Modal, Role::Perc}, {"MARIMBA", core::unit::Modal, Role::Lead},
        {"BELL", core::unit::Modal, Role::Lead},
        {"PLUCK", core::unit::String, Role::Lead}, {"BASS", core::unit::String, Role::Bass}, {"PIPE", core::unit::String, Role::Lead}, {"MUTE", core::unit::String, Role::Lead},
        {"FROST", core::unit::Grain, Role::Pad}, {"HAZE", core::unit::Grain, Role::Pad}, {"STUTTER", core::unit::Grain, Role::Perc}, {"GRAVEL", core::unit::Grain, Role::Perc},
#if DBOY_BOW
        {"CELLO", core::unit::Bow, Role::Lead}, {"GROWL", core::unit::Bow, Role::Bass}, {"REED", core::unit::Bow, Role::Lead}, {"FLUTE", core::unit::Bow, Role::Lead},
#endif
    };
    const int n = (int)(sizeof rows / sizeof rows[0]);
    ok(gBuiltins == n, "the built-in presets: the engines' own: " + std::to_string(gBuiltins));
    bool same = true;
    std::string first;
    for (int i = 0; i < n; ++i) {
        const int id = kPresetBuiltinFirst + i;
        const bool r = presetExists(id) && strcmp(presetName(id), rows[i].name) == 0 && presetEngine(id) == rows[i].engine && presetRole(id) == (int)rows[i].role &&
                       presetReady(id) && presetLoad(id) && presetVoices(id) == 0 && presetBright(id) > 0 && presetLength(id) > 0;
        if (!r && first.empty()) first = std::to_string(id) + " " + presetName(id);
        same = same && r;
    }
    ok(same, "each engine preset keeps its id, name, engine and role (append only: a project stores the id) " + first);
    ok(!presetExists(kPresetBuiltinFirst + n) && presetIdAt(0) == kPresetBuiltinFirst && presetIdAt(gBuiltins - 1) == kPresetBuiltinFirst + n - 1,
       "with no card, the list is the engines' own");
#if DBOY_BOW
    const core::UnitId last = core::unit::Bow;
#else
    const core::UnitId last = core::kNoUnit;
#endif
    ok(presetEngineCount() == (last == core::kNoUnit ? 7 : 8) && presetEngineAt(0) == core::unit::Prism && presetEngineAt(1) == core::unit::Drum && presetEngineAt(2) == core::unit::Metal &&
           presetEngineAt(3) == core::unit::Fm && presetEngineAt(4) == core::unit::Modal && presetEngineAt(5) == core::unit::String && presetEngineAt(6) == core::unit::Grain && presetEngineAt(7) == last && presetEngineAt(8) == core::kNoUnit,
       "the engines the list has presets for, PRISM first (its presets are the card's)");
    ok(strcmp(engineName(core::unit::Drum), "DRUM") == 0 && strcmp(engineName(core::unit::Prism), "PRISM") == 0 && strcmp(engineName(999), "?") == 0, "engine names");
    // on a sound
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
    for (int i = 0; i < cap::kSoundParams; ++i) values = values && params[i] == (i < engines::drum::kDesc.nParams ? engines::drum::kPresets[1].v[i] : 0);
    bool col = colour[engines::colour::LEVEL] == -55 && colour[engines::colour::PAN] == 300;
    for (int i = 0; i < nc; ++i) col = col && (i >= engines::colour::kOfSound ? colour[i] == 40 : i == engines::colour::LEVEL || i == engines::colour::PAN || i == engines::colour::LOUD || colour[i] == cd[i].def);
    ok(colour[engines::colour::LOUD] > 0, "and how loud it runs into DRIVE");
    ok(values, "all its values, and 0 past DRUM's count");
    ok(col, "COLOUR at its defaults, the lane's LEVEL, PAN, LOW, MID, HIGH and COMP kept");
    int16_t before[cap::kSoundParams];
    memcpy(before, params, sizeof(params));
    ok(!applyPresetSound(core::unit::Metal, params, colour, kPresetBuiltinFirst + 1) && !applyPresetSound(core::unit::Prism, params, colour, kPresetBuiltinFirst) &&
           !applyPresetSound(core::unit::Cathode, params, colour, kPresetBuiltinFirst) &&
           !applyPresetSound(core::unit::Drum, params, colour, 2) && !applyPresetSound(core::unit::Drum, params, colour, 555) && memcmp(before, params, sizeof(params)) == 0,
       "a preset of another engine, or none, changes nothing");
    FxSettings fx;
    defaultFx(fx);
    fx.send[3][0] = 50;
    ok(applyPresetFx(fx, 3, kPresetBuiltinFirst) && fx.send[3][0] == 0 && fx.amp[3][0] == 0, "an engine preset's effects: no sends, the amp off");
    // a PRISM preset on a sound: its values and COLOUR
    MemStore st;
    PresetRecord c = makeRec(40, "Pages");
    c.v[pr::CUTOFF] = 99;
    c.colour[engines::colour::DRIVE] = 444;
    st.put(c, fname(40, "Pages"));
    freshLibrary();
    presetsOpen(st);
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = 0;
    ok(!applyPresetSound(core::unit::Prism, params, colour, 40), "a card preset not read yet changes nothing");
    ok(presetLoad(40) && !applyPresetSound(core::unit::Cathode, params, colour, 40), "a PRISM preset does not go on a CATHODE id");
    ok(applyPresetSound(core::unit::Prism, params, colour, 40) && params[pr::CUTOFF] == 99 && memcmp(params, c.v, sizeof(params)) == 0 &&
           colour[engines::colour::DRIVE] == 444 && colour[engines::colour::LEVEL] == -55,
       "a card preset: its values and its COLOUR (the lane's LEVEL kept)");
    {   // a factory engine preset carries its level (PM_LEVEL, design 16.8 E4): it becomes the sound's trim, and the lane keeps its LEVEL and PAN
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
        ok(parseBytes(b, &back) == PresetParse::Ok && back.mask == PM_LEVEL, "PM_LEVEL reads back from a version 2 file");
        b[kPresetOffSends + kPresetSends] = 64; refix(b);
        ok(parseBytes(b) == PresetParse::Field, "a mask bit past PM_MATCHED is refused");
        // DRIVE and BITS: written as today's; the same bytes without PM_MATCHED are an older file, whose sound is kept
        namespace col = engines::colour;
        t.colour[col::DRIVE] = 500; t.colour[col::BITS] = 500;
        encodePresetFile(t, b.data());
        ok(parseBytes(b, &back) == PresetParse::Ok && back.mask == PM_LEVEL && !memcmp(back.colour, t.colour, sizeof t.colour), "DRIVE and BITS read back as written");
        b[kPresetOffSends + kPresetSends] = PM_LEVEL; refix(b);
        ok(parseBytes(b, &back) == PresetParse::Ok && back.colour[col::LEVEL] == -120 + col::driveTrim(500) && back.colour[col::DRIVE] == 500 && back.colour[col::BITS] == 125,
           "an older file: the trim takes DRIVE's cut back, BITS names the same depth (9 bits)");
        b[kPresetOffSends + kPresetSends] = 0; refix(b);
        ok(parseBytes(b, &back) == PresetParse::Ok && back.mask == PM_LEVEL && back.colour[col::LEVEL] == col::driveTrim(500), "... and one with no trim of its own gets one");
        ok(col::bitsFromOld(0) == 0 && col::bitsFromOld(400) == 0 && col::bitsFromOld(1000) == 1000 && col::driveTrim(0) == 0, "BITS over 10 bits was silent: off; 2 bits stays 2 bits");
        t.colour[col::DRIVE] = t.colour[col::BITS] = 0;
        st.put(t, fname(720, "Trimmed"));
        freshLibrary();
        presetsOpen(st);
        colour[engines::colour::LEVEL] = -55;
        colour[engines::colour::PAN] = 300;
        int16_t trim = 0;
        ok(presetLoad(720) && applyPresetSound(core::unit::Drum, params, colour, 720, &trim) && trim == -120 && colour[engines::colour::LEVEL] == -55 &&
               colour[engines::colour::PAN] == 300,
           "a preset with PM_LEVEL: its LEVEL is the sound's trim, the lane's LEVEL and PAN stay");
        ok(applyPresetSound(core::unit::Drum, params, colour, kPresetBuiltinFirst, &trim) && trim < 0 && trim != -120, "a built-in preset has its own trim");
        colour[engines::colour::LEVEL] = -55;
    }
    // a DRUM sound saved and read back
    PresetRecord d = makeRec(0, "My Kick");
    d.engine = core::unit::Drum;
    d.role = (uint8_t)Role::Kick;
    memset(d.v, 0, sizeof(d.v));
    memcpy(d.v, engines::drum::kPresets[0].v, sizeof(engines::drum::kPresets[0].v));
    d.v[1] = 250;
    int id = -1;
    ok(presetSave(d, -1, id) == PresetSave::Ok && id == 1000 && presetEngine(1000) == core::unit::Drum && presetRole(1000) == (int)Role::Kick, "a DRUM sound saves as a preset");
    freshLibrary();
    presetsOpen(st);
    for (int i = 0; i < cap::kSoundParams; ++i) params[i] = 0;
    ok(presetEngine(1000) == core::unit::Drum && presetLoad(1000) && applyPresetSound(core::unit::Drum, params, colour, 1000) && params[1] == 250 && params[0] == d.v[0],
       "and loads back on a DRUM sound from the index and its file");
}

// Whose each number is, as ranges, for tools/preset_owner_lint.py --against
static int printOwners() {
    const char* const names[] = {"none", "factory", "built in", "player"};   // (in PresetOwner's order)
    int from = 0;
    for (int id = 0; id <= 65535; ++id)
        if (id == 65535 || presetOwner(id + 1) != presetOwner(id)) { printf("%d %d %s\n", from, id, names[(int)presetOwner(id)]); from = id + 1; }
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
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
