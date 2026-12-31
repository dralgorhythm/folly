#pragma once
// app::Services for the host: a settable clock, a fixed random source and an in-memory SD card
#include <math.h>
#include <stdlib.h>

#include <strings.h>

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/capacity/Kits.h"
#include "SaveTo.h"
#include "app/Transport.h"
#include "app/PhraseBank.h"
#include "app/HotSet.h"
#include "app/ProjectFile.h"
#include "app/Sequencer.h"
#include "app/Services.h"
#include "HeapSeal.h"
#include "app/Toasts.h"

struct MemSink : app::ByteSink {
    std::vector<uint8_t> bytes;
    bool write(const void* d, size_t n) override {
        bytes.insert(bytes.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        return true;
    }
};
struct MemSource : app::ByteSource {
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

// Who: 0 nobody, 1 the MIDI clock, 2 the SYNC socket's pulses (app/Wires.h)
inline void leader(app::Transport& tp, int who) {
    tp.wires.set(app::Wire::ClockIn, who == 1);
    tp.wires.set(app::Wire::PulsesIn, who == 2);
}

class HostServices : public app::Services {
   public:
    uint32_t now = 1000;
    uint32_t seed = 12345;
    std::vector<uint8_t> card[app::kCardSlots];
    bool deleteFails = false, saveFails = false, fellBack = false, pulled = false, readFails = false;
    int peekMissing = 0, slotReads = 0;
    bool exportRefuses = false;
    int exportCalls = 0, exportCancels = 0, exportKind = -1, exportSong = -1, exportPercent = 0,
        exportResult = app::EXPORT_RUNNING, exportMissing = 0;
    std::vector<int> auditions;
    std::vector<int> sliceAuditions;
    struct Preview {
        int part, preset;
    };
    std::vector<Preview> previews;
    int previewsOver = 0;
    int tries = 0;
    app::Sound tried{};
    float load = 0.0f;
    int level = 0;
    int active[app::kSounds] = {};
    bool autoDeg = true;
    int stops = 0;
    app::Project scratch;
    app::SampleLib* lib = nullptr;
    const app::HotSet* hot = nullptr;   // role scroll's alternates
    const app::HotSet* hotSet() const override { return hot; }
    bool dims = false;   // as the board: a screen and key lights that can be dimmed, headphones with a level
    app::Brightness light;
    const app::Brightness* brightness() override { return dims ? &light : nullptr; }
    void setBrightness(const app::Brightness& b) override { light = b; }
    bool hasPhones() const override { return dims; }
    const app::HitRing* ring = nullptr;
    const app::HitRing* hitRing() override { return ring; }
    const audio::Strip* heard = nullptr;
    const audio::Strip* strip() override { return heard; }
    app::Sequencer* seq = nullptr;   // for worldView (null: none)
    float listenNow[cap::kListenPoints] = {};
    float laneNow[app::kSounds] = {};
    float laneLevel(int lane) override { return laneNow[lane]; }
    float laneLoud(int lane) override { return laneNow[lane]; }
    // a note and its overtones, higher from lane to lane, as loud as laneNow; kSounds: all of them
    const int16_t* laneScope(int lane, int& head) override {
        constexpr int kSamples = 2048;
        static float tone[app::kSounds][kSamples];
        static int16_t ring[kSamples];
        static bool made = false;
        for (int l = 0; !made && l < app::kSounds; ++l)
            for (int i = 0; i < kSamples; ++i)
                for (int k = 1; k <= 24; ++k)
                    tone[l][i] += 9000.0f *
                        sinf(6.2831853f *
                             fmodf(55.0f * powf(2.0f, 0.4f * (float)l) * (float)(k * i) / 22050.0f, 1.0f)) /
                        (float)k;
        made = true;
        for (int i = 0; i < kSamples; ++i) {
            float v = 0.0f;
            for (int l = 0; l < app::kSounds; ++l)
                if (l == lane || lane == app::kSounds) v += tone[l][i] * laneNow[l];
            ring[i] = (int16_t)(v < -32768.0f ? -32768.0f : v > 32767.0f ? 32767.0f : v);
        }
        head = 0;
        return ring;
    }
    float listenOut(int, int point) override {
        return point >= 0 && point < cap::kListenPoints ? listenNow[point] : 0.0f;
    }
    app::MoverNow moverNows[cap::kMovers];
    app::MoverNow moverNow(int, int i) override { return moverNows[i]; }
    float sweepNow = 0.5f;   // PHASER's sweep
    float levelNow = 0.0f;   // RESONATOR's strings
    std::array<float, 20> levelsNow = {};   // over that, for an effect whose levels differ
    float slotLevel(int, int, int k) override { return levelNow + levelsNow[(size_t)k % levelsNow.size()]; }
    float slotSweep(int, int) override { return sweepNow; }
    uint8_t restingNow[cap::kLanes] = {};   // a bit a record the load control holds off
    uint8_t slotsResting(int lane) override { return restingNow[lane]; }
    bool worldView(int slot, worlds::SlotView& out) override {
        if (!seq || slot < 0 || slot >= cap::kWorldSlots) return false;
        seq->worldView(slot, out);
        return true;
    }

