// The Drumboy's instrument for the browser (web/README.md): the firmware's app core, instrument, engines and screen, in one WebAssembly module that runs
// in a Web Worker. JS feeds it the preset files, sends keys, knobs and MIDI notes, and
// pulls audio (128 frames at a time) and the 960x540 screen.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <emscripten.h>

#include "core/PictureId.h"
#include "core/capacity/Screen.h"
#include "HostServices.h"
#include "app/LedRules.h"
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/ProjectFile.h"
#include "app/Roles.h"
#include "app/SampleLib.h"
#include "app/MidiExport.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "app/Ui.h"
#include "WebModel.h"
#include "WebState.h"
#include "app/WaveLib.h"
#include "gfx/Cast.h"
#include "audio/CardBanks.h"
#include "audio/Instrument.h"
#include "audio/WaveBanks.h"
#include "gfx/Canvas.h"
#include "gfx/Screen.h"
#include "views/WorldView.h"
#include "worlds/Registry.h"
#include "midi/MidiTypes.h"
#include "../play/PlayRun.h"   // (tests/play, through the tests/app include path) the headless play-through, for wb_play

using namespace app;

namespace {

constexpr double kSr = 44100.0;
constexpr int kBlock = 32;

// The library in memory: the files JS gives, behind the same storage the card implements.
struct MemPresets : PresetStorage {
    std::map<std::string, std::vector<uint8_t>> files;
    std::vector<uint8_t> index;
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        for (auto& kv : files) fn(ctx, kv.first.c_str(), (uint32_t)kv.second.size(), 1u);
        return true;
    }
    bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) override {
        n = 0;
        auto it = files.find(name);
        if (it == files.end() || it->second.size() > cap) return false;
        memcpy(buf, it->second.data(), it->second.size());
        n = it->second.size();
        return true;
    }
    bool indexSize(size_t& n) override { if (index.empty()) return false; n = index.size(); return true; }
    bool readIndex(size_t off, uint8_t* buf, size_t len) override {
        if (off + len > index.size()) return false;
        memcpy(buf, index.data() + off, len);
        return true;
    }
    bool writeIndex(size_t off, const uint8_t* buf, size_t len) override {
        if (off == 0) index.clear();
        if (index.size() < off + len) index.resize(off + len);
        memcpy(index.data() + off, buf, len);
        return true;
    }
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override { files[name].assign(buf, buf + n); changed.insert(std::string("PRS/") + name); return true; }
    bool fileExists(const char* name) override { return files.count(name) != 0; }
    bool removeFile(const char* name) override { changed.insert(std::string("PRS/") + name); return files.erase(name) != 0; }
    std::set<std::string> changed;   // what the player saved or deleted since the page last took it (wb_kept_next)
};

// PRISM's card bank pack (BANKS.NPK), a piece at a time (web/tools/make_data.py cuts it): the index is the pack's header, its section table and every
// section's head (a few KB: which banks there are, and their names); a bank's section comes when a sound names it. audio::WaveBanks reads this as
// it reads the board's card file; a read of samples that have not come fails, so only banks that have() are asked of it.
struct WebBankPack : storage::NpkSource {
    static constexpr uint32_t kHead = audio::WaveBanks::kHeadBytes, kSection = audio::WaveBanks::kSectionBytes;
    std::vector<uint8_t> index;
    uint32_t table = 0, sections = 0;
    std::map<uint32_t, std::vector<uint8_t>> arrived;   // by section offset
    std::map<int, uint32_t> at;                         // bank id -> section offset
    // false: not an index (the file's own numbers are checked before any is used)
    bool open(const uint8_t* d, size_t n) {
        if (n < storage::kNpkHeader) return false;
        const uint32_t k = storage::npkRd16(d + 6), t = storage::kNpkHeader + k * storage::kNpkEntry;
        if (n != (size_t)t + (size_t)k * kHead) return false;
        index.assign(d, d + n);
        table = t;
        sections = k;
        arrived.clear();
        at.clear();
        for (uint32_t i = 0; i < k; ++i) at.emplace((int)storage::npkRd16(head(i)), offsetOf(i));
        return true;
    }
    const uint8_t* head(uint32_t i) const { return index.data() + table + i * kHead; }
    uint32_t offsetOf(uint32_t i) const { return storage::npkRd32(index.data() + storage::kNpkHeader + i * storage::kNpkEntry + 4); }
    uint32_t size() override { return index.size() < storage::kNpkHeader ? 0u : storage::npkRd32(index.data() + 8); }
    bool readAt(uint32_t offset, void* dst, uint32_t bytes) override {
        if (offset <= table && bytes <= table - offset) { memcpy(dst, index.data() + offset, bytes); return true; }
        for (uint32_t i = 0; i < sections; ++i) {
            const uint32_t o = offsetOf(i);
            if (offset < o || offset - o > kSection || bytes > kSection - (offset - o)) continue;
            const auto it = arrived.find(o);
            if (it != arrived.end()) { memcpy(dst, it->second.data() + (offset - o), bytes); return true; }
            if (offset - o > kHead || bytes > kHead - (offset - o)) return false;
            memcpy(dst, head(i) + (offset - o), bytes);
            return true;
        }
        return false;
    }
    bool have(int id) const { const auto it = at.find(id); return it != at.end() && arrived.count(it->second) != 0; }
    bool add(int id, const uint8_t* d, size_t n) {
        const auto it = at.find(id);
        if (it == at.end() || n != kSection || (int)storage::npkRd16(d) != id) return false;
        arrived[it->second].assign(d, d + n);
        return true;
    }
};

