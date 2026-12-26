// GRAIN and the card's samples (N06 #155): its SAMPLE is a number of this card's list, so everything that keeps a sound keeps the sample's lasting
// name instead (project, kit, preset), and the cache never moves audio a grain still reads.
#include <stdio.h>
#include <string.h>

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "SaveTo.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "app/modes/SoundMode.h"
#include "audio/Instrument.h"
#include "engines/Grain.h"
#include "engines/Registry.h"

using namespace app;
namespace grain = engines::grain;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

struct MemSink : ByteSink {
    std::vector<uint8_t> bytes;
    bool write(const void* d, size_t n) override { bytes.insert(bytes.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
};
struct MemSource : ByteSource {
    const std::vector<uint8_t>& bytes;
    size_t pos = 0;
    explicit MemSource(const std::vector<uint8_t>& b) : bytes(b) {}
    bool read(void* d, size_t n) override {
        if (pos + n > bytes.size()) return false;
        memcpy(d, bytes.data() + pos, n);
        pos += n;
        return true;
    }
};
struct MemPresets : PresetStorage {
    std::map<std::string, std::vector<uint8_t>> files;
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        for (auto& f : files) fn(ctx, f.first.c_str(), (uint32_t)f.second.size(), 1);
        return true;
    }
    bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) override {
        auto it = files.find(name);
        if (it == files.end() || it->second.size() > cap) return false;
        n = it->second.size();
        memcpy(buf, it->second.data(), n);
        return true;
    }
    bool indexSize(size_t&) override { return false; }
    bool readIndex(size_t, uint8_t*, size_t) override { return false; }
    bool fileExists(const char* name) override { return files.count(name) != 0; }
    bool writeFile(const char* name, const uint8_t* b, size_t n) override { files[name].assign(b, b + n); return true; }
    bool writeIndex(size_t, const uint8_t*, size_t) override { return true; }
};

// A card: the built-in twelve, then these files (sorted), each half a second of a tone.
constexpr int kFrames = 22050;
struct CardLib {
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::vector<int16_t> builtIn = std::vector<int16_t>(kFactoryFrames), cache;
    std::vector<std::string> paths;
    explicit CardLib(std::vector<std::string> files) : cache(files.size() * kFrames), paths(std::move(files)) {
        buildFactorySamples(*lib, builtIn.data(), builtIn.size());
        for (size_t i = 0; i < paths.size(); ++i) {
            SampleItem& it = lib->items[lib->count++];
            memset(&it, 0, sizeof it);
            snprintf(it.name, sizeof it.name, "%s", paths[i].substr(paths[i].find('/') + 1).c_str());
            it.path = paths[i].c_str();
            it.length = kFrames;
            it.rate = 44100;
            it.data = cache.data() + i * kFrames;
            for (int k = 0; k < kFrames; ++k) cache[i * kFrames + (size_t)k] = (int16_t)(12000 * std::sin(k * 0.05));
        }
        lib->sortedEnd = lib->count;
    }
    int at(const char* key) const { return lib->find(key); }
};
const char* const kBell = "ATTIC RIDE/Cymbal Bell.wav";
const char* const kGong = "ATTIC TOM/Timpani One.wav";

static void testRule() {
    bool agree = true, shown = true;
    for (int i = 0; i < engines::count(); ++i) {
        const engines::EngineDesc& d = *engines::at(i);
        const bool needs = d.flags & engines::kNeedsSamples;
        agree = agree && needs == core::playsSample(d.id);
        for (int k = 0; k < d.nParams; ++k) shown = shown && (d.params[k].show == core::Display::Sample) == (needs && k == 0);
    }
    ok(agree, "core::playsSample names exactly the rows with kNeedsSamples");
    ok(shown, "and their value 0, only that, is the sample");
}