    uint32_t nowMs() override { return now; }
    uint32_t random() override {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    }
    void auditionSample(int s) override {
        const HeapOpen own;
        auditions.push_back(s);
    }
    struct Trial {
        int part, sample, preset;
    };
    std::vector<Trial> trials;   // samples tried on a lane
    void trySample(int part, int s, int preset) override {
        const HeapOpen own;
        trials.push_back({part, s, preset});
    }
    app::Toast auditionWhy = app::Toast::None;
    app::Toast auditionProblem() override { return auditionWhy; }
    void auditionSlice(int s, int k) override {
        const HeapOpen own;
        sliceAuditions.push_back(k);
    }
    bool recOn = false, recListening = false, recRoom = true;
    app::RecSettings recAsked;
    app::RecFrom recFrom = app::REC_LINE;
    app::RecStatus recNow;
    int recNext = 3, recDrops = 0, recKeeps = 0;
    bool recAvailable() override { return recOn; }
    void recListen(const app::RecSettings& s, app::RecFrom from, bool on) override {
        recAsked = s;
        recFrom = from;
        recListening = on;
    }
    bool recStart(const app::RecSettings& s, app::RecFrom from) override {
        if (!recRoom) return false;
        recAsked = s;
        recFrom = from;
        recNow.state = s.autoCapture || s.need ? app::REC_ARMED : app::REC_TAKING;
        recNow.bars = s.need ? app::kRecBars[s.bars] : 0;
        recNow.frames = 0;
        recNow.capacity = 441000;
        return true;
    }
    int recPast = 0;   // bars LINE IN heard before
    bool recHasLast(const app::RecSettings&) override { return recPast > 0; }
    bool recLast(const app::RecSettings& s) override {
        const int asked = app::kRecBars[s.bars], n = asked && asked < recPast ? asked : recPast;
        recNow.state = app::REC_DONE;
        recNow.took = (uint8_t)recPast;
        recWindow(recPast - n, n);
        return true;
    }
    void recWindow(int from, int bars) override {
        recNow.from = (uint8_t)from;
        recNow.bars = (uint8_t)bars;
    }
    void recStop() override { recNow.state = recNow.state == app::REC_ARMED ? app::REC_IDLE : app::REC_DONE; }
    void recStatus(app::RecStatus& o) override { o = recNow; }
    int recKeep(const char*) override {
        if (recNow.state != app::REC_DONE) return -1;
        recNow.state = app::REC_IDLE;
        ++recKeeps;
        return recNext;
    }
    void recDiscard() override {
        recNow.state = app::REC_IDLE;
        ++recDrops;
    }
    // null: the factory's; chordPhrase() is a bank of one, a chord part from a MIDI file
    const app::PhraseBank* bank = nullptr;
    const app::PhraseBank* phrases() const override { return bank; }
    std::string controllers;   // MY FOLLY/MIDI.TXT
    std::string finds;   // MY FOLLY/FINDS.TXT
    std::string cables;   // MY FOLLY/CABLES.TXT
    int cableWrites = 0;
    std::string knock, newKnock;   // MY FOLLY/KNOCK.TXT, FOLLY/KNOCK.TXT
    int controllerWrites = 0, findsWrites = 0, knockWrites = 0;
    bool readText(app::CardText which, char* text, size_t cap, bool shipped) override {
        const std::string& from = which == app::CardText::Controllers ? controllers
            : which == app::CardText::Finds                           ? finds
            : which == app::CardText::Cables                          ? cables
            : shipped                                                 ? newKnock
                                                                      : knock;
        if (from.empty() || from.size() >= cap) return false;
        memcpy(text, from.c_str(), from.size() + 1);
        return true;
    }
    bool writeText(app::CardText which, const char* text, size_t n) override {
        const HeapOpen own;
        (which == app::CardText::Controllers  ? controllers
             : which == app::CardText::Finds  ? finds
             : which == app::CardText::Cables ? cables
                                              : knock)
            .assign(text, n);
        ++(which == app::CardText::Controllers  ? controllerWrites
               : which == app::CardText::Finds  ? findsWrites
               : which == app::CardText::Cables ? cableWrites
                                                : knockWrites);
        return true;
    }
    static const app::PhraseBank& chordPhrase() {
        static app::PhraseBank b;
        static app::Phrase store;
        static app::PhraseChords chords;
        if (b.count()) return b;
        app::Phrase ph{};
        ph.id = 1000;
        ph.kind = (uint8_t)app::Role::Chord;
        ph.len = 16;
        memcpy(ph.name, "NIGHT BUS", 9);
        for (int i = 0; i < ph.len; ++i) {
            app::freshStep(ph.steps[i], 16);
            if (i % 4 == 0) app::setStepOn(ph.steps[i], true);
        }
        app::PhraseChords c{};
        c.length = 4;
        c.rate = 2;
        c.slots[1] = {3, app::kSlotBorrow};
        c.slots[2].degree = 5;
        c.slots[3].degree = 6;
        b.init(&store, 1, &chords);
        b.add(ph, &c);
        return b;
    }
    void previewPreset(int part, int preset) override {
        const HeapOpen own;
        previews.push_back({part, preset});
    }
    void trySound(int, const app::Sound& so, const app::FxSettings&) override {
        ++tries;
        tried = so;
    }
    void previewOver() override { ++previewsOver; }
    bool slotInfo(int slot, app::SlotInfo& out) override {
        ++slotReads;
        out.unread = pulled;
        if (pulled || card[slot].empty()) return false;
        MemSource src(card[slot]);
        app::ProjectHeader h;
        if (!app::readHeader(src, h)) return false;
        app::headerInfo(h, out);
        out.save = saveOf(slot);
        out.before = !before[slot].empty();
        return true;
    }
    bool cardChecks = false;   // the card is still looked through
    bool checking() override { return cardChecks && !pulled; }
    int notOurs = -1;   // a slot with another firmware's file in it
    bool saveSlot(int slot, const app::Project& pj) override {
        if (slot == notOurs) cardFault = app::Toast::SlotNotOurs;
        if (saveFails || pulled || slot == notOurs) return false;
        cardFault = app::Toast::None;
        const HeapOpen own;
        MemSink sink;
        if (!app::writeProject(pj, sink, lib)) return false;
        if (!card[slot].empty()) {
            left[slot].clear();   // what the save before was left with is nobody's
            before[slot] = card[slot];
        }
        card[slot] = sink.bytes;
        return true;
    }
    std::vector<uint8_t> before[app::kCardSlots];
    bool slotBefore(int slot, app::SlotInfo& out) override {
        app::ProjectHeader h;
        MemSource src(before[slot]);
        if (pulled || !app::readHeader(src, h)) return false;
        app::headerInfo(h, out);
        return true;
    }
    const app::Project* peekBefore(int slot, int& missing) override {
        if (pulled || readFails || before[slot].empty()) return nullptr;
        const HeapOpen own;
        MemSource src(before[slot]);
        packRest();
        return app::readProject(src, scratch, scratch, lib, &missing) ? &scratch : nullptr;
    }
    // Beside its slot: four bytes for the save a changed song was made from, then the song (Card::beginLeft). leftLate
    // holds it up
    std::vector<uint8_t> left[app::kCardSlots];
    bool leftLate = false;
    int leftWrites = 0;
    uint32_t saveOf(int slot) const { return core::crc32(card[slot].data(), card[slot].size()) | 1; }
    bool forgetLeft(int slot) override {
        if (pulled || saveFails) return false;
        left[slot].clear();
        return true;
    }
    bool slotHas(int slot, const app::Project& pj) override {
        const HeapOpen own;
        MemSink sink;
        return !pulled && app::writeProject(pj, sink, lib) && card[slot] == sink.bytes;
    }
    bool leftOpened = false;
    bool leftFresh = false;   // it goes to the slot itself, which is empty
    void keepLeft(int slot, const app::Project& pj, bool fresh, bool opened) override {
        const HeapOpen own;
        MemSink sink;
        leftTo = slot;
        leftFresh = fresh;
        leftOpened = opened;
        leftBytes.clear();
        leftHow = app::Left::Failed;
        if (pulled || card[slot].empty() != fresh || slot == notOurs || !app::writeProject(pj, sink, lib)) return;
        const uint32_t of = saveOf(slot);
        for (int i = 0; i < 4 && !fresh; ++i) leftBytes.push_back((uint8_t)(of >> 8 * i));
        leftBytes.insert(leftBytes.end(), sink.bytes.begin(), sink.bytes.end());
        leftHow = app::Left::OnItsWay;
        if (&pj == leftFrom && leftEvery) {
            leftRoom.assign(sink.bytes.size() + 4096, 0);
            leftPack = app::ProjectPack(leftRoom.data(), (uint32_t)leftRoom.size());
            leftMoment = sink.bytes;
            leftPacking = true;
        } else if (!leftLate) storeLeft();
    }
    // `leftFrom` (Transport::song.other) goes a part in `leftEvery` passes; 0: at once. leftTorn: songs not all of one
    // moment
    const app::Project* leftFrom = nullptr;
    int leftEvery = 0, leftPass = 0, leftPacked = 0, leftTorn = 0;
    bool leftPacking = false;
    app::ProjectPack leftPack;
    std::vector<uint8_t> leftRoom, leftMoment;
    bool leftSome() {
        if (!leftPacking || app::packMore(leftPack, *leftFrom, lib)) return leftPacking;
        ++leftPacked;
        if (leftPack.bytes() != leftMoment.size() || memcmp(leftRoom.data(), leftMoment.data(), leftMoment.size()) != 0)
            ++leftTorn;
        return leftPacking = false;
    }
    void leftCopied() override {
        while (leftSome()) {}
    }
    bool keeping = false;
    bool keepGoes() override { return keeping; }
    app::Left leftEnds(bool now) override {
        const HeapOpen own;
        if (now) leftCopied();
        else if (leftPacking && (++leftPass % leftEvery || leftSome())) return leftHow;
        if (leftHow == app::Left::OnItsWay && (now || !leftLate)) storeLeft();
        return leftHow;
    }
    // the save before, only listened to: the card has it
    bool isBefore(int slot) const {
        return !before[slot].empty() && leftBytes.size() == before[slot].size() + 4 &&
            !memcmp(leftBytes.data() + 4, before[slot].data(), before[slot].size());
    }
    virtual void storeLeft() {
        const HeapOpen own;
        std::vector<uint8_t>& to = leftFresh ? card[leftTo] : left[leftTo];
        leftHow = pulled || saveFails                                           ? app::Left::Failed
            : to == leftBytes || (!leftFresh && leftOpened && isBefore(leftTo)) ? app::Left::Same
                                                                                : app::Left::Kept;
        if (leftHow != app::Left::Kept) return;
        to = leftBytes;
        if (leftFresh) left[leftTo].clear();
        ++leftWrites;
    }
    std::vector<int> tells;   // slots whose details were asked
    app::SongTold songTells(int slot, bool ofLeft) override {
        {
            const HeapOpen own;
            tells.push_back(slot);
        }
        const std::vector<uint8_t>& from = ofLeft ? left[slot] : card[slot];
        static const app::SampleLib none{};
        if (pulled || from.empty()) return {};
        MemSource src(from);
        src.pos = ofLeft ? 4 : 0;
        return app::songTells(src, lib ? *lib : none);
    }
    bool hasLeft(int slot, uint32_t save) override {
        const std::vector<uint8_t>& l = left[slot];
        if (pulled || l.size() < 4 || card[slot].empty()) return false;
        return ((uint32_t)l[0] | (uint32_t)l[1] << 8 | (uint32_t)l[2] << 16 | (uint32_t)l[3] << 24) == save;
    }
    const app::Project* peekLeft(int slot, int& missing) override {
        if (pulled || readFails || !hasLeft(slot, saveOf(slot))) return nullptr;
        const HeapOpen own;
        const std::vector<uint8_t> song(left[slot].begin() + 4, left[slot].end());
        MemSource src(song);
        packRest();
        return app::readProject(src, scratch, scratch, lib, &missing) ? &scratch : nullptr;
    }
    int leftTo = 0;
    app::Left leftHow = app::Left::Failed;
    std::vector<uint8_t> leftBytes;
    std::vector<uint8_t> work;
    app::WorkPlace workAt;
    int keeps = 0;
    // The card as folders and files: the library's own, under FOLLY/SAMPLES, and what a test adds (a path that ends in
    // "/": an empty folder)
    std::vector<std::string> moreFiles;
    int64_t cardLeft = -1;
    uint32_t cardStarts = 1;
    std::string folderAt;
    bool folderOpen = false;
    template <class F>
    void eachFile(F f) {
        for (int i = 0; lib && i < lib->count; ++i)
            if (lib->items[i].path && lib->items[i].path[0] != '/' && !lib->items[i].gone)
                f("FOLLY/SAMPLES/" + std::string(lib->items[i].path));
        for (const std::string& s : moreFiles) f(s);
    }
    uint32_t cardNow() override { return pulled ? 0 : cardStarts; }
    bool openFolder(const char* path) override {
        const HeapOpen own;
        folderOpen = false;
        if (!path || pulled) return false;
        folderAt = path;
        if (*path) folderAt += '/';
        folderOpen = !*path;
        eachFile(
            [&](const std::string& s) { folderOpen |= !strncasecmp(s.c_str(), folderAt.c_str(), folderAt.size()); });
        return folderOpen;
    }
    app::FilesRead readFolder(app::FileRows& rows) override {
        const HeapOpen own;
        if (!folderOpen || pulled) return app::FilesRead::Failed;
        folderOpen = false;
        std::set<std::string> had;
        eachFile([&](const std::string& s) {
            if (s.size() <= folderAt.size() || strncasecmp(s.c_str(), folderAt.c_str(), folderAt.size())) return;
            const size_t slash = s.find('/', folderAt.size());
            const std::string name = s.substr(folderAt.size(), slash - folderAt.size());
            if (name[0] == '.' || !had.insert(name).second) return;
            const bool wav = name.size() > 4 && !strcasecmp(name.c_str() + name.size() - 4, ".wav");
            rows.add(name.c_str(),
                     slash != std::string::npos ? app::FileKind::Folder
                         : wav                  ? app::FileKind::Wav
                         : name.size() > 4 && !strcasecmp(name.c_str() + name.size() - 4, ".DBP")
                         ? app::FileKind::Song
                         : app::FileKind::Other);
        });
        return app::FilesRead::Whole;
    }
    int looks = 0;
    bool lookAt(const char* path, app::FileLook& out) override {
        ++looks;
        out = {};
        if (pulled) return false;
        char key[app::kSamplePathMax];
        const size_t n = strlen(path);
        if (n < 5 || strcasecmp(path + n - 4, ".wav")) return true;
        const int i = lib && app::SampleLib::keyOfFile(path, key) ? lib->find(key) : -1;
        const bool known = i >= 0 && lib->items[i].length;
        out.frames = known ? lib->items[i].length : 22050;
        out.rate = known ? lib->items[i].rate : 44100;
        out.bits = 16;
        out.channels = 1;
        out.bytes = 44 + 2 * out.frames;
        return true;
    }
    int sampleAt(const char* path, bool stay) override { return lib && !pulled ? lib->fileAt(path, stay) : -1; }
    std::vector<app::SongUse> songUses;   // what each place says of any sample
    bool songUse(int at, const char*, const char*, app::SongUse& out) override {
        if (at >= (int)songUses.size()) return false;
        out = songUses[(size_t)at];
        return true;
    }
    bool dropWaits = false, dropFails = false;
    std::vector<std::string> dropped;
    app::FilesRead dropFile(const char* path, bool now) override {
        const HeapOpen own;
        if (dropWaits && !now) return app::FilesRead::More;
        if (!path) return app::FilesRead::Whole;
        if (dropFails || pulled) return app::FilesRead::Failed;
        dropped.push_back(path);
        for (size_t i = moreFiles.size(); i-- > 0;)
            if (!strcasecmp(moreFiles[i].c_str(), path)) moreFiles.erase(moreFiles.begin() + (long)i);
        return app::FilesRead::Whole;
    }
    int copyPieces = 3, copied = -1;   // of the one on its way
    app::Toast copyFails = app::Toast::None;
    app::FilesRead copySome(const char* from, const char* to, int& done) override {
        const HeapOpen own;
        cardFault = copyFails;
        bool taken = false;
        eachFile([&](const std::string& s) { taken |= !strcasecmp(s.c_str(), to); });
        if (taken) cardFault = app::Toast::FileNameTaken;
        if (!from || pulled || cardFault != app::Toast::None) {
            copied = -1;
            return app::FilesRead::Failed;
        }
        done = ++copied * 100 / copyPieces;
        if (copied < copyPieces) return app::FilesRead::More;
        copied = -1;
        moreFiles.push_back(to);
        return app::FilesRead::Whole;
    }
    app::SampleLib* list() override { return lib; }
    std::map<std::string, std::vector<uint8_t>> songFiles;
    std::string songAt;   // kFileRow's
    bool newFolder(app::Str<48>& path) override {
        const HeapOpen own;
        if (pulled || saveFails) return false;
        const app::Str<48> want = path;
        const auto taken = [&] {
            bool is = false;
            eachFile([&](const std::string& s) {
                is |= !strncasecmp(s.c_str(), (std::string(path.c_str()) + "/").c_str(), (size_t)path.size() + 1);
            });
            return is;
        };
        for (int n = 2; taken(); ++n) {
            path = want;
            path.ch(' ').num(n);
        }
        moreFiles.push_back(std::string(path.c_str()) + "/");
        return true;
    }
    void dropFolder(const char* path) override {
        const HeapOpen own;
        for (size_t i = moreFiles.size(); i-- > 0;)
            if (moreFiles[i] == std::string(path) + "/") moreFiles.erase(moreFiles.begin() + (long)i);
    }
    bool writeSong(const char* path, const app::Project& pj) override {
        const HeapOpen own;
        MemSink sink;
        if (saveFails || pulled || !app::writeProject(pj, sink, lib)) return false;
        songFiles[path] = sink.bytes;
        moreFiles.push_back(path);
        return true;
    }
    app::SongFile openSong(const char* path) override {
        const HeapOpen own;
        const bool same = songAt == path;
        songAt = path;
        if (pulled || songFiles[path].empty()) return app::SongFile::None;
        return same ? app::SongFile::Same : app::SongFile::Other;
    }
    void movedFile(const char* from, const char* to) override {
        if (lib) lib->moved(from, to);
        if (!packing) return;
        const HeapOpen own;   // the pack on its way may have either name
        MemSink sink;
        if (app::writeProject(scratch, sink, lib)) packRenamed = sink.bytes;
    }
    void hideFile(const char* path, bool on) override {
        if (lib) lib->hide(path, on);
    }
    int64_t bytesLeft() override { return cardLeft; }
    app::Toast cardFault = app::Toast::None;
    app::Toast cardProblem() override { return cardFault; }
    bool readsWork = true;   // false: thousands of keeps make no file
    bool keepWork(const app::Project& pj, const app::WorkPlace& at) override {
        packing = false;   // Card::begin lets go of it
        if (saveFails || pulled) return false;
        const HeapOpen own;
        if (readsWork) {
            MemSink sink;
            if (!app::writeProject(pj, sink, lib)) return false;
            work = sink.bytes;
        }
        workAt = at;
        ++keeps;
        return true;
    }
    bool canKeepPlaying = false;   // as the board does
    int playKeeps = 0;
    // app/SongSwap.h: a test says when its samples are in
    const app::Project* songWaiting = nullptr;
    bool songSamplesIn = true;
    int songsLanded = 0;
    void songWaits(const app::Project* pj) override { songWaiting = pj; }
    bool songReady() override { return songSamplesIn; }
    bool songLost() override { return songWaiting && !songSamplesIn && pulled; }
    void songLanded() override {
        songWaiting = nullptr;
        ++songsLanded;
    }
    // A part of the scratch project in `packEvery` passes (Card::beginKeep); 0: at once. packTorn: songs not all of one
    // moment
    int packEvery = 0, packPass = 0, packed = 0, packTorn = 0;
    bool packing = false;
    app::ProjectPack pack;
    app::WorkPlace packAt;
    std::vector<uint8_t> packRoom, packMoment, packRenamed;
    bool packSome() {
        if (!packing || app::packMore(pack, scratch, lib)) return packing;
        const HeapOpen own;
        packing = false;
        packRoom.resize(pack.bytes());
        ++packed;
        if (packRoom != packMoment && packRoom != packRenamed) ++packTorn;
        work = packRoom;
        workAt = packAt;
        return false;
    }
    void packRest() {
        while (packSome()) {}
    }   // before anything writes into the scratch project
    bool keepsPlaying() override {
        if (packing && ++packPass % packEvery == 0) packSome();
        return canKeepPlaying;
    }
    bool keepPlaying(const app::Project& pj, const app::WorkPlace& at) override {
        if (packEvery && &pj == &scratch) {
            if (saveFails || pulled) return false;
            const HeapOpen own;
            MemSink sink;
            if (!app::writeProject(pj, sink, lib)) return false;
            packMoment = sink.bytes;
            packRenamed.clear();
            packRoom.assign(packMoment.size() + 4096, 0);
            pack = app::ProjectPack(packRoom.data(), (uint32_t)packRoom.size());
            packAt = at;
            ++playKeeps;
            return packing = true;
        }
        const int was = keeps;
        if (!keepWork(pj, at)) return false;
        keeps = was;
        ++playKeeps;
        return true;
    }
    bool loadSlot(int slot, app::Project& pj, int& missing) {
        MemSource src(slot == app::kFileRow ? songFiles[songAt] : card[slot]);
        packRest();
        return app::readProject(src, scratch, pj, lib, &missing);
    }
    const app::Project* peekSlot(int slot, int& missing) override {
        if (pulled || readFails) return nullptr;
        const bool ok = loadSlot(slot, scratch, missing);
        missing += peekMissing;
        return ok ? &scratch : nullptr;
    }
    // As the board reads a song that will land on a bar line: so many parts a pass. 0: all at once.
    inline static int songParts = 0;
    app::ProjectReader songReader;
    int songCalls = 0;   // of the song under way
    app::SongRead readSong(int slot, app::Which which, app::Project& into, int& missing, bool first) override {
        if (!songParts) return CardStore::readSong(slot, which, into, missing, first);
        const HeapOpen own;
        const bool ofLeft = which == app::Which::Left;
        if (first) {
            songReader = app::ProjectReader();
            songCalls = 0;
        }
        ++songCalls;
        const auto failed = [&] { return songReader.at() ? app::SongRead::Spoilt : app::SongRead::Failed; };
        if (pulled || readFails || (ofLeft && !hasLeft(slot, saveOf(slot)))) return failed();
        const std::vector<uint8_t>& of = slot == app::kFileRow ? songFiles[songAt]
            : ofLeft                                           ? left[slot]
            : which == app::Which::Before                      ? before[slot]
                                                               : card[slot];
        const std::vector<uint8_t> bytes(of.begin() + (ofLeft ? 4 : 0), of.end());
        MemSource src(bytes);
        src.pos = songReader.at();
        for (int k = 0; k < songParts; ++k) {
            const auto p = app::readPart(songReader, src, into, lib);
            if (p == app::ProjectReader::Part::Bad) return failed();
            if (p == app::ProjectReader::Part::More) continue;
            missing = songReader.missing() + peekMissing;
            return app::SongRead::Whole;
        }
        return app::SongRead::More;
    }
    void takePeek(app::Project& pj) override { pj = scratch; }
    app::Project& draft() override {
        packRest();
        return scratch;
    }
    bool loadFellBack() override { return fellBack; }
    bool exportStart(int kind, int song) override {
        ++exportCalls;
        if (exportRefuses) return false;
        exportKind = kind;
        exportSong = song;
        return true;
    }
    bool exportStep(app::ExportStatus& s) override {
        s.percent = (uint8_t)exportPercent;
        s.result = (uint8_t)exportResult;
        s.missing = (uint16_t)exportMissing;
        return exportResult == app::EXPORT_RUNNING;
    }
    void exportCancel() override { ++exportCancels; }
    // off until a test gives the bank its memory
    app::KitBank kitBank;
    bool kitWriteFails = false;
    int kitWrites = 0, kitDeletes = 0;
    void withKits() {
        kitBank.init(new app::Kit[cap::kKitBank], cap::kKitBank);
        hasKits = true;
    }
    bool hasKits = false;
    const app::KitBank* kits() const override { return hasKits ? &kitBank : nullptr; }
    app::KitKept keepKit(const app::Kit& k, int& at) override {
        const int has = kitBank.find(k.name);
        if (has >= 0 && !kitBank.own(has)) return app::KitKept::Taken;
        if (has < 0 && kitBank.count() >= cap::kKitBank) return app::KitKept::Full;
        if (kitWriteFails || pulled) return app::KitKept::Failed;
        ++kitWrites;
        at = kitBank.put(k);
        return app::KitKept::Kept;
    }
    bool dropKit(int at) override {
        if (!kitBank.own(at) || kitWriteFails || pulled) return false;
        ++kitDeletes;
        kitBank.remove(at);
        return true;
    }
    bool deleteSlot(int slot) override {
        if (deleteFails || pulled) return false;
        card[slot].clear();
        before[slot].clear();
        return true;
    }
    int activeVoices(int part) override { return active[part]; }
    float cpuLoad() override { return load; }
    int degradeLevel() override { return level; }
    void setAutoDegrade(bool on) override { autoDeg = on; }
    void throwSend(int lane, int slot, bool on) override {   // a bit per lane, per send slot
        if (lane < 0 || lane >= 32 || slot < 0 || slot > 1) return;
        thrown[slot] = on ? (thrown[slot] | (1u << lane)) : (thrown[slot] & ~(1u << lane));
    }
    uint32_t thrown[2] = {};
    uint32_t slotOff = 0, insertOff = 0;   // a bit for each that is off
    void slotOn(int slot, bool on) override { slotOff = on ? slotOff & ~(1u << slot) : slotOff | (1u << slot); }
    void insertOn(int lane, bool on) override { insertOff = on ? insertOff & ~(1u << lane) : insertOff | (1u << lane); }
    void stopAllSound() override { ++stops; }
    int waveLooks = 0;
    void wavesChanged() override { ++waveLooks; }
    app::Toast lastBusy = app::kNoToast;
    void busy(app::Toast msg) override { lastBusy = msg; }
    int held = 0, holds = 0;   // open now, and how many times
    void (*onHold)(bool) = nullptr;
    void holdAudio(bool h) override {
        held += h ? 1 : -1;
        holds += h;
        if (onHold && held == h) onHold(h);
    }
};