// The card's sample packs, a sample at a time (web/tools/make_data.py): the index lists every folder's files and holds its TAGS.TXT, so the library is
// the one the board reads off its card (Card::indexSamples); a sample's audio comes when a sound, a preview or an audition names it.
struct WebSamples {
    SampleLib* lib = nullptr;
    int first = 0, count = 0;                    // the library's items that are ours
    std::deque<std::string> paths;
    std::deque<std::vector<int16_t>> audio;      // (a deque: what plays is never moved)
    // "SMP1", u16 folders; each: str name, u16 files, (str file, u32 frames, u32 rate) a file, u16 size + TAGS.TXT. str: u8 length, bytes. In the
    // order of the paths, as the board sorts them. Returns how many samples it lists, 0: not an index
    int open(SampleLib& to, const uint8_t* d, size_t n) {
        size_t at = 0;
        bool ok = true;
        const auto take = [&](size_t k) { const uint8_t* p = d + at; ok = ok && k <= n - at; if (ok) at += k; return ok ? p : nullptr; };
        const auto num = [&](size_t k) { const uint8_t* p = take(k); uint32_t v = 0; for (size_t i = 0; p && i < k; ++i) v |= (uint32_t)p[i] << (8 * i); return v; };
        const auto str = [&] { const uint32_t k = num(1); const uint8_t* p = take(k); return p ? std::string((const char*)p, k) : std::string(); };
        const uint8_t* magic = take(4);
        if (lib || !magic || memcmp(magic, "SMP1", 4)) return 0;
        const int was = to.count;
        for (uint32_t folders = num(2); ok && folders > 0; --folders) {
            const std::string folder = str();
            std::string name = folder.substr(0, sizeof(to.cats[0]) - 1);
            for (char& c : name) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            const int cat = to.addCategory(name.c_str()), from = to.count;
            for (uint32_t files = num(2); ok && files > 0; --files) {
                const std::string file = str();
                const uint32_t frames = num(4), rate = num(4);
                ok = ok && to.count < kMaxSamples && file.size() > 4 && frames > 1 && rate > 0;
                if (!ok) break;
                paths.push_back(folder + "/" + file);
                ok = to.count == was || strcmp(to.items[to.count - 1].path, paths.back().c_str()) < 0;
                SampleItem& it = to.items[to.count++];
                it = SampleItem{};
                snprintf(it.name, sizeof(it.name), "%.*s", (int)file.size() - 4, file.c_str());
                it.cat = (uint8_t)cat;
                it.path = paths.back().c_str();
                it.length = frames;
                it.rate = rate;
                it.role = SampleLib::roleOfFolder(folder.c_str());
            }
            const uint32_t tags = num(2);
            const uint8_t* text = take(tags);
            if (text) to.applyTags(from, to.count, (const char*)text, tags);
        }
        if (!ok || at != n) { to.count = was; paths.clear(); return 0; }
        lib = &to;
        first = was;
        count = to.count - was;
        to.sortedEnd = to.count;
        return count;
    }
    SampleItem* item(int i) const { return i >= first && i < first + count ? &lib->items[i] : nullptr; }
    bool onItsWay(int i) const { const SampleItem* it = item(i); return it && !it->data && !it->bad; }
    // 16-bit little-endian frames, as many as the index says; else (or with none) the sample is bad and not asked for again
    bool add(int i, const uint8_t* d, size_t n) {
        SampleItem* it = item(i);
        if (!it || it->data) return false;
        it->bad = n != (size_t)it->length * 2;
        if (it->bad) return false;
        audio.emplace_back(it->length);
        memcpy(audio.back().data(), d, n);
        it->data = audio.back().data();
        it->standIn = 0;
        return true;
    }
};

// The sample a preset plays, or -1
int sampleOfPreset(int id) {
    if (!core::playsSample(presetEngine(id)) || !presetLoad(id)) return -1;
    int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
    return applyPresetSound(presetEngine(id), v, colour, id) ? v[0] : -1;
}

// The card banks a preset plays , from its BANK and O2 BANK values; returns how many.
int cardBanksOfPreset(int id, int16_t ids[audio::kBanksPerSound]) {
    if (presetEngine(id) != core::unit::Prism || !presetLoad(id)) return 0;
    int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
    return applyPresetSound(core::unit::Prism, v, colour, id) ? audio::addCardBanks(v, ids, 0) : 0;
}

struct Web;
Web* W = nullptr;

// An export's files: memory here, and the page hands them to the browser as a download
struct WebFiles : audio::ExportFiles {
    struct File { std::string name; std::vector<uint8_t> bytes; };
    static constexpr size_t kMostBytes = 400u * 1024u * 1024u;
    std::vector<File> done;
    File now;
    size_t total = 0;
    bool open(const char*, const char* name) override { now = File{name, {}}; return true; }
    bool write(const void* d, size_t n) override {
        if (total + n > kMostBytes) return false;   // (a page's heap is not a card: this ends as a failed export, not a dead page)
        total += n;
        now.bytes.insert(now.bytes.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        return true;
    }
    bool rewrite(uint32_t at, const void* d, size_t n) override { memcpy(now.bytes.data() + at, d, n); return true; }
    bool close(bool keep) override { if (keep) done.push_back(std::move(now)); return true; }
};

struct WebServices : HostServices {
    bool worldView(int slot, worlds::SlotView& out) override;
    float laneLevel(int lane) override;
    const int16_t* laneScope(int lane, int& head) override;
    float laneLoud(int lane) override;
    MixNow mixNow() override;
    float listenOut(int lane, int point) override;
    MoverNow moverNow(int lane, int i) override;
    float slotLevel(int lane, int record, int k) override;
    float slotSweep(int lane, int record) override;
    uint8_t slotsResting(int lane) override;
    uint32_t laneMs(int lane) override;
    // What the panel asks of the instrument; HostServices only notes it for the tests, so a call that is missing here does nothing on the page
    const HitRing* hitRing() override;   // what PRINT keeps
    void slotOn(int slot, bool on) override;
    void insertOn(int lane, bool on) override;
    void stopAllSound() override;
    const audio::WaveBanks* waveBanks() override;
    int activeVoices(int part) override;
    void quiet() override;
    void previewPreset(int part, int preset) override;
    void previewOver() override;
    void auditionSample(int sample) override;
    void auditionSlice(int sample, int slice) override;
    void songWaits(const app::Project* pj) override;   // as board/SampleFeed.cpp: a song, or the show, begins once its samples are here
    bool songReady() override;
    void wavesChanged() override { wavesDirty = true; }
    void throwSend(int lane, int slot, bool on) override;   // THROW: to the instrument (below, where it is declared)
    bool wavesDirty = false;

    // ---- what the player keeps. The memory here is the card; the page copies every change to the browser's storage and gives it back at the next start
    // (web/www/keep.js, wb_kept_next and wb_keep_give). A file has the name it would have on a card, more or less:
    //   SONG00..29, WORK (the song as it was left), KIT/<name>, PRS/<file>, REC/<n>, MIDI.TXT, FINDS.TXT, KNOCK.TXT
    std::set<std::string> changed;
    static std::string songFile(int slot) { char n[8]; snprintf(n, sizeof(n), "SONG%02d", slot); return n; }
    static std::string takeFile(int n) { char f[12]; snprintf(f, sizeof(f), "REC/%04d", n); return f; }
    // A song a newer Folly wrote is no song to this one, but it is the player's: its slot is left alone, as the board leaves a file that is not its own
    bool unreadable(int slot) {
        SlotInfo si;
        return !card[slot].empty() && !slotInfo(slot, si);
    }
    bool saveSlot(int slot, const Project& pj) override {
        notOurs = unreadable(slot) ? slot : -1;
        if (!HostServices::saveSlot(slot, pj)) return false;
        changed.insert(songFile(slot));
        return true;
    }
    bool deleteSlot(int slot) override {
        if (unreadable(slot) || !HostServices::deleteSlot(slot)) return false;
        changed.insert(songFile(slot));
        return true;
    }
    bool keepWork(const Project& pj, const WorkPlace& at) override {
        const std::vector<uint8_t> was = work;
        const WorkPlace wasAt = workAt;
        if (!HostServices::keepWork(pj, at)) return false;
        if (work != was || workAt.slot != wasAt.slot || workAt.edited != wasAt.edited) changed.insert("WORK");
        return true;
    }
    bool keepsPlaying() override { return true; }   // (a tab is closed without a STOP)
    bool writeText(app::CardText which, const char* text, size_t n) override { changed.insert(app::kCardTextFile[(int)which]); return HostServices::writeText(which, text, n); }
    KitKept keepKit(const Kit& k, int& at) override {
        const KitKept r = HostServices::keepKit(k, at);
        if (r == KitKept::Kept) changed.insert(std::string("KIT/") + kitBank.at(at).name);
        return r;
    }
    bool dropKit(int at) override {
        const std::string name = kitBank.own(at) ? kitBank.at(at).name : "";
        if (!HostServices::dropKit(at)) return false;
        changed.insert("KIT/" + name);
        return true;
    }