static void testFiles() {
    const CardLib a({kBell, kGong}), more({"ATTIC HAT/Cabasa.wav", kBell, "ATTIC RIDE/Triangle.wav", kGong}), fewer({kGong});
    std::unique_ptr<Project> pj(new Project), out(new Project), scratch(new Project);
    makeDefaultProject(*pj);
    v10::setEngine(*pj, 2, core::unit::Grain, engines::paramsOf);
    pj->sounds[2].params[grain::SAMPLE] = (int16_t)a.at(kBell);
    ok(setLock(pj->grounds[0], 2 * cap::kMaxSteps + 5, grain::SAMPLE, (int16_t)a.at(kGong)), "a step can lock its own sample");
    SampleSet used;
    samplesUsed(*pj, used, kMaxSamples);
    ok(used[a.at(kBell)] && used[a.at(kGong)], "the sound's sample and the locked one are kept in memory");
    MemSink sink;
    ok(writeProject(*pj, sink, a.lib.get()), "saved");
    int missing = -1;
    const auto read = [&](const CardLib& c) { MemSource src(sink.bytes); return readProject(src, *scratch, *out, c.lib.get(), &missing); };
    const auto locked = [&] { return lockValue(out->grounds[0], 2 * cap::kMaxSteps + 5, grain::SAMPLE, -1); };
    ok(read(more) && missing == 0 && out->sounds[2].params[0] == more.at(kBell) && locked() == more.at(kGong) && more.at(kBell) != a.at(kBell),
       "on a card that numbers them otherwise, both follow their files");
    ok(read(fewer) && missing == 1 && out->sounds[2].params[0] == 0 && locked() == fewer.at(kGong), "a sample the card lacks: sample 0, and it is counted");

    std::unique_ptr<Kit> kit(new Kit), back(new Kit);
    memset(static_cast<void*>(kit.get()), 0, sizeof(Kit));
    for (int l = 0; l < cap::kLanes; ++l) kit->sounds[l] = pj->sounds[l];
    MemSink ks;
    MemSource src(ks.bytes);
    ok(writeKit(*kit, ks, a.lib.get()) && readKit(src, *scratch, *back, more.lib.get(), &missing) && missing == 0 &&
           back->sounds[2].params[0] == more.at(kBell), "a kit's too");
}

static PresetRecord grainPreset(int id, const char* name, const char* sample) {
    PresetRecord r;
    memset(&r, 0, sizeof r);
    r.id = (uint16_t)id;
    r.engine = core::unit::Grain;
    r.role = (uint8_t)Role::Pad;
    r.voices = 1;
    strcpy(r.name, name);
    strcpy(r.sample, sample);
    memcpy(r.v, grain::kPresets[0].v, sizeof grain::kPresets[0].v);
    presetColourDefaults(r);
    presetBanksOf(r);
    return r;
}

static void testPresets() {
    const CardLib a({kBell, kGong}), more({"ATTIC HAT/Cabasa.wav", kBell, kGong}), none({});
    const PresetRecord r = grainPreset(1000, "Far Bell", kBell);
    uint8_t b[kPresetSize];
    encodePresetFile(r, b);
    PresetRecord got;
    ok(parsePresetFile(b, sizeof b, got) == PresetParse::Ok && !strcmp(got.sample, kBell) && !memcmp(got.v, r.v, sizeof r.v), "the file keeps the sample's name beside the values");
    std::string longest(kPresetSampleMax, 'x');
    PresetRecord l = grainPreset(1001, "Long", longest.c_str());
    encodePresetFile(l, b);
    ok(parsePresetFile(b, sizeof b, got) == PresetParse::Ok && got.sample == longest, "the longest name fits");
    {   // a player's own files: an accent in the card's code page, and a path longer than the place for it, kept by its end
        const char* const accent = "Caf\x82/Cr\x8Ame.wav";
        const std::string pack = "My downloaded pack of field recordings/Night at the lake/", one = pack + "Take 1.wav", two = pack + "Take 2.wav";
        const CardLib own({accent, one.c_str(), two.c_str()});
        for (const char* key : {accent, one.c_str(), two.c_str()}) {
            PresetRecord k = grainPreset(1002, "Mine", "");
            own.lib->keyWithin(own.at(key), k.sample, sizeof k.sample);
            encodePresetFile(k, b);
            ok(parsePresetFile(b, sizeof b, got) == PresetParse::Ok && own.at(key) >= 0 && own.lib->find(got.sample) == own.at(key), std::string("a kept sound finds ") + key);
        }
        encodePresetFile(l, b);
    }
    b[kPresetOffValues + 2 * grain::kParams + 3] = 0x07;
    presetWr32(b + kPresetSize - 4, presetCrc(b, kPresetSize - 4));
    ok(parsePresetFile(b, sizeof b, got) == PresetParse::Field, "a name with a control character is refused");
    PresetRecord drum = r;   // (an engine with no sample writes nothing past its values)
    drum.engine = core::unit::Drum;
    encodePresetFile(drum, b);
    int nd = 0;
    engines::paramsOf(core::unit::Drum, &nd);
    bool clear = true;
    for (int i = kPresetOffValues + 2 * nd; i < kPresetSize - 4; ++i) clear = clear && b[i] == 0;
    ok(clear, "no other engine's file changes");

    MemPresets st;
    encodePresetFile(r, b);
    st.files["1000 Far Bell.PRS"].assign(b, b + sizeof b);
    static PresetInfo mem[8];
    presetsInit(mem, 8);
    presetsOpen(st);
    int16_t v[cap::kSoundParams], c[cap::kColourParams] = {};
    const auto plays = [&](const SampleLib* lib) {
        setSampleLib(lib);
        return presetLoad(1000) && applyPresetSound(core::unit::Grain, v, c, 1000) ? (int)v[0] : -2;
    };
    const int builtIn = grain::kPresets[0].v[0];
    ok(plays(none.lib.get()) == builtIn, "a card without the sample plays the built-in one the file names");
    ok(plays(a.lib.get()) == a.at(kBell), "with it, the card's");
    ok(plays(more.lib.get()) == more.at(kBell) && more.at(kBell) != a.at(kBell), "and it is found again when the numbers move");
    ok(plays(none.lib.get()) == builtIn, "and not kept when it goes");
    setSampleLib(a.lib.get());
    Text t;
    formatDisplay(t, grain::kDesc.params[0], a.at(kBell));
    ok(!strcmp(t.c_str(), "Cymbal Bell.wav"), std::string("the SAMPLE knob shows the name: ") + t.c_str());
    setSampleLib(nullptr);
    bool listed = false;
    for (int i = 0; i < presetEngineCount(); ++i) listed = listed || presetEngineAt(i) == core::unit::Grain;
    ok(listed, "BROWSE offers GRAIN");
}

