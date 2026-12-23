// The preset library of a build before the factory's second range of numbers (tests/ref/src/app, as it stood then) with a file of that range on its card:
// it leaves the file out, and the player's numbers go on as if it were not there (#1490, docs/PRESETS_AND_WAVETABLES.md).
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "app/PresetFile.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const char* m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m); }
}

struct MemStore : PresetStorage {
    std::map<std::string, std::vector<uint8_t>> files;
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        for (auto& f : files) fn(ctx, f.first.c_str(), (uint32_t)f.second.size(), 1);
        return true;
    }
    bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) override {
        const auto it = files.find(name);
        if (it == files.end() || it->second.size() > cap) return false;
        n = it->second.size();
        memcpy(buf, it->second.data(), n);
        return true;
    }
    bool indexSize(size_t&) override { return false; }
    bool readIndex(size_t, uint8_t*, size_t) override { return false; }
    bool writeIndex(size_t, const uint8_t*, size_t) override { return true; }
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override { files[name].assign(buf, buf + n); return true; }
    bool fileExists(const char* name) override { return files.count(name) != 0; }
    void put(int id, const char* name) {
        PresetRecord r;
        memset(&r, 0, sizeof r);
        r.id = (uint16_t)id;
        r.engine = core::unit::Prism;
        r.role = (uint8_t)Role::Bass;
        r.voices = 1;
        presetBanksOf(r);
        strcpy(r.name, name);
        uint8_t b[kPresetSize];
        encodePresetFile(r, b);
        char file[kPresetFileMax + 1];
        presetFileNameFor(id, name, file);
        files[file].assign(b, b + sizeof b);
    }
};

int main() {
    static PresetInfo mem[kPresetCap];
    MemStore st;
    st.put(10, "Library");
    st.put(1000, "Mine");
    st.put(32001, "Second Range");
    st.put(32767, "Its Last");
    presetsInit(mem, kPresetCap);
    const PresetOpen r = presetsOpen(st);
    ok(r.count == 2 && r.ignored == 2 && presetExists(10) && presetExists(1000), "the old build lists the numbers it knows and passes over the others");
    ok(!presetExists(32001) && !*presetName(32001) && !presetLoad(32001) && !presetExists(32767), "a number of the second range has no name and no sound there");
    ok(presetNextId() == 1001, "the player's next number is what it would be without them");
    PresetRecord mine = {};
    ok(presetLoad(1000), "the player's own loads");
    mine.engine = core::unit::Prism;
    mine.voices = 1;
    strcpy(mine.name, "Next");
    int id = -1;
    ok(presetSave(mine, -1, id) == PresetSave::Ok && id == 1001, "and a save takes it");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