    // REC: the firmware's own recorder. A browser has no line input, so a short drum loop made of the built-in samples comes in where the cable would, with a gap after it
    // for AUTO to start on and AUTO STOP to end on.
    bool recAvailable() override { return true; }
    void recListen(const RecSettings& s, bool on) override {
        recorder.setSource(s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output);
        recorder.setMonitor(on ? s.monitor / 127.0f : 0.0f);
        recorder.setListening(on);
        lineGain = powf(10.0f, s.gain * 1.5f / 20.0f);
    }
    bool recStart(const RecSettings& s) override {
        if (kept.size() >= 64) return false;   // (a minute each at most: the page has a heap to live in)
        audio::Recorder::Config c;
        c.source = s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output;
        c.channel = s.channel;
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = kRecStops[s.stop < kRecStopChoices ? s.stop : 0];
        c.rate = (uint32_t)kSr;
        take.resize(60 * (size_t)kSr);
        recorder.start(take.data(), (uint32_t)take.size(), c);
        if (c.autoCapture) linePos = (int)line.size() + kLineGap - (int)(kSr * 0.8);   // armed: the loop comes round in a moment and is taken whole
        return true;
    }
    app::Toast recNoRoom() override { return app::Toast::NoRoomForTakes; }   // (the page is full of takes)
    void recStop() override { recorder.stop(); }
    void recStatus(RecStatus& o) override {
        o.state = (uint8_t)recorder.state();
        o.clipped = recorder.clipped();
        o.peak = recorder.peak();
        o.frames = recorder.frames();
        o.capacity = recorder.capacity();
        o.rate = (uint32_t)kSr;
        o.data = recorder.data();
    }
    int recKeep() override;
    int recSaveError() override { return 0; }
    void recDiscard() override { recorder.stop(); recorder.clear(); }

    bool exportStart(int kind, int song) override;
    bool exportStep(ExportStatus& out) override;
    void exportCancel() override { if (exporter) exporter->cancel(); }
    app::Toast exportWhy() override { return exporter && exporter->why() != app::Toast::None ? exporter->why() : app::Toast::TooLongForWeb; }
    const char* exportWhere() override { return "YOUR DOWNLOADS"; }
    const char* exportPlace() override { return "It comes to your browser as a download, several files as a zip."; }
    audio::SongExport* exporter = nullptr;
    int exportsDone = 0;
    WebFiles exported;
    Project* exportScratch = nullptr;

    void makeLine(const SampleLib& samples);
    void listen(float* left, float* right, int frames) {
        for (int i = 0; i < frames; ++i) {
            const float x = linePos < (int)line.size() ? line[linePos] * lineGain : 0.0f;
            const int32_t v = (int32_t)((x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x) * 2147483392.0f);
            rx[2 * i] = rx[2 * i + 1] = (uint32_t)v;
            linePos = (linePos + 1) % ((int)line.size() + kLineGap);
        }
        recorder.block(rx, left, right, frames);
        for (int i = 0; i < frames; ++i) {   // (the level bars: the monitor joins after the instrument's own peak)
            monitorPeak[0] = fabsf(left[i]) > monitorPeak[0] ? fabsf(left[i]) : monitorPeak[0];
            monitorPeak[1] = fabsf(right[i]) > monitorPeak[1] ? fabsf(right[i]) : monitorPeak[1];
        }
    }
    float monitorPeak[2] = {};
    audio::Recorder recorder;
    static constexpr int kLineGap = (int)(2 * kSr);
    std::vector<float> line;
    std::vector<int16_t> take;
    std::deque<std::vector<int16_t>> kept;
    std::map<std::string, const std::vector<int16_t>*> takes;   // by the name of its file
    bool addTake(int number, const int16_t* frames, size_t n);
    uint32_t rx[2 * kBlock] = {};
    int linePos = 0, nextTake = 1;
    float lineGain = 1.0f;
};

// One bar at 120 BPM: kick, snare and hat from the built-in samples, a quarter of full scale at its loudest, so that GAIN has work to do
void WebServices::makeLine(const SampleLib& samples) {
    static const struct { int sample; float gain; const char* hits; } kBar[] = {
        {1, 1.0f, "x.......x..x...."}, {2, 0.7f, "....x.......x..."}, {5, 0.4f, "..x...x...x...x."}};
    const int sixteenth = (int)(kSr / 8);
    line.assign((size_t)(sixteenth * 16), 0.0f);
    for (const auto& b : kBar) {
        const SampleItem& it = samples.items[b.sample];
        const int frames = (int)((double)it.length * kSr / it.rate);
        for (int h = 0; h < 16; ++h) {
            if (b.hits[h] == '.') continue;
            for (int i = 0; i < frames && h * sixteenth + i < (int)line.size(); ++i)
                line[(size_t)(h * sixteenth + i)] += b.gain * it.data[(size_t)((double)i * it.rate / kSr)] / 32768.0f;
        }
    }
    float top = 0.001f;
    for (const float x : line) top = fabsf(x) > top ? fabsf(x) : top;
    for (float& x : line) x *= 0.25f / top;
    linePos = (int)line.size();
}

// The backdrops, baked into the module by web/CMakeLists.txt from the repo's .nbd files (the board reads the same bytes off its card)
struct WebBackdrop { const char* unit; const uint8_t* bytes; size_t n; };
#include "WebBackdrops.inc"
#include "app/Toasts.h"

// The shelf the WORLD page and the engines' scenes draw over: each file under the world or the engine whose name it carries (fireflies.nbd: "Fireflies")
static bool sameName(const char* a, const char* b) {
    while (*a && *b && (*a | 0x20) == (*b | 0x20)) { ++a; ++b; }
    return !*a && !*b;
}
static void loadBackdrops(gfx::BackdropShelf& shelf) {
    for (const WebBackdrop& b : kWebBackdrops) {
        std::string name = b.unit;
        const bool cast = name.size() > 5 && name.substr(name.size() - 5) == "_cast";   // a scene's figures (gfx/Cast.h)
        if (cast) name.resize(name.size() - 5);
        core::UnitId id = sameName("sampler", name.c_str()) ? core::unit::Sampler : sameName("fxdelay", name.c_str()) ? core::unit::FxDelay
                        : sameName("fxreverb", name.c_str()) ? core::unit::FxReverb : sameName("fxchorus", name.c_str()) ? core::unit::FxChorus
                        : sameName("movers", name.c_str()) ? core::unit::Movers : sameName("evening", name.c_str()) ? core::unit::Evening
                        : sameName("porch", name.c_str()) ? core::unit::Porch : sameName("finds_beach", name.c_str()) ? core::unit::FindsBeach
                        : sameName("finds_village", name.c_str()) ? core::unit::FindsVillage : sameName("finds_woods", name.c_str()) ? core::unit::FindsWoods
                        : sameName("finds_lake", name.c_str()) ? core::unit::FindsLake
                        : sameName("theatre", name.c_str()) ? core::unit::Theatre : sameName("ricehill", name.c_str()) ? core::unit::RiceHill
                        : sameName("forge", name.c_str()) ? core::unit::Forge : sameName("ciderpress", name.c_str()) ? core::unit::CiderPress
                        : sameName("sunfield", name.c_str()) ? core::unit::SunField : sameName("fountains", name.c_str()) ? core::unit::Fountains : sameName("lavender", name.c_str()) ? core::unit::Lavender
                        : sameName("television", name.c_str()) ? core::unit::Television
                        : sameName("orchard", name.c_str()) ? core::unit::Orchard
                        : sameName("sill", name.c_str()) ? core::unit::Sill
                        : sameName("wharf", name.c_str()) ? core::unit::Wharf : sameName("iceship", name.c_str()) ? core::unit::IceShip : sameName("house", name.c_str()) ? core::unit::House : core::kNoUnit;
        for (int i = 0; i < worlds::count(); ++i) if (sameName(worlds::at(i)->name, name.c_str())) id = worlds::at(i)->id;
        for (int i = 0; i < engines::count(); ++i) if (sameName(engines::at(i)->name, name.c_str())) id = engines::at(i)->id;
        if (cast && id != core::kNoUnit) id = (core::UnitId)(id + gfx::kCast);
        if (id != core::kNoUnit && shelf.count < cap::kBackdrops && gfx::Backdrop::parse(b.bytes, b.n, shelf.bd[shelf.count])) shelf.world[shelf.count++] = id;
    }
}

struct Web {
    Project* pj = new Project;
    Transport tp;
    SampleLib* lib = new SampleLib;
    std::vector<int16_t> factory = std::vector<int16_t>(kFactoryFrames);
    WebServices sv;
    audio::Instrument* inst = new audio::Instrument;
    Ui* ui = nullptr;
    MemPresets presets;
    midi::SpscQueue<64> midiQ;
    uint8_t* frameArena = nullptr;
    gfx::Canvas* canvas = nullptr;
    uint64_t samples = 0;
    int libraryCount = 0;
    WebBankPack bankPack;
    audio::WaveBanks* cardBanks = new audio::WaveBanks;
    int16_t previewBanks[audio::kBanksPerSound] = {};   // the banks of the preset being browsed (as firmware/src/board/SampleFeed.cpp)
    int previewBankCount = 0;
    WebSamples pack;
    KitAlts alts;           // each factory kit's alternates, and those the lanes can scroll to now, built (as firmware/src/main.cpp)
    HotSet hot;
    int16_t lastHad[cap::kLanes] = {};   // (keepLanesSounding)
    // What is to be heard once its sample is here: a preset on a lane, or the sample itself. As on the board, the first note waits for the audio
    struct { int sample = -1, part = 0, preset = -1; } heardNext;
    uint32_t previewUntil = 0;   // wb_device_preview's end (0: none)
    Kit staged;             // the kit waiting for its bar line (app/KitSwap.h)