// Making room in the cache moves audio: after stopSamplers no grain may read it.
static void testMove(bool all) {
    CardLib card({kBell, kGong});
    std::unique_ptr<Project> pj(new Project);
    makeDefaultProject(*pj);
    v10::setEngine(*pj, 0, core::unit::Grain, engines::paramsOf);
    Sound& so = pj->sounds[0];
    memcpy(so.params, grain::kPresets[0].v, sizeof grain::kPresets[0].v);
    so.params[grain::SAMPLE] = (int16_t)card.at(kBell);
    so.params[grain::SUSTAIN] = 1000;
    so.params[grain::RELEASE] = 4000;
    so.voices = 4;
    Transport tp;
    std::unique_ptr<audio::Instrument> inst(new audio::Instrument);
    inst->init(44100.0, *pj, tp, *card.lib);
    float l[32], r[32], peak = 0;
    const auto run = [&](int blocks) {
        peak = 0;
        for (int i = 0; i < blocks; ++i) {
            inst->beginBlock();
            inst->render(l, r, 32);
            for (int k = 0; k < 32; ++k) peak = std::fmax(peak, std::fmax(std::fabs(l[k]), std::fabs(r[k])));
        }
    };
    run(1);
    inst->beginBlock();
    for (int n : {60, 64, 67}) {   // held notes, as the sequencer starts them
        NoteStart ns{};
        ns.pitch = (int8_t)n;
        ns.vel01 = 0.8f;
        ns.slice = -1;
        inst->noteOn(ns, 0);
    }
    inst->render(l, r, 32);
    run(200);
    ok(peak > 0.01f && inst->activeVoices(0) == 3, "three notes of grains sound (" + std::to_string(peak) + ", " + std::to_string(inst->activeVoices(0)) + ")");
    if (all) inst->stopAllSound(); else inst->stopSamplers();
    run(1);
    ok(inst->stopsTaken() && inst->activeVoices(0) == 0, "the stop ends every one at once");
    run(12);   // the 8 ms the board waits
    for (int16_t& x : card.cache) x = (int16_t)(&x - card.cache.data()) & 1 ? 32767 : -32767;   // what a grain must no longer read
    run(200);
    ok(peak < 0.5f, "and none reads what the memory holds next (" + std::to_string(peak) + ")");
}

int main() {
    testRule();
    testFiles();
    testPresets();
    testMove(false);
    testMove(true);
    printf("grain samples: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