    Kit home;               // the player's own while the song plays on another
    Project otherSong;      // the song that waits for its bar line, then the one that left (app/SongSwap.h)

    Web() {
        tp.kit.staged = &staged;
        tp.songKit.home = &home;
        tp.song.other = &otherSong;
        sv.withKits();
        alts.init(new KitAltRow[cap::kKitAltRows], cap::kKitAltRows);
        hot.init(new HotSound[cap::kHotSet], cap::kHotSet);
        sv.hot = &hot;
    }

    uint32_t nowMs() const { return (uint32_t)(samples * 1000ull / (uint64_t)kSr) + 1000u; }

    // The banks the project and a preview play, as the board's main loop lists them
    int wantedBanks(int16_t ids[audio::kCardBanksWanted]) const {
        int n = audio::cardBanksOf(*pj, ids);
        for (int i = 0; i < previewBankCount; ++i) ids[n++] = previewBanks[i];
        return n;
    }
    // Puts those that have come in the store; one still on its way plays the built-in wave until it lands
    void loadBanks() {
        int16_t ids[audio::kCardBanksWanted];
        int n = 0;
        for (int i = 0, all = wantedBanks(ids); i < all; ++i) if (bankPack.have(ids[i])) ids[n++] = ids[i];
        for (int i = 0; i < n && !cardBanks->want(ids, n); ++i) {}
    }
    const Project* waiting = nullptr;   // the song that waits for its samples (songWaits)
    bool waitingReady() const {
        static SampleSet used;
        if (waiting) samplesUsed(*waiting, used, lib->count);
        for (int i = pack.first; waiting && i < pack.first + pack.count; ++i) if (used[i] && pack.onItsWay(i)) return false;
        return true;
    }
    // Every sample a Ground of the project or of the song that waits plays, and what waits to be heard, that is still to be fetched; returns how many
    int missingSamples(int* out, int most) const {
        static SampleSet used, next;
        samplesUsed(*pj, used, lib->count);
        if (waiting) { samplesUsed(*waiting, next, lib->count); used |= next; }
        if (heardNext.sample >= 0) used[heardNext.sample] = true;
        int n = 0;
        for (int i = pack.first; i < pack.first + pack.count && n < most; ++i) if (used[i] && pack.onItsWay(i)) out[n++] = i;
        return n;
    }
    void hearWaiting() {
        if (heardNext.sample < 0 || pack.onItsWay(heardNext.sample)) return;
        if (heardNext.preset >= 0) inst->previewPreset(heardNext.part, heardNext.preset);
        else inst->auditionSample(heardNext.sample);
        heardNext.sample = -1;
    }
};

void WebServices::throwSend(int lane, int slot, bool on) { W->inst->throwSend(lane, slot, on); }

void WebServices::previewPreset(int part, int preset) {
    if (!presetLoad(preset)) return;
    W->previewBankCount = cardBanksOfPreset(preset, W->previewBanks);
    W->loadBanks();
    W->heardNext = {sampleOfPreset(preset), part, preset};
    if (W->heardNext.sample < 0) W->inst->previewPreset(part, preset);
    else W->hearWaiting();
}

const HitRing* WebServices::hitRing() { return W->inst->hitRing(); }
void WebServices::slotOn(int slot, bool on) { W->inst->slotOn(slot, on); }
void WebServices::insertOn(int lane, bool on) { W->inst->insertOn(lane, on); }
void WebServices::stopAllSound() { W->inst->stopAllSound(); }

void WebServices::previewOver() {
    W->previewBankCount = 0;
    W->heardNext.sample = -1;
    W->inst->endTrial();
}

bool WebServices::exportStart(int kind, int song) {
    exported.done.clear();
    exported.total = 0;
    if (!exportScratch) exportScratch = new Project;
    if (!exporter) exporter = new audio::SongExport(*W->pj, W->tp, *W->inst, *W->lib, *exportScratch, exported);
    return exporter->start(kind, song);
}

bool WebServices::exportStep(ExportStatus& out) {
    for (int i = 0; i < 3; ++i) {
        if (exporter->step(out)) continue;
        if (out.result == EXPORT_DONE) ++exportsDone;
        return false;
    }
    return true;
}

// A take among the samples, under its number: a song names it "@REC0001", so the number is what must come back with it
bool WebServices::addTake(int number, const int16_t* frames, size_t n) {
    SampleLib& lib = *W->lib;
    if (lib.count >= kMaxSamples || !n) return false;
    kept.emplace_back(frames, frames + n);
    SampleItem& it = lib.items[lib.count];
    memset(&it, 0, sizeof(it));
    snprintf(it.name, sizeof(it.name), "REC%04d", number);
    it.cat = (uint8_t)lib.addCategory("REC");
    it.length = (uint32_t)kept.back().size();
    it.rate = (uint32_t)kSr;
    it.data = kept.back().data();
    takes[takeFile(number)] = &kept.back();
    if (number >= nextTake) nextTake = number + 1;
    ++lib.count;
    return true;
}

int WebServices::recKeep() {
    if (recorder.state() != audio::Recorder::Done) return -1;
    const int number = nextTake;
    if (!addTake(number, recorder.data(), recorder.frames())) return -1;
    changed.insert(takeFile(number));
    recorder.clear();
    return W->lib->count - 1;
}

bool WebServices::worldView(int slot, worlds::SlotView& out) { return W->inst && W->inst->worldView(slot, out); }
float WebServices::laneLevel(int lane) { return W->inst ? W->inst->laneLevel(lane) : 0.0f; }
const int16_t* WebServices::laneScope(int lane, int& head) { return W->inst ? W->inst->laneScope(lane, head) : nullptr; }
float WebServices::laneLoud(int lane) { return W->inst ? W->inst->laneLoud(lane) : 0.0f; }
MixNow WebServices::mixNow() { return W->inst ? W->inst->mixNow() : MixNow{}; }
float WebServices::listenOut(int lane, int point) { return W->inst ? W->inst->listenOut(lane, point) : 0.0f; }
MoverNow WebServices::moverNow(int lane, int i) { return W->inst ? W->inst->moverNow(lane, i) : MoverNow{}; }
float WebServices::slotLevel(int lane, int record, int k) { return W->inst ? W->inst->slotLevel(lane, record, k) : 0.0f; }
uint8_t WebServices::slotsResting(int lane) { return W->inst ? W->inst->slotsResting(lane) : 0; }
float WebServices::slotSweep(int lane, int record) { return W->inst ? W->inst->slotSweep(lane, record) : 0.5f; }
uint32_t WebServices::laneMs(int lane) { return W->inst ? W->inst->laneMs(lane) : 0; }
const audio::WaveBanks* WebServices::waveBanks() { return W->cardBanks; }
int WebServices::activeVoices(int part) { return W->inst ? W->inst->activeVoices(part) : 0; }
void WebServices::quiet() { stopAllSound(); }
void WebServices::auditionSample(int sample) {   // (as firmware/src/board/BoardServices.cpp does: a pack's sample is heard once it is here)
    W->heardNext = {sample, 0, -1};
    if (sample >= 0) W->hearWaiting();
}
void WebServices::songWaits(const Project* pj) { W->waiting = pj; }
bool WebServices::songReady() { return W->waitingReady(); }
void WebServices::auditionSlice(int sample, int slice) { W->inst->auditionSlice(sample, slice); }

void pushMidi(midi::Type t, int note, int vel) {
    midi::Event e;
    e.type = t;
    e.channel = 15;
    e.data1 = (uint8_t)note;
    e.data2 = (uint8_t)vel;
    W->midiQ.push(e);
}

}  // namespace

extern "C" {

// ---- start-up: the module, then the library (wb_preset_add per file, then wb_presets_ready)
EMSCRIPTEN_KEEPALIVE void wb_init() {
    if (W) return;
    W = new Web;
    makeDefaultProject(*W->pj);
    buildFactorySamples(*W->lib, W->factory.data(), W->factory.size());
    setSampleLib(W->lib);
    W->sv.lib = W->lib;   // (a song's file names its samples: their numbers change from one start to the next)
    W->sv.makeLine(*W->lib);
    presetsInit(new PresetInfo[kPresetCap], kPresetCap);
    W->ui = new Ui(*W->pj, W->tp, *W->lib, W->sv);
    static gfx::BackdropShelf shelf;
    loadBackdrops(shelf);
    views::setBackdrops(&shelf);
    W->inst->init(kSr, *W->pj, W->tp, *W->lib);
    W->inst->setClockMs([]() -> uint32_t { return W->nowMs(); });   // the sequencer stamps when a lane played (the layer LED flash)
    W->inst->setMidi(&W->midiQ, nullptr);
    W->inst->setLivePart(0);
    W->frameArena = (uint8_t*)aligned_alloc(8, 1 << 20);
    W->canvas = new gfx::Canvas(W->frameArena, 1 << 20);
}

EMSCRIPTEN_KEEPALIVE void wb_preset_add(const char* name, const uint8_t* data, int n) { W->presets.files[name].assign(data, data + n); }
EMSCRIPTEN_KEEPALIVE int wb_presets_ready() {
    const PresetOpen r = presetsOpen(W->presets);
    W->libraryCount = r.count;
    return r.count;
}
// PRISM's card banks: the index once (how many banks it lists; 0: not an index), then each bank wb_missing_banks names (1: taken)
EMSCRIPTEN_KEEPALIVE int wb_banks_index(const uint8_t* data, int n) {
    if (n < 0 || !W->bankPack.open(data, (size_t)n)) return 0;
    const int found = W->cardBanks->attach(&W->bankPack);
    if (found > 0) {
        W->inst->setBanks(W->cardBanks);
        setBankNames([](int id) { return W->cardBanks->name(id); });
    }
    return found;
}
EMSCRIPTEN_KEEPALIVE int wb_bank_add(int id, const uint8_t* data, int n) { return n >= 0 && W->bankPack.add(id, data, (size_t)n) ? 1 : 0; }

// The card's samples: the index once (how many it lists; 0: not an index), before a preset is loaded; then each sample wb_missing_samples names (1: taken;
// n 0: it could not be had, and is not asked for again)
EMSCRIPTEN_KEEPALIVE int wb_samples_index(const uint8_t* data, int n) { return n < 0 ? 0 : W->pack.open(*W->lib, data, (size_t)n); }
EMSCRIPTEN_KEEPALIVE int wb_missing_samples(int* out, int most) { return W->missingSamples(out, most); }
EMSCRIPTEN_KEEPALIVE int wb_sample_file(int i) { return i - W->pack.first; }   // its place in the index: the file's number
EMSCRIPTEN_KEEPALIVE int wb_sample_add(int i, const uint8_t* data, int n) { return n >= 0 && W->pack.add(i, data, (size_t)n) ? 1 : 0; }

// The card's kits: each .KIT file in the order of their names, once the samples' list is in (a kit names its samples), and ALTS.TXT. 1: taken
EMSCRIPTEN_KEEPALIVE int wb_kit_add(const uint8_t* data, int n) {
    struct : ByteSource {
        const uint8_t* at; size_t left;
        bool read(void* d, size_t k) override { if (k > left) return false; memcpy(d, at, k); at += k; left -= k; return true; }
    } file;
    file.at = data;
    file.left = n > 0 ? (size_t)n : 0;
    static Project scratch;
    Kit* kit = W->sv.kitBank.next();
    return kit && readKit(file, scratch, *kit, W->lib) && W->sv.kitBank.add() ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE int wb_kit_alts(const uint8_t* text, int n) { return n > 0 && W->alts.parse((const char*)text, (size_t)n) > 0 ? 1 : 0; }

// ---- what the player keeps (WebServices::changed): the page takes every file that changed, and gives them all back at the next start.
// Giving comes after the samples and the kits of the release and before wb_presets_ready, in this order: REC, PRS, KIT, the texts, SONG, WORK; then wb_keep_open.
static std::string gKeptName;
static std::vector<uint8_t> gKept;
// The next file that changed since the page last asked, or null; wb_kept_data and wb_kept_size are its bytes, none when it was deleted
EMSCRIPTEN_KEEPALIVE const char* wb_song_name() { return W->pj->name; }
EMSCRIPTEN_KEEPALIVE const char* wb_kept_next() {
    WebServices& sv = W->sv;
    std::set<std::string>& from = sv.changed.empty() ? W->presets.changed : sv.changed;
    if (from.empty()) return nullptr;
    gKeptName = *from.begin();
    from.erase(from.begin());
    gKept.clear();
    const std::string kind = gKeptName.substr(0, 4), rest = gKeptName.size() > 4 ? gKeptName.substr(4) : "";
    if (kind == "SONG") gKept = sv.card[atoi(rest.c_str())];
    else if (kind == "WORK") {   // the slot it came from and whether it was edited since, then the song
        gKept = {(uint8_t)sv.workAt.slot, (uint8_t)((uint16_t)sv.workAt.slot >> 8), (uint8_t)sv.workAt.edited, 0};
        gKept.insert(gKept.end(), sv.work.begin(), sv.work.end());
    } else if (kind == "PRS/") {
        const auto it = W->presets.files.find(rest);
        if (it != W->presets.files.end()) gKept = it->second;
    } else if (kind == "KIT/") {
        const int at = sv.kitBank.find(rest.c_str());
        if (at >= 0 && sv.kitBank.own(at)) {
            static std::vector<uint8_t> room(1 << 20);
            gKept.assign(room.begin(), room.begin() + encodeKit(sv.kitBank.at(at), room.data(), (uint32_t)room.size(), W->lib));
        }
    } else if (kind == "REC/") {
        const auto it = sv.takes.find(gKeptName);
        if (it != sv.takes.end()) gKept.assign((const uint8_t*)it->second->data(), (const uint8_t*)(it->second->data() + it->second->size()));
    } else {
        const std::string& text = gKeptName == "MIDI.TXT" ? sv.controllers : sv.finds;
        gKept.assign(text.begin(), text.end());
    }
    return gKeptName.c_str();
}
EMSCRIPTEN_KEEPALIVE const uint8_t* wb_kept_data() { return gKept.data(); }
EMSCRIPTEN_KEEPALIVE int wb_kept_size() { return (int)gKept.size(); }
// A file from the last time (n 0: one the player deleted). 1: taken. What this build can't read stays in the browser's storage as it is
EMSCRIPTEN_KEEPALIVE int wb_keep_give(const char* file, const uint8_t* data, int n) {
    WebServices& sv = W->sv;
    const std::string name = file, kind = name.substr(0, 4), rest = name.size() > 4 ? name.substr(4) : "";
    if (n < 0) return 0;
    if (kind == "SONG") {
        const int slot = atoi(rest.c_str());
        if (slot < 0 || slot >= kCardSlots) return 0;
        sv.card[slot].assign(data, data + n);
        return sv.unreadable(slot) ? 0 : 1;
    }
    if (kind == "WORK") {
        if (n < 4) return 0;
        sv.workAt = {(int16_t)(data[0] | data[1] << 8), data[2] != 0};
        sv.work.assign(data + 4, data + n);
        return 1;
    }
    if (kind == "PRS/") {
        if (n) W->presets.files[rest].assign(data, data + n);
        else W->presets.files.erase(rest);
        return 1;
    }
    if (kind == "KIT/") {
        static Project scratch;
        static Kit kit;
        const std::vector<uint8_t> bytes(data, data + n);
        MemSource from(bytes);
        int at = 0;
        return readKit(from, scratch, kit, W->lib) && sv.HostServices::keepKit(kit, at) == KitKept::Kept ? 1 : 0;
    }
    if (kind == "REC/") {
        std::vector<int16_t> frames((size_t)n / 2);
        memcpy(frames.data(), data, frames.size() * 2);
        return sv.kept.size() < 64 && sv.addTake(atoi(rest.c_str()), frames.data(), frames.size()) ? 1 : 0;
    }
    if (name != "MIDI.TXT" && name != "FINDS.TXT" && name != "KNOCK.TXT") return 0;
    (name == "MIDI.TXT" ? sv.controllers : name == "FINDS.TXT" ? sv.finds : sv.knock).assign((const char*)data, (size_t)n);
    return 1;
}
// The song the board starts with when its card keeps none (firmware/src/main.cpp)
static void openDemo() {
    makeDemo(*W->pj);
    W->ui->startedOn({kDemoRow, false});
}
// Everything has been given and the presets are read: the page opens on the song as it was left, as the board does at power-on; with none, on DEMO. 1: as it was left
EMSCRIPTEN_KEEPALIVE int wb_keep_open() {
    W->ui->readControllers();
    if (W->sv.work.empty()) {
        openDemo();   // a first visit: Folly's own song is not work to keep until something changes
        W->sv.HostServices::keepWork(W->ui->clean(), {(int16_t)W->ui->loadedSlot(), W->ui->edited()});
        return 0;
    }
    MemSource from(W->sv.work);
    int missing = 0;
    if (!readProject(from, W->sv.scratch, *W->pj, W->lib, &missing)) { openDemo(); W->ui->say(Toast::FileUnreadable); return 0; }
    W->ui->startedOn(W->sv.workAt);
    if (missing) W->ui->say(Toast::SamplesMissing, missing);
    else W->ui->say(Toast::Resumed, W->pj->name);
    return 1;
}
// The page is being hidden or closed: the song as it is now, without the wait a card needs
EMSCRIPTEN_KEEPALIVE void wb_keep_now() {
    if (W->ui->exporting()) return;
    W->sv.keepWork(W->ui->clean(), {(int16_t)W->ui->loadedSlot(), W->ui->edited()});
}

// ---- the library
EMSCRIPTEN_KEEPALIVE int wb_preset_count() { return presetCount(); }
EMSCRIPTEN_KEEPALIVE int wb_preset_id(int k) { return presetIdAt(k); }
EMSCRIPTEN_KEEPALIVE const char* wb_preset_name(int id) { return presetName(id); }
EMSCRIPTEN_KEEPALIVE int wb_preset_role(int id) { return presetRole(id); }
EMSCRIPTEN_KEEPALIVE const char* wb_preset_engine(int id) { return engineName(presetEngine(id)); }
EMSCRIPTEN_KEEPALIVE int wb_preset_voices(int id) { return presetVoices(id); }
EMSCRIPTEN_KEEPALIVE const char* wb_role_name(int r) { return roleDesc((uint8_t)r).name; }
EMSCRIPTEN_KEEPALIVE void wb_preset_banks(int id, int* out) {
    int16_t ids[audio::kBanksPerSound];
    const int n = cardBanksOfPreset(id, ids);
    for (int i = 0; i < audio::kBanksPerSound; ++i) out[i] = i < n ? ids[i] : -1;
}

// Puts the preset on part A as the panel's BROWSE does: its sound, voices and effects.
EMSCRIPTEN_KEEPALIVE int wb_load_preset(int id) {
    if (W->ui->exporting()) return 0;
    if (!presetLoad(id)) return 0;
    if (!W->ui->debugLoadPreset(0, id)) return 0;
    return 1;
}
// A preset on the first lane, as SOUNDS plays it; the lane has its own sound back after a while (nobody leaves a page here)
EMSCRIPTEN_KEEPALIVE void wb_device_preview(int id) {
    if (W->ui->exporting()) return;
    W->sv.previewPreset(0, id);
    W->previewUntil = W->nowMs() + 4000;
}

// ---- engine and sound
EMSCRIPTEN_KEEPALIVE void wb_set_engine(int) {}   // (one engine now: the board's)
// the effect-model A/B (bench page): slot 0 = the delay (fx/FxDelay.h kDelayModels), 1 = the reverb (fx/FxReverb.h kReverbModels). Not in the project yet: X10 gives MODEL a page and a place in the file
EMSCRIPTEN_KEEPALIVE void wb_fx_model(int slot, int model) {
    if (slot == 0) W->inst->effects().setDelayModel(model);
    else if (slot == 1) W->inst->effects().setReverbModel(model);
}
EMSCRIPTEN_KEEPALIVE int wb_engine() { return 1; }   // the board's engine (the page's old A/B: 1 was the lean voice)
EMSCRIPTEN_KEEPALIVE int wb_exporting() { return W->ui->exporting() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE void wb_note_on(int note, int vel) { if (W->ui->exporting()) return; pushMidi(midi::Type::NoteOn, note, vel); }
EMSCRIPTEN_KEEPALIVE void wb_note_off(int note) { if (W->ui->exporting()) return; pushMidi(midi::Type::NoteOff, note, 0); }
EMSCRIPTEN_KEEPALIVE void wb_all_off() { if (!W->ui->exporting()) W->inst->stopAllSound(); }
EMSCRIPTEN_KEEPALIVE void wb_master(int v) { if (W->ui->exporting()) return; W->pj->master = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }
EMSCRIPTEN_KEEPALIVE float wb_peak(int ch) { const float a = W->inst->peak(ch), b = W->sv.monitorPeak[ch & 1]; return a > b ? a : b; }
EMSCRIPTEN_KEEPALIVE void wb_clear_peaks() { W->inst->clearPeaks(); W->sv.monitorPeak[0] = W->sv.monitorPeak[1] = 0.0f; }
EMSCRIPTEN_KEEPALIVE int wb_voices() { int n = 0; for (int p = 0; p < kSounds; ++p) n += W->inst->activeVoices(p); return n; }

// ---- the panel
EMSCRIPTEN_KEEPALIVE void wb_key(int k, int down) { if (k < 0 || k >= (int)Key::Count) return; down ? W->ui->keyDown((Key)k) : W->ui->keyUp((Key)k); }
EMSCRIPTEN_KEEPALIVE void wb_layer(int i, int down) { if (i < 0 || i >= kLanes) return; down ? W->ui->layerDown(i) : W->ui->layerUp(i); }
// What the panel's knobs show: where each value sits between its limits, 0..1, or below 0 when it has none (an action, say)
EMSCRIPTEN_KEEPALIVE void wb_knob_places(float* out) {
    for (int i = 0; i < 8; ++i) out[i] = W->ui->knobPlace(i);
}
// A knob dragged to a place on its travel. The firmware only knows detents, so it turns one at a time until the value gets there or stops moving: that keeps
// everything a turn does (locks, undo, the cost ladder), and the firmware's own limits are the knob's stops. A value stays until the pointer is nearer the next one: going
// on to the first value past the pointer would flip a short list between two values at every pixel of a drag, and each flip does what a turn does.
EMSCRIPTEN_KEEPALIVE void wb_knob_to(int enc, float target) {
    if (W->ui->exporting()) return;
    constexpr int kMostDetents = 1024;
    if (enc < 0 || enc >= 8) return;
    float stop = 0.0f;
    float was = W->ui->knobPlace(enc, &stop);
    const float near = stop * 0.5f;
    if (was < 0.0f || fabsf(target - was) <= near) return;
    const int dir = target > was ? 1 : -1;
    for (int n = 0; n < kMostDetents; ++n) {
        W->ui->turn(enc, dir);
        const float now = W->ui->knobPlace(enc);
        if (now < 0.0f || now == was || (dir > 0 ? now >= target - near : now <= target + near)) return;
        was = now;
    }
}
// The computer keyboard's piano in the tracker (panel.js): the note goes on the cursor's step by the firmware's own road, OK on an empty step and then the NOTE knob, a detent at a
// time, so that IN SCALE, the limit and undo are what they are on the panel. `offset`: from the lane's root.
EMSCRIPTEN_KEEPALIVE void wb_tracker_note(int offset) {
    if (W->ui->exporting()) return;
    Ui& ui = *W->ui;
    if (!ui.tracker()) return;
    if (!stepPlays(ui.pattern(), ui.sel(), ui.cursor(), false)) { ui.keyDown(Key::Ok); ui.keyUp(Key::Ok); }
    for (int n = 0, was = ui.trackerNote(); n < 48 && was != offset; ++n) {
        const int dir = offset > was ? 1 : -1;
        ui.turn(4, dir);
        const int now = ui.trackerNote();
        if (now == was || (now - offset) * dir > 0) break;   // the limit, or IN SCALE has gone by a note outside the scale
        was = now;
    }
}
EMSCRIPTEN_KEEPALIVE void wb_turn(int enc, int detents) { W->ui->handTurn(enc, detents < -64 ? -64 : detents > 64 ? 64 : detents); }
EMSCRIPTEN_KEEPALIVE uint32_t wb_revision() { return W->ui->revision(); }
static uint16_t glass[gfx::kWidth * gfx::kHeight];   // what the screen shows: a frame may open only in part (gfx::Canvas::open)
static void toRgba(uint8_t* rgba) {
    for (int i = 0; i < gfx::kWidth * gfx::kHeight; ++i) {
        const uint16_t p = glass[i];
        uint8_t* d = rgba + (size_t)i * 4;
        d[0] = (uint8_t)(((p >> 11) & 31) * 255 / 31);
        d[1] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
        d[2] = (uint8_t)((p & 31) * 255 / 31);
        d[3] = 255;
    }
}
// The screen as RGBA (960 x 540 x 4 bytes)
EMSCRIPTEN_KEEPALIVE void wb_frame(uint8_t* rgba) {
    W->ui->settle();   // (as the board does before each frame)
    gfx::drawScreen(*W->canvas, *W->ui);
    constexpr int kRows = 24;
    for (int y0 = 0; y0 < gfx::kHeight; y0 += kRows)
        W->canvas->raster(glass + (size_t)y0 * gfx::kWidth, y0, gfx::kHeight - y0 < kRows ? gfx::kHeight - y0 : kRows, W->canvas->openFrom(), W->canvas->openTo());
    toRgba(rgba);
}

// The lights, as the board lights them (app/LedRules.h, the same rules): bits 0..9 the lane keys, bits 16..27 the right bar (the bar clock).
// The left bar, the master peak, the page draws from the peaks it is sent. `ms` is unused: blinks and hits are on the firmware's clock.
EMSCRIPTEN_KEEPALIVE uint32_t wb_layer_leds(uint32_t) {
    const leds::LedView v = leds::ledView(*W->ui, W->nowMs());
    return leds::laneKeys(v) | (uint32_t)leds::rightBar(v) << 16;
}

// The firmware's own state for the page and web/test. The values and their order are WebState.def's (engine-worker.js and web/test
// read web-state.js, made from it); each is set here by its name.
EMSCRIPTEN_KEEPALIVE void wb_state(int32_t* out) {
    Ui& ui = *W->ui;
    const Project& pj = *W->pj;
    const Transport& tp = ui.transport();
    const Ground& g = ui.pattern();
    const int pi = ui.part();   // = the selected lane (a lane owns its sound since v10)
    const web::SoundView snd = web::soundView(pj, ui, pi);
    const web::HeadView head = web::headView(g, pi);
    const web::StepView st = web::stepView(ui, g, pi, ui.cursor());
    uint32_t muted = 0;
    for (int i = 0; i < kLanes; ++i) if (pj.sounds[i].mute) muted |= 1u << i;
    int32_t v[WS_COUNT] = {};
    v[WS_mode] = (int32_t)ui.mode();
    v[WS_part] = pi;
    v[WS_lane] = ui.sel();
    v[WS_page] = ui.page();
    v[WS_playing] = tp.playing ? 1 : 0;
    v[WS_step] = tp.shownStep;
    v[WS_pattern] = tp.pat;
    v[WS_shift] = ui.shift() ? 1 : 0;
    v[WS_fxView] = ui.place() == Place::Fx ? 1 + ui.face() : 0;   // FX: 1 + the lane's place on show
    v[WS_stepPage] = ui.stepPage();
    v[WS_cursor] = ui.cursor();
    v[WS_browseCat] = ui.browseCat();
    v[WS_browseIdx] = ui.browseIdx();
    v[WS_steps] = (int32_t)head.steps;
    v[WS_muted] = (int32_t)muted;
    v[WS_cutoff] = snd.cutoff;
    v[WS_level] = snd.level;   // 0.1 dB since v10
    v[WS_length] = head.len;
    v[WS_euclid] = head.euclid;
    v[WS_hits] = head.hits;
    for (int i = 0; i < kLanes; ++i) {   // the sound each lane owns
        const web::SoundView s = web::soundView(pj, ui, i);
        v[WS_preset + i] = s.preset;
        v[WS_soundLevel + i] = s.level;
        v[WS_voices + i] = s.voices;
    }
    for (int i = 0; i < kSendsUsed; ++i) v[WS_sends + i] = snd.send[i];
    v[WS_master] = pj.master;
    v[WS_bpm] = bpmOf(pj, ui.pattern());   // the tempo heard: the Ground's own, or the project's
    v[WS_lockOpen] = ui.lockOpen() ? 1 : 0;
    v[WS_lockStep] = ui.lockIdx();
    v[WS_locks] = st.locks;
    v[WS_note] = st.note;
    v[WS_velocity] = st.vel;
    v[WS_gate] = st.gate;
    v[WS_mixView] = ui.mixSub();
    v[WS_stepView] = ui.stepSub();
    v[WS_amp] = snd.amp;
    if (ui.mode() == Mode::Sound) for (int i = 0; i < 8; ++i) v[WS_knob + i] = ui.shownValue(ui.page(), i);
    v[WS_lanePart] = pi;
    v[WS_sample] = snd.sample;
    // the lane's sample, cut and looped: what the SLICE and LOOP pages have really done
    v[WS_sliceCount] = web::sliceCount(pj, snd);
    v[WS_sliceEdit] = ui.sliceEdit() ? 1 : 0;
    v[WS_sliceSel] = ui.sliceSel();
    v[WS_prob] = st.prob;
    v[WS_stepSlice] = st.slice;
    v[WS_loopFound] = web::loopFound(pj, *W->lib, pi, snd) ? 1 : 0;
    v[WS_row] = ui.trackerRow();
    v[WS_popover] = ui.popover() ? 1 : 0;
    v[WS_chordType] = st.chord;
    v[WS_root] = head.root;
    v[WS_laneSampler] = snd.sampler ? 1 : 0;
    const RecSettings& rs = ui.recSettings();
    v[WS_rec] = (int32_t)W->sv.recorder.state();
    v[WS_recSource] = rs.source;
    v[WS_recGain] = rs.gain;
    v[WS_recAuto] = rs.autoCapture;
    v[WS_recMonitor] = rs.monitor;
    v[WS_recStop] = rs.stop;
    SlotInfo si;
    v[WS_slot] = ui.slot();
    v[WS_loaded] = ui.loadedSlot();
    v[WS_slotUsed] = ui.slot() >= 0 && ui.slotInfo(ui.slot(), si) ? 1 : 0;
    v[WS_deleteAsked] = ui.deleteAsked();
    v[WS_projSub] = ui.projSub();
    v[WS_exportsDone] = W->sv.exportsDone;
    v[WS_exportKind] = ui.exportKind();
    memcpy(out, v, sizeof(v));
}

// The card banks for the page to fetch: those a sound or a preview plays, that the pack has and that have not come. Up to wb_banks_most() ids; returns how many.
EMSCRIPTEN_KEEPALIVE int wb_banks_most() { return audio::kCardBanksWanted; }
EMSCRIPTEN_KEEPALIVE int wb_missing_banks(int* out) {
    int16_t ids[audio::kCardBanksWanted];
    int k = 0;
    for (int i = 0, n = W->wantedBanks(ids); i < n; ++i) if (W->cardBanks->has(ids[i]) && !W->bankPack.have(ids[i])) out[k++] = ids[i];
    return k;
}

// ---- what EXPORT made, for the page to hand to the browser; wb_export_clear when it has them
EMSCRIPTEN_KEEPALIVE int wb_export_count() { return W->ui->exporting() ? 0 : (int)W->sv.exported.done.size(); }
EMSCRIPTEN_KEEPALIVE const char* wb_export_name(int i) { return W->sv.exported.done[(size_t)i].name.c_str(); }
EMSCRIPTEN_KEEPALIVE int wb_export_size(int i) { return (int)W->sv.exported.done[(size_t)i].bytes.size(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* wb_export_data(int i) { return W->sv.exported.done[(size_t)i].bytes.data(); }
EMSCRIPTEN_KEEPALIVE void wb_export_clear() { W->sv.exported.done.clear(); }

// ---- audio: `frames` (a multiple of 32) into left/right
EMSCRIPTEN_KEEPALIVE void wb_render(float* left, float* right, int frames) {
    Web& w = *W;
    w.sv.now = w.nowMs();
    w.ui->tick();
    if (w.previewUntil && (int32_t)(w.nowMs() - w.previewUntil) >= 0) { w.previewUntil = 0; w.sv.previewOver(); }
    w.loadBanks();
    w.hearWaiting();
    w.hot.step(*w.pj, w.alts);
    keepLanesSounding(*w.pj, *w.lib, w.lastHad);
    if (w.ui->exporting()) {   // the instrument is taken: silence, and the clock goes on
        memset(left, 0, sizeof(float) * (size_t)frames);
        memset(right, 0, sizeof(float) * (size_t)frames);
        w.samples += (uint64_t)frames;
        return;
    }
    for (int off = 0; off < frames; off += kBlock) {
        w.inst->beginBlock();
        w.inst->render(left + off, right + off, kBlock);
        w.sv.listen(left + off, right + off, kBlock);
        w.samples += kBlock;
    }
}

// ---- the scripted play-through (architecture-contracts.md 4b): a tests/play script's text in, its report out (the hit list and screen hashes that
// tests/play/golden holds). A run of its own: it does not touch the instrument the page is playing. The text stays valid until the next call.
EMSCRIPTEN_KEEPALIVE const char* wb_play(const char* script) {
    static std::string out;
    out = play::playText(script ? script : "", "page");
    return out.c_str();
}

}  // extern "C"
