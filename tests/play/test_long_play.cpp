// The whole instrument played at random. After every action the song is valid, the sound finite and within full scale,
// the audio let go of, and no memory taken; a save or a power cut keeps the song; at the end all is silent, and UNDO
// and REDO go there and back.
//   ctest --test-dir tests/build -R long_play     a few short sessions
//   tools/long_play.sh [minutes] [first seed]     long ones on every core; prints the seed of each that fails, and its
//                                                 shortest list of actions
//   long_play_test <seed> [sessions] [actions]    those sessions
//   long_play_test both <seed> [sessions] [actions]   those sessions, each played twice for the sound to be the same
//                                                     (hearing)
//   long_play_test shrink <seed> [actions]        that one, cut down to the actions it takes to fail
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#define HEAP_SEAL_COUNTS
#include "fx/lane/LaneFx.h"
#include "core/capacity/Kits.h"
#include "HeapSeal.h"
#include "ScreenStates.h"
#include "StripPool.h"
#include "audio/Instrument.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "app/Spread.h"
#include "app/Workroom.h"
#include "engines/Live.h"
#include "midi/ControlMap.h"
#include "midi/MidiTypes.h"
#include "app/Finds.h"
#include "app/Performers.h"
#include "app/ProjectMark.h"
#include "app/Sequencer.h"

namespace {

constexpr int kBlock = 32;   // the board's audio block (Global.h I2S_BLOCK_SIZE)
constexpr double kRate = 44100.0;
constexpr float kFull = 1.0001f;   // full scale: the limiter's ceiling, and rounding

int fails = 0;
long acts = 0, blocks = 0, frames = 0;
std::map<std::string, long> reached;   // printed with DBOY_REACHED=1, so a feature nobody reaches any more is seen
bool loud = false;

struct CardFiles {
    std::vector<std::vector<uint8_t>> kits;   // as files: a kit is read against the samples a card has
    KitAlts alts;
    CardFiles() {
        shippedPresets();
        alts.init(new KitAltRow[cap::kKitAltRows], cap::kKitAltRows);
        const std::string dir = std::string(DBOY_PLAY_DIR) + "/../../content/kits/",
                          made = std::string(DBOY_PLAY_DIR) + "/../../content/made/kits/";
        const auto bytes = [](const std::string& path) {
            std::ifstream f(path, std::ios::binary);
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
        };
        if (DIR* d = opendir(made.c_str())) {
            while (dirent* e = readdir(d)) {
                if (strstr(e->d_name, ".KIT")) kits.push_back(bytes(made + e->d_name));
            }
            closedir(d);
        }
        const std::vector<uint8_t> t = bytes(dir + "ALTS.TXT");
        alts.parse((const char*)t.data(), (int)t.size());
        if (kits.empty()) {
            printf("FAIL no kits in %s\n", made.c_str());
            exit(1);
        }
    }
};
const CardFiles& cardFiles() {
    static const CardFiles* c = new CardFiles;
    return *c;
}

struct NoFiles : audio::ExportFiles {
    bool fails = false;
    size_t written = 0;
    bool open(const char*, const char*) override { return !fails; }
    bool write(const void*, size_t n) override {
        written += n;
        return !fails;
    }
    bool rewrite(uint32_t, const void*, size_t) override { return !fails; }
    bool close(bool) override { return !fails; }
};

int outNotes[16][128];
bool midiOut(const uint8_t* b, int n) {
    for (; n >= 3; b += 3, n -= 3) {
        const int ch = b[0] & 15, what = b[0] >> 4;
        if (what == 9 && b[2]) ++outNotes[ch][b[1] & 127];
        if (what == 8 || (what == 9 && !b[2])) outNotes[ch][b[1] & 127] = 0;
    }
    return true;
}

struct Notes : NoteSink {
    std::vector<uint32_t> n;
    int32_t noteOn(const NoteStart& s, int) override {
        n.insert(n.end(),
                 {(uint32_t)s.tick,
                  (uint32_t)s.lane << 24 | (uint32_t)(uint8_t)s.pitch << 16 | (uint32_t)(uint8_t)s.slice << 8 |
                      (uint32_t)(s.vel01 * 127.0f + 0.5f)});
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};
// `bars` of one Ground, or of its song (`ground` -1)
std::vector<uint32_t> notesOf(const Project& from, int ground, int bars) {
    static Project pj;   // a song that plays moves its own values
    pj = from;
    const std::unique_ptr<Transport> tp(new Transport);
    Notes out;
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    if (ground < 0) {
        tp->songPlaying = 1;
        tp->startRow = 0;
    } else tp->pat = (uint8_t)ground;
    tp->playing = 1;
    const int steps = bars * cap::kStepsPerBar;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < steps; ++b) seq->process(256, (uint32_t)b * 6);
    return out.n;
}
// empty: nowhere
std::string playApart(const Project& a, const Project& b) {
    for (int g = a.rowLen ? -1 : 0; g < kGrounds; ++g) {
        const int bars = g < 0 ? 24 : 2 * a.grounds[g].bars;
        if (notesOf(a, g, bars) != notesOf(b, g, bars)) return g < 0 ? "the song" : "Ground " + std::to_string(g + 1);
    }
    return "";
}

struct PlayServices : HostServices {
    audio::Instrument* inst = nullptr;
    audio::LineIn line;
    audio::Recorder recorder;
    std::unique_ptr<audio::SongExport> exporter;
    bool rendering = false;
    NoFiles files;
    Project forOthers;   // the song last written on the card for another device

    bool writeSong(const char* path, const Project& pj) override {
        forOthers = pj;
        return HostServices::writeSong(path, pj);
    }
    const HitRing* hitRing() override { return inst->hitRing(); }
    float laneLevel(int l) override { return inst->laneLevel(l); }
    float listenOut(int l, int p) override { return inst->listenOut(l, p); }
    MoverNow moverNow(int l, int i) override { return inst->moverNow(l, i); }
    float slotLevel(int l, int r, int k) override { return inst->slotLevel(l, r, k); }
    float slotSweep(int l, int r) override { return inst->slotSweep(l, r); }
    uint8_t slotsResting(int l) override { return inst->slotsResting(l); }
    bool worldView(int s, worlds::SlotView& o) override { return inst->worldView(s, o); }
    void auditionSample(int s) override { inst->auditionSample(s); }
    void auditionSlice(int s, int k) override { inst->auditionSlice(s, k); }
    // the C library's file calls allocate
    void previewPreset(int part, int p) override {
        const HeapOpen files;
        if (presetLoad(p)) inst->previewPreset(part, p);
    }
    void trySound(int part, const Sound& so, const FxSettings& fx) override { inst->trySound(part, so, fx); }
    void trySample(int part, int s, int preset) override {
        const HeapOpen files;
        tried += tp->playing;
        if (preset < 0) inst->trySample(part, s);
        else if (presetLoad(preset)) inst->previewPreset(part, preset);
    }
    void previewOver() override { inst->endTrial(); }
    int activeVoices(int p) override { return inst->activeVoices(p); }
    float cpuLoad() override { return inst->cpuLoad(); }
    int degradeLevel() override { return inst->degradeLevel(); }
    void setAutoDegrade(bool on) override { inst->setAutoDegrade(on); }
    void throwSend(int l, int s, bool on) override { inst->throwSend(l, s, on); }
    void slotOn(int s, bool on) override { inst->slotOn(s, on); }
    void insertOn(int l, bool on) override { inst->insertOn(l, on); }
    void stopAllSound() override { inst->stopAllSound(); }

    // The recorder as BoardServices has it, in the board's memory
    StripPool pool;
    std::unique_ptr<SpreadRoom> spreadRoom{new SpreadRoom};
    std::deque<std::vector<int16_t>> kept;
    const Transport* tp = nullptr;
    SampleLib* mine = nullptr;
    bool recAvailable() override { return true; }
    void recListen(const RecSettings& s, RecFrom from, bool on) override {
        line.want(audio::LineIn::Page, on && from == REC_LINE);
        if (on && from != REC_FOLLY) pool.pageHears = true;
        recorder.setSource(from);
        recorder.setMonitor(on ? s.monitor / 127.0f : 0.0f);
        recorder.setListening(on);
    }
    bool recStart(const RecSettings& s, RecFrom from) override {
        size_t room = 0;
        int16_t* at = pool.lendTake(room);
        if ((!s.need || room < s.need) && pool.stripBack()) at = pool.lendTake(room);
        if (room < (size_t)kRate / 2 || room < s.need) {
            pool.endTake();
            return false;
        }
        audio::Recorder::Config c;
        c.source = from;
        c.lane = (int8_t)inst->hears();
        c.channel = (uint8_t)inst->lineSide();
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = kRecStops[s.stop < kRecStopChoices ? s.stop : 0];
        c.bars = s.need ? kRecBars[s.bars] : 0;
        c.late = from == REC_LINE ? StripPool::kLate : 0;
        c.rate = (uint32_t)kRate;
        recorder.start(at, (uint32_t)room, c);
        return true;
    }
    bool recHasLast(const RecSettings& s) override {
        audio::Strip::Last what;
        return pool.hearing.on() && pool.strip.last(kRecBars[s.bars] != 0, tp->playing, what);
    }
    bool recLast(const RecSettings& s) override {
        audio::Kept k;
        size_t room = 0;
        audio::Recorder::Config c;
        int lane = inst->hearsLane();
        if (!pool.last(kRecBars[s.bars] != 0, tp->playing, k, room, inst->heardGain(), c.gain, lane)) return false;
        c.lane = (int8_t)lane;
        c.source = lane < 0 ? audio::Recorder::Line : audio::Recorder::Lane;
        c.rate = (uint32_t)kRate;
        recorder.begin((uint32_t)room, c, k);
        return true;
    }
    void recWindow(int from, int bars) override { recorder.window(from, bars); }
    void recStop() override {
        recorder.stop();
        if (recorder.state() == audio::Recorder::Idle) pool.endTake();
    }
    void recStatus(RecStatus& o) override {
        o.state = (uint8_t)recorder.state();
        o.clipped = recorder.clipped();
        o.peak = recorder.peak();
        o.frames = recorder.frames();
        o.capacity = recorder.capacity();
        o.rate = (uint32_t)kRate;
        o.data = recorder.data();
        o.bars = (uint8_t)recorder.bars();
        o.playing = recorder.playing();
        o.took = (uint8_t)recorder.kept().bars;
        o.from = (uint8_t)recorder.windowFrom();
        o.lane = (int8_t)recorder.lane();
        o.gain = recorder.gain();
        o.whole = recorder.whole();
    }
    SpreadRoom* recSpread() override { return spreadRoom.get(); }
    int recKeep(const char*) override {
        const HeapOpen files;
        if (recorder.state() != audio::Recorder::Done) return -1;
        size_t room = 0;
        recorder.fromTheTop(pool.lendTake(room));
        int n = -1;
        if (!saveFails && !pulled && mine->count < kMaxSamples && kept.size() < 40 && recorder.frames()) {
            kept.emplace_back(recorder.data(), recorder.data() + recorder.frames());
            n = mine->count++;
            SampleItem& it = mine->items[n] = SampleItem();
            snprintf(it.name, sizeof it.name, "REC%04d", (int)kept.size());
            it.cat = (uint8_t)mine->addCategory("REC");
            it.length = (uint32_t)kept.back().size();
            it.rate = (uint32_t)kRate;
            it.data = kept.back().data();
        }
        recorder.clear();
        pool.endTake();
        return n;
    }
    void recDiscard() override {
        recorder.stop();
        recorder.clear();
        pool.endTake();
    }

    bool exportStart(int kind, int song) override {
        const HeapOpen own;
        files.fails = saveFails || pulled;
        exporter->setMissing(0);
        if (!exporter->start(kind, song)) return false;
        rendering = kind != EXPORT_MIDI;
        return true;
    }
    bool exportStep(ExportStatus& s) override {
        const HeapOpen own;
        files.fails = saveFails || pulled;
        if (exporter->step(s)) return true;
        rendering = false;
        return false;
    }
    void exportCancel() override { exporter->cancel(); }
    Toast exportWhy() override { return exporter->why(); }

    // The player's own WAVs, beside the card's list (`shipped` of them)
    int shipped = 0, tried = 0, dropped = 0, moved = 0;
    bool renamed = false;   // a saved song may name a sample by its place before
    std::string wrong;   // what the card was asked and must not be
    bool has(const char* path) const {
        const HeapOpen own;
        for (const std::string& s : moreFiles)
            if (!strcasecmp(s.c_str(), path + (*path == '/'))) return true;
        const int i = strncasecmp(path, "FOLLY/SAMPLES/", 14) ? -1 : mine->whole(path + 14);
        return i >= 0 && i < shipped;
    }
    // a sample whose WAV went without the list being told
    bool lost(int i) const {
        if (i < shipped || i >= mine->count || !mine->items[i].path || mine->items[i].gone) return false;
        const std::string at = mine->items[i].path;
        return !has(at.c_str()) && !has(("Sample/" + at).c_str()) && !has(("FOLLY/SAMPLES/" + at).c_str());
    }
    // the feed's part: a second of a tone
    int sampleAt(const char* path, bool stay) override {
        const HeapOpen own;
        static const std::vector<int16_t> tone = [] {
            std::vector<int16_t> v((size_t)kRate);
            for (size_t i = 0; i < v.size(); ++i) v[i] = (int16_t)(9000.0f * sinf((float)i * 0.05f));
            return v;
        }();
        const int i = has(path) ? HostServices::sampleAt(path, stay) : -1;
        if (i >= 0 && !mine->items[i].data) {
            mine->items[i].length = (uint32_t)tone.size();
            mine->items[i].rate = (uint32_t)kRate;
            mine->items[i].data = tone.data();
        }
        return i;
    }
    // every song on the card, its save before, what was left of it, and the work
    bool songUse(int at, const char* key, const char* orKey, SongUse& out) override {
        out = {};
        if (at > 3 * kCardSlots) return false;
        const std::vector<uint8_t>& song = at == 3 * kCardSlots ? work
            : at % 3 == 0                                       ? card[at / 3]
            : at % 3 == 1                                       ? before[at / 3]
                                                                : left[at / 3];
        out.song = (uint8_t)(at / 3);
        if (song.empty()) return true;
        MemSource src(song);
        src.pos = at < 3 * kCardSlots && at % 3 == 2 ? 4 : 0;
        bool whole = false;
        out.uses = namesSample(src, key, orKey, out.name, whole);
        out.unread = !whole;
        return true;
    }
    bool moves = false;   // FILES has a file on its way
    app::FilesRead dropFile(const char* path, bool now) override {
        const app::FilesRead r = HostServices::dropFile(path, now);
        if (!path || r != app::FilesRead::Whole) return r;
        ++(moves ? moved : dropped);
        const HeapOpen own;
        char key[kSamplePathMax];
        const std::string whole = "/" + std::string(path);
        SongUse u;
        for (int at = 0; moves && mine->keyAt(path, key) && songUse(at, key, whole.c_str(), u); ++at)
            if (u.uses) wrong = "FILES moved " + std::string(path) + ", and a song on the card still plays it there";
        return r;
    }
    void movedFile(const char* from, const char* to) override {
        renamed = true;
        HostServices::movedFile(from, to);
    }
};
PlayServices* onCard = nullptr;   // SampleLib::onCard's, which takes no more than a function

float cpu = 0.0f;
constexpr Key kOpens[] = {Key::Osc1, Key::Osc2,  Key::Sub,  Key::Flt1, Key::Flt2, Key::Grit,
                          Key::ModK, Key::Mixer, Key::Info, Key::Lane, Key::PartK};
constexpr int kOpenKeys = sizeof kOpens / sizeof kOpens[0];

// Off for what was found before a play knew takes and LIVE, or the card's own files: the same numbers do the same again
bool takes = true, files = true;

struct Act {
    uint16_t what, a, b, c, wait;
};
std::vector<Act> actsOf(uint32_t seed, int n) {
    std::mt19937 rng(seed);
    std::vector<Act> v;
    for (int i = 0; i < n; ++i)
        v.push_back({(uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng()});
    return v;
}

void anyOf(fx::lane::Record& r, const fx::lane::EffectDesc& d, std::mt19937& rng) {
    r = {};
    r.effect = d.id;
    for (int k = 0; k < d.nParams; ++k)
        r.v[k] = (int16_t)(d.params[k].lo + (int)(rng() % (uint32_t)(d.params[k].hi - d.params[k].lo + 1)));
}

// As many effects as run at once, with the two AMPs there are to lend
void laneEffects(Project& pj, uint32_t seed) {
    std::mt19937 rng(seed + 77);
    for (int i = 0; i < cap::kLaneFxRunning; ++i) {
        fx::lane::Record& r = pj.sounds[i % kLanes].slots.rec[i / kLanes];
        const fx::lane::EffectDesc& d =
            i < 2 ? *fx::lane::find(core::unit::LaneAmp) : *fx::lane::at((int)(rng() % (uint32_t)fx::lane::count()));
        anyOf(r, d, rng);
    }
}

// LIVE on one to three lanes, most with VOICE TUNE, a PAWNSHOP that hears one now and then, and what else 1.1 keeps in
// a song
void liveLanes(Project& pj, uint32_t seed) {
    std::mt19937 rng(seed + 4242);
    const engines::EngineDesc& d = *engines::find(core::unit::Live);
    for (int n = 1 + (int)(rng() % 3); n > 0; --n) {
        const int l = (int)(rng() % kLanes);
        setEngine(pj, l, core::unit::Live, engines::paramsOf);
        for (int k = 0; k < d.nParams; ++k)
            if (rng() % 2)
                pj.sounds[l].params[k] =
                    (int16_t)(d.params[k].lo + (int)(rng() % (uint32_t)(d.params[k].hi - d.params[k].lo + 1)));
        if (rng() % 4) anyOf(pj.sounds[l].slots.rec[1], *fx::lane::find(core::unit::LaneVoiceTune), rng);
        if (rng() % 2)
            for (Ground& g : pj.grounds) {
                WorldSetup& w = g.worlds[rng() % 2] = WorldSetup{};
                w.type = core::unit::Pawnshop;
                w.hear = (uint8_t)(rng() % 3 ? l : rng() % kLanes);
                for (uint8_t& k : w.knobs) k = (uint8_t)(rng() % 128);
            }
    }
    for (Sound& s : pj.sounds)
        if (rng() % 3 == 0) chokeOf(s) = (int16_t)(rng() % 5);
    for (int i = 0; i < pj.rowLen; ++i) pj.row[i].move = (int8_t)((int)(rng() % 15) - 7);
    pj.hears = (uint8_t)(rng() % 3 ? 0 : rng() % (kLanes + 1));
    sanitize(pj);
}

// for Player::doors
void depot(Project& pj, uint32_t seed) {
    std::mt19937 rng(seed + 1723);
    for (Ground& g : pj.grounds) {
        WorldSetup& w = g.worlds[0];
        w = WorldSetup{};
        w.type = core::unit::Switchyard;
        for (uint8_t& k : w.knobs) k = (uint8_t)(rng() % 128);
        for (LaneHead& h : g.lanes)
            if (canRide(h) && rng() % 4) setRide(h, 1);
    }
}

// for hearing()
bool everywhere = false;
std::vector<uint32_t>* heard = nullptr;
struct Player {
    std::unique_ptr<Project> pj{new Project}, copy{new Project}, exportRoom{new Project}, other{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::deque<std::string> paths;
    std::unique_ptr<Kit> staged{new Kit}, home{new Kit};
    std::unique_ptr<HotSound[]> hotRoom{new HotSound[cap::kHotSet]};
    HotSet hotSet;
    PlayServices sv;
    midi::SpscQueue<64> in, control;
    std::unique_ptr<audio::Instrument> inst{new audio::Instrument};
    std::unique_ptr<Ui> ui;
    std::vector<uint8_t> arena = std::vector<uint8_t>(gfx::kFrameArenaBytes);
    uint64_t samples = 0;
    std::mt19937 noise{1};
    std::string at;
    std::vector<uint8_t> started;
    bool bad = false;
    bool waits = false, moves = false;

    explicit Player(uint32_t seed) {
        workroom();   // the board takes it at start-up
        static std::vector<int16_t> store(kFactoryFrames);
        static const SampleLib* factory = [] {
            SampleLib* l = new SampleLib;
            buildFactorySamples(*l, store.data(), store.size());
            return l;
        }();
        *lib = *factory;
        if (seed & 1) fillCard(*lib, paths, seed & 4 ? kMaxSamples - lib->count : 2500);
        setSampleLib(lib.get());
        if (files) {
            static std::deque<std::vector<char>> room;
            sv.shipped = lib->count;
            sv.moreFiles = {"Field/Door.wav",  "Field/Rain.wav",       "Field/Yard/Bell.wav",
                            "Field/notes.txt", "Sample/Mine/Clap.wav", "Sample/Mine/clap #2.wav",
                            "Tape.wav"};
            sv.mine = lib.get();
            onCard = &sv;
            lib->onCard = [](const char* path) { return !onCard->pulled && onCard->has(path); };
            lib->pathRoom = [](int bytes) -> char* {
                const HeapOpen own;
                return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr;
            };
        }
        projectFileInit();
        slicerInit();
        tp->kit.staged = staged.get();
        tp->songKit.home = home.get();
        tp->song.other = other.get();
        makeFactoryProject(seed % 3 ? 0 : (int)(seed / 3 % kFactoryProjects), *pj);
        if (!(seed & 1)) laneEffects(*pj, seed);
        if (seed % 4 == 3) depot(*pj, seed);
        hotSet.init(hotRoom.get(), cap::kHotSet);
        hotSet.fill(*pj, cardFiles().alts);
        sv.hot = &hotSet;
        sv.lib = lib.get();
        static Kit* const room = new Kit[cap::kKitBank];
        sv.kitBank.init(room, cap::kKitBank);
        for (const std::vector<uint8_t>& b : cardFiles().kits) {
            MemSource src(b);
            if (sv.kitBank.next() && readKit(src, *copy, *sv.kitBank.next(), lib.get())) sv.kitBank.add();
        }
        sv.hasKits = true;
        waits = seed % 4 == 1;
        moves = seed % 4 == 2;
        if (waits && seed & 4)
            for (const FindRow& r : kFindRows) sv.finds += std::to_string(r.id) + " LAST NIGHT\n";
        sv.seed = seed * 2654435761u + 1;
        sv.canKeepPlaying = seed & 2;
        sv.packEvery = 8;
        sv.inst = inst.get();
        sv.tp = tp.get();
        sv.mine = lib.get();
        sv.pool.dice.seed(seed + 9);
        if (takes && seed % 3) liveLanes(*pj, seed);
        for (int s = 0; s < 3; ++s) {
            makeFactoryProject((int)((seed + (uint32_t)s) % kFactoryProjects), *copy);
            if (takes && seed % 2) liveLanes(*copy, seed * 3 + (uint32_t)s);
            sv.saveSlot(s, *copy);
        }
        memset(outNotes, 0, sizeof outNotes);
        static std::vector<uint32_t> laneLines((size_t)cap::kLaneFxRunning * (cap::kFxLineBytes / sizeof(uint32_t)));
        inst->setLaneLines(laneLines.data(), cap::kLaneFxRunning);
        inst->lookEverywhere(everywhere);
        inst->init(kRate, *pj, *tp, *lib);
        inst->setMidi(&in, midiOut);
        inst->setControlOut(&control);
        inst->setClockInput(true);
        cpu = 0.0f;
        inst->setLoadSource([] { return cpu; });
        sv.exporter.reset(new audio::SongExport(*pj, *tp, *inst, *lib, *exportRoom, sv.files));
        ui.reset(new Ui(*pj, *tp, *lib, sv));
        views::setBackdrops(&testBackdrops());
        ui->phrases();   // the host makes the factory's bank at the first look
        ui->startedOn({(int16_t)kDemoRow, false});
        {
            gfx::Canvas cv(arena.data(), arena.size());
            gfx::drawScreen(cv, *ui);
        }
        pass(8);
        {
            MemSink song;
            writeProject(*pj, song, lib.get());
            started = song.bytes;
        }
        at = "the start, before any action: the test's own setup";
        check();
    }
    ~Player() { setSampleLib(nullptr); }

    void fail(const std::string& why) {
        if (!bad) printf("FAIL %s: %s\n", at.c_str(), why.c_str());
        bad = true;
    }

    // One pass of the board's main loop (main.cpp), then `n` audio blocks
    void pass(int n) {
        const HeapSealed sealed;
        const long late = gLateAllocs;
        sv.now = 1000 + (uint32_t)(samples * 1000 / (uint64_t)kRate);
        NoteSet down;
        inst->setChordKeys(ui->harmonyHeld());
        inst->chordKeys(down.w);
        ui->chordKeys(down);
        for (midi::Event e; control.pop(e);) ui->midiIn(e);
        ui->midiKnobs();
        sv.moves = ui->browse().dig().moving() >= 0;
        ui->tick();
        {
            const HeapOpen files;
            hotSet.step(*pj, cardFiles().alts);
        }
        inst->setLivePart(ui->part());
        inst->watch();
        inst->prebuild();
        if (inst->fxFault()) {
            fail("an effect went non-finite");
            inst->clearFx();
        }
        if (inst->voicesGone())
            fail(
                "a lane ended its voices: an engine's sound was no number (EngineLanes::endGone silences it before the output, so it is asked for here)");
        {
            const HeapOpen model;
            sv.pool.listen(*inst, sv.line, sv.rendering, sv.recorder.state() != audio::Recorder::Idle);
        }
        float l[kBlock], r[kBlock];
        uint32_t rx[2 * kBlock];
        for (int b = 0; b < n; ++b, samples += kBlock) {
            if (sv.rendering) continue;   // EXPORT has the instrument: the board plays silence
            inst->beginBlock();
            inst->giveTake(&sv.recorder);
            inst->render(l, r, kBlock);
            ++blocks;
            if (const uint32_t m = inst->unnamed()) {
                char t[120];
                snprintf(t, sizeof t, "a block moved sounds or effects (%x) and did not say so (Sequencer::moved)", m);
                fail(t);
            }
            // silence, a hiss, silence, a thump: two sounds that a take is told apart by
            for (int i = 0; i < 2 * kBlock; ++i) {
                const uint32_t at = (samples + (uint32_t)i / 2) % 80000;
                rx[i] = at / 20000 == 1 ? (uint32_t)noise() >> 2
                    : at / 20000 == 3   ? (uint32_t)(int32_t)(1e9f * sinf((float)(at - 60000) * 0.0085f))
                                        : 0;
            }
            for (int i = 0; i < kBlock; ++i)
                if (!(fabsf(l[i]) <= kFull && fabsf(r[i]) <= kFull)) {
                    char t[80];
                    snprintf(t, sizeof t, "the sound is at %g, %g", (double)l[i], (double)r[i]);
                    fail(t);
                    break;
                }
            if (sv.line.on()) sv.line.block(rx, kBlock);
            const BarNow now = inst->barNow(kBlock);
            if (sv.pool.hearing.on()) sv.pool.hearing.block(sv.line, inst->heardLane(), kBlock, now, StripPool::kLate);
            sv.recorder.block(sv.line, l, r, kBlock, now, inst->heardLane());
            inst->laneGoesOut(sv.recorder.lanePlaysOn());
            // its room is taken before: nothing may take memory here
            if (heard && heard->size() < heard->capacity()) {
                uint32_t h = heard->empty() ? 2166136261u : heard->back(), w = 0;
                for (const float* side : {l, r})
                    for (int i = 0; i < kBlock; ++i) {
                        memcpy(&w, side + i, 4);
                        h = (h ^ w) * 16777619u;
                    }
                heard->push_back(h);
            }
        }
        if (gLateAllocs != late) {
            fail("memory taken while playing, " + std::to_string(gLateAllocs - late) + " times");
            gLateAllocs = late;
        }
    }
    void run(int ms) {
        for (int left = (int)(ms * kRate / 1000 / kBlock); left > 0; left -= 12) pass(left < 12 ? left : 12);
    }

    void draw() {
        const HeapSealed sealed;
        const long late = gLateAllocs;
        ui->settle();
        gfx::Canvas cv(arena.data(), arena.size());
        gfx::drawScreen(cv, *ui);
        ++frames;
        if (cv.overflowed()) fail("the display list overflowed");
        if (gLateAllocs != late) {
            fail("memory taken to draw");
            gLateAllocs = late;
        }
    }
    void check() {
        if (tp->song.landed != tp->song.settled) pass(0);   // landed in the last block: the main loop's half is due
        if (const int s = ui->loadedSlot(); s >= kCardSlots || (s < kDemoRow && s != kNoSlot && s != kFileRow))
            fail("the song is from a row there is not: " + std::to_string(s));
        static Project now;
        now = *pj;
        if (tp->songKit.on) putKitPart(now, *tp->songKit.home);   // the player's own sounds are what a save writes
        *copy = now;
        {
            const HeapOpen own;
            sanitize(*copy);
        }
        // Ground::locked may keep a bit for a lock that is gone, never lack one
        for (size_t g = 0; g < sizeof pj->grounds / sizeof pj->grounds[0]; ++g)
            for (int i = 0; i < cap::kLanes; ++i) copy->grounds[g].locked[i] |= now.grounds[g].locked[i];
        if (memcmp((const void*)copy.get(), (const void*)&now, sizeof(Project))) {
            const uint8_t *a = (const uint8_t*)copy.get(), *b = (const uint8_t*)&now;
            size_t i = 0;
            while (a[i] == b[i]) ++i;
            fail("the song is not valid at byte " + std::to_string(i) + ": " + where(i) + ", " + std::to_string(b[i]) +
                 " should be " + std::to_string(a[i]));
        }
        ++reached[std::string("page ") + (ui->mode() == Mode::Save ? "SAVE" : viewOf(ui->place()).name) + " " +
                  std::to_string(ui->face() + 1)];
        for (const Sound& so : pj->sounds) ++reached["engine " + std::to_string(so.engine)];
        for (const Ground& g : pj->grounds)
            for (const WorldSetup& w : g.worlds) ++reached["world " + std::to_string(w.type)];
        const std::pair<const char*, int> seen[] = {{"a take's knob moves", pj->moves.n},
                                                    {"a take's changes", pj->nRowEvents},
                                                    {"a song", pj->rowLen},
                                                    {"a minted card", pj->mints},
                                                    {"cards on the table", tp->cards.any()},
                                                    {"the song plays", tp->songPlaying},
                                                    {"another song on the bar", tp->song.landed},
                                                    {"a song made by playing", tp->draft.on},
                                                    {"TEMP", ui->tempHeld()},
                                                    {"THROW", ui->thrown(0) | ui->thrown(1)},
                                                    {"a learned knob", ui->controllers().count()},
                                                    {"EXPORT", ui->exporting()},
                                                    {"RECORDER", sv.recorder.state() != audio::Recorder::Idle},
                                                    {"a clock from outside", tp->playing && tp->clockExt},
                                                    {"a Round", ui->rowRound()},
                                                    {"a Round over what plays", tp->rowNext != RowNext::None},
                                                    {"a sound on trial", ui->trying() >= 0},
                                                    {"a kit of the player's", sv.kitWrites},
                                                    {"a kit deleted", sv.kitDeletes},
                                                    {"fewer voices for the CPU", sv.degradeLevel()}};
        for (const auto& [name, n] : seen) reached[name] += n != 0;
        for (int s = 0; s < kTableSlots; ++s)
            reached["card " + std::to_string(tp->cards.idAt((CardSlot)s))] += tp->cards.idAt((CardSlot)s) != 0;
        for (const LaneHead& h : pj->grounds[tp->pat].lanes) {
            reached["LEAN"] += h.lean != 0;
            reached["LILT"] += h.accent != 0;
        }
        for (int i = 0; i < pj->rowLen; ++i) reached["a song slot on a kit"] += pj->row[i].kit != 0;
        if (sv.held) fail("the audio is held " + std::to_string(sv.held) + " times");
        if (!sv.wrong.empty()) fail(sv.wrong);
        for (int l = 0; l < kSounds && files; ++l)
            if (core::playsSample(now.sounds[l].engine) && sv.lost(now.sounds[l].params[0]))
                fail("lane " + std::to_string(l + 1) + " plays a WAV that went from the card");
        reached["a WAV tried in the beat"] += sv.tried;
        reached["a WAV deleted"] += sv.dropped;
        reached["a WAV moved, the old one gone"] += sv.moved;
        reached["a WAV moved, the old one kept"] += sv.renamed;
        sv.tried = sv.dropped = sv.moved = 0;
    }
    static std::string where(size_t i) {
        const auto in = [&](size_t from, size_t each, size_t n, const char* what) {
            return i >= from && i < from + each * n ? what + std::string(" ") + std::to_string((i - from) / each) +
                    " byte " + std::to_string((i - from) % each)
                                                    : std::string();
        };
        std::string s =
            in(offsetof(Project, grounds), sizeof(Ground), sizeof(Project::grounds) / sizeof(Ground), "Ground");
        if (s.empty())
            s = in(offsetof(Project, sounds), sizeof(Sound), sizeof(Project::sounds) / sizeof(Sound), "sound");
        if (s.empty()) s = in(offsetof(Project, fx), 1, offsetof(Project, loops) - offsetof(Project, fx), "from fx");
        return s.empty() ? "elsewhere" : s;
    }

    std::map<int, bool> down;
    template <class F>
    void sealed(F&& f) {
        const HeapSealed s;
        const long late = gLateAllocs;
        f();
        if (gLateAllocs != late) {
            fail("memory taken by a press, " + std::to_string(gLateAllocs - late) + " times");
            gLateAllocs = late;
        }
    }
    void press(Key k) {
        sealed([&] { ui->keyDown(k); });
    }
    void lift(Key k) {
        sealed([&] { ui->keyUp(k); });
    }
    void tap(Key k) {
        press(k);
        pass(4);
        lift(k);
    }
    void dots(Key k) {
        press(Key::Shift);
        tap(k);
        lift(Key::Shift);
    }   // everybody's half of a key
    void turn(int e, int d) {
        sealed([&] { ui->turn(e, d); });
    }
    void lane(int i, int ms) {
        sealed([&] { ui->layerDown(i, inst->blocks() + 1, (uint16_t)(i % kBlock)); });
        run(ms);
        sealed([&] { ui->layerUp(i); });
    }
    void send(midi::Type t, int ch, int a, int b) { in.push({t, (uint8_t)ch, (uint8_t)a, (uint8_t)b}); }

    // REC's page by its own gestures
    void records(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        if (ui->mode() != Mode::Record) dots(Key::Rec);
        if (ui->mode() != Mode::Record) return;
        if (rng() % 4 && !tp->playing) tap(Key::Play);
        if (rng() % 2) turn(2, 1);
        if (rng() % 2) turn(7, (int)(rng() % 9) - 4);
        for (int n = 3 + (int)(rng() % 12); n > 0; --n) {
            const int before = ui->recording().state;
            switch (rng() % 14) {
                case 0: turn(0, (int)(rng() % 7) - 3); break;
                case 1: turn(2, rng() % 4 ? 1 : -1); break;
                case 2: turn(7, (int)(rng() % 5) - 2); break;
                case 3: turn((int)(rng() % 8), (int)(rng() % 9) - 4); break;
                case 4: tap(Key::Rec); break;
                case 5: tap(rng() % 2 ? Key::Left : Key::Right); break;
                case 6: tap(Key::Clear); break;
                case 7:
                case 8:
                case 9:
                    tap(Key::Add);
                    reached["KEEP LAST"] += before != REC_DONE && ui->recording().state == REC_DONE;
                    break;
                case 10:
                case 11:
                    tap(Key::Ok);
                    reached["a take kept"] += before == REC_DONE && ui->recording().state == REC_IDLE;
                    if (const char* t = ui->toast(); t && strstr(t, "LANES")) ++reached[std::string("said ") + t];
                    break;
                case 12: undoes(rng() % 2); break;
                default:
                    if (const uint32_t k = rng() % 6; k < 2) tap(k ? Key::Stop : Key::Play);
                    else if (k == 2) {
                        tap(Key::Lane);
                        dots(Key::Rec);
                    } else lane((int)(rng() % kLanes), 15);
            }
            run((int)(rng() % 3 ? rng() % 200 : rng() % 6000));
            if (n % 3 == 0) draw();
        }
        StripPool& p = sv.pool;
        reached["the strip lent"] += p.lent;
        reached["the strip taken back"] += p.taken;
        reached["the strip became the take"] += p.became;
        reached["the take copied beside"] += p.beside;
        p.lent = p.taken = p.became = p.beside = 0;
    }
    // SOUNDS, `stop` stops right of FILES
    void shelf(std::mt19937& rng, int stop) {
        lane((int)(rng() % kLanes), 15);
        tap(Key::Lane);
        tap(Key::PartK);
        for (int n = 0; n < 40 && !ui->browse().files(); ++n) turn(0, -1);
        for (; stop > 0; --stop) turn(0, 1);
        run(100);
    }
    void twice(Key k, int apart) {
        tap(k);
        run(apart);
        tap(k);
    }
    void with(Key held) {   // and three bars
        press(held);
        tap(Key::Ok);
        lift(held);
    }
    // FILES: heard, tried in the beat, put on a lane, moved, deleted
    void digs(std::mt19937& rng, bool moves) {
        if (rng() % 3 && !tp->playing) tap(Key::Play);
        shelf(rng, 0);
        for (int n = 8 + (int)(rng() % 24); n > 0; --n) {
            const int kind = (int)(rng() % 14);
            if (kind < 4) tap(kind ? Key::Right : Key::Left);
            else if (kind < 6) turn(1, rng() % 3 ? 1 : -1);
            else if (kind < 7) turn(3 + (int)(rng() % 3), (int)(rng() % 5) - 2);
            else if (kind < 9) tap(Key::Ok);
            else if (kind < 10) undoes(rng() % 4 == 0);
            else if (kind < 11) with(Key::Clear), run(1500), with(Key::Clear);
            else if (kind < 12 && moves) {
                with(Key::Copy);
                turn(1, rng() % 2 ? 1 : -1);
                run(300);
                with(Key::Paste);
                turn(3, (int)(rng() % 4));   // NAME
                tap(Key::Ok);
                run(1500);
            } else if (kind < 13) lane((int)(rng() % kLanes), 15);
            else tap((Key)(rng() % (uint32_t)Key::Count));
            if (ui->mode() != Mode::Browse || !ui->browse().files()) {
                if (ui->shift()) lift(Key::Shift);
                if (rng() % 2) return;
                shelf(rng, 0);
            }
            reached["FILES"] += ui->browse().dig().count() > 0;
            reached["a WAV heard in FILES"] += ui->browse().dig().heard() >= 0;
            run((int)(rng() % 3 ? rng() % 250 : rng() % 1200));
            if (n % 4 == 0) draw();
        }
    }
    // A lane's sound saved, and YOURS
    void yours(std::mt19937& rng) {
        lane((int)(rng() % kLanes), 15);
        tap(viewOf(rng() % 2 ? Place::Body : Place::File).key);
        press(Key::Add);
        run(300);
        tap(Key::Ok);
        lift(Key::Add);
        reached["SAVE a sound"] += ui->mode() == Mode::Save;
        run(450);
        if (rng() % 2) turn((int)(rng() % 8), (int)(rng() % 5) - 2);
        twice(Key::Ok, 100);
        if (ui->mode() == Mode::Save) tap(Key::Lane);
        if (rng() % 2 && !tp->playing) tap(Key::Play);
        shelf(rng, 3);
        for (int n = 4 + (int)(rng() % 10); n > 0 && ui->mode() == Mode::Browse; --n) {
            reached["YOURS"] += ui->browse().yours() && ui->browseCount() > 0;
            switch (rng() % 8) {
                case 0: with(Key::Clear), run(100), with(Key::Clear); break;
                case 1:
                case 2: tap(Key::Ok); break;
                case 3: undoes(rng() % 3 == 0); break;
                case 4: lane((int)(rng() % kLanes), 15); break;
                case 5: turn(4 + (int)(rng() % 4), (int)(rng() % 9) - 4); break;
                default: tap(rng() % 3 ? Key::Right : Key::Left);
            }
            run((int)(rng() % 3 ? rng() % 200 : rng() % 1500));
        }
    }
    // TO SHARE, and the song in its folder opened
    void shares(std::mt19937& rng) {
        const size_t had = sv.songFiles.size();
        tap(Key::File);
        for (int n = 0; n < 60 && ui->slot() != kCardSlots; ++n) turn(4, 1);
        const int kind = ui->exportKind();
        for (int n = 0; n < kExportKinds; ++n) turn(6, 1);
        tap(Key::Ok);
        for (int n = 0; n < 400 && ui->exporting(); ++n) {
            if (rng() % 40 == 0) tap(rng() % 2 ? Key::Stop : (Key)(rng() % (uint32_t)Key::Count));
            pass(8);
        }
        if (ui->shift()) lift(Key::Shift);
        tap(Key::Shift);   // the name a packed song gets is kept for a power cut at the next key
        if (!ui->exporting())
            ui->exportSession().setKind(kind);   // an export of play() would have no such key after it
        if (sv.songFiles.size() == had || ui->exporting()) return;
        const Project& was = sv.forOthers;
        const std::string file = sv.moreFiles.back();   // written last
        ++reached["a song packed"];
        if (rng() % 3 == 0) return;
        if (rng() % 2 && tp->playing) tap(Key::Stop);
        const bool lands = !tp->playing && !sv.pulled && !sv.readFails;
        lib->songAt = file.c_str();   // while it is read (board/Card.cpp)
        shelf(rng, 0);
        for (int n = 0; n < 5; ++n) turn(1, -1), run(300);   // FOLDER, to the card's root
        for (size_t from = 0; from < file.size(); from = std::min(file.find('/', from), file.size() - 1) + 1) {
            const std::string row = file.substr(from, file.find('/', from) - from);
            const Dig& d = ui->browse().dig();
            for (int n = 0; n < d.count(); ++n) tap(Key::Left);
            for (int n = 0; n < d.count() && row != d.name(d.row()); ++n) tap(Key::Right);
            for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
                tap(Key::Ok);
                run(tp->playing && ui->browse().dig().state() != Dig::State::Reading ? 2500 : 300);
            }
        }
        lib->songAt = nullptr;
        if (!lands || ui->loadedSlot() != kFileRow) return;
        ++reached["a packed song opened"];
        const HeapOpen own;
        copyClean(*pj, *tp, sv, *other);
        if (const std::string apart = playApart(was, *other); !apart.empty())
            fail("packed and opened, the song plays other notes: " + apart);
        for (int l = 0; l < kSounds; ++l) {
            const auto file = [&](const Project& p) {
                const int i = p.sounds[l].params[0];
                if (!core::playsSample(p.sounds[l].engine) || i < 0 || i >= lib->count || lib->items[i].gone) return "";
                const char* const at = lib->items[i].path;
                return !at ? lib->items[i].name : strrchr(at, '/') ? strrchr(at, '/') + 1 : at;
            };
            const std::string a = file(was), b = file(*other);
            if (a.empty() != b.empty() || strncasecmp(a.c_str(), b.c_str(), a.rfind('.') == std::string::npos ? 0 : 3))
                fail("packed and opened, lane " + std::to_string(l + 1) + " has \"" + b + "\", not \"" + a + "\"");
        }
    }
    // Saved twice, and VERSION back to the save before
    void lastSave(std::mt19937& rng) {
        const int slot = (int)(rng() % 3);
        if (tp->playing && rng() % 3) tap(Key::Stop);
        for (int n = 0; n < 2; ++n) {
            tap(Key::Lane);
            turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            tap(Key::File);
            ui->slot_ = slot;
            press(Key::Shift);
            twice(Key::Ok, 300);
            lift(Key::Shift);
            run(100);
            if (ui->mode() != Mode::ProjectM) tap(Key::File);
        }
        ui->slot_ = slot;
        turn(2, -1);
        std::vector<uint8_t> was;
        {
            const HeapOpen own;
            was = sv.before[slot];
        }
        if (rng() % 4 == 0) undoes(false);
        const bool asked = ui->takesBefore();
        for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
            tap(Key::Ok);
            run(tp->playing ? 2500 : 100);
        }
        if (!asked || tp->playing || tp->song.waits() || ui->loadedSlot() != slot || sv.pulled || sv.readFails ||
            sv.fellBack || sv.peekMissing || sv.renamed || (damaged >> slot & 1))
            return;
        static Project now, then;
        const HeapOpen own;
        copyClean(*pj, *tp, sv, now);
        MemSource src(was);
        if (!readProject(src, *exportRoom, then, lib.get())) return fail("LAST SAVE cannot be read");
        fitted(then);
        memcpy(now.name, then.name, sizeof now.name);
        ++reached["LAST SAVE opened"];
        if (projectMark(now) != projectMark(then)) fail("LAST SAVE opened another song than the save before");
    }
    // ENVELOPE, turned for the lane or for a step
    void envelope(std::mt19937& rng) {
        const int l = (int)(rng() % kLanes);
        lane(l, 15);
        tap(Key::Lane);
        if (rng() % 2) {   // TYPE
            tap(Key::PartK);
            press(Key::Spare);
            turn(3, (int)(rng() % 9) - 4);
            run(200);
            lift(Key::Spare);
        }
        tap(viewOf(Place::Body).key);
        const auto on = [&] {
            Cell c[8];
            ui->settle();
            ui->cells(c);
            return !strcmp(c[4].label.c_str(), "ATTACK") && !strcmp(c[7].label.c_str(), "RELEASE");
        };
        for (int n = 0; n < 4 && !on(); ++n) tap(Key::Right);
        reached["ENVELOPE"] += on();
        for (int n = 4 + (int)(rng() % 12); n > 0; --n) {
            const bool step = rng() % 3 == 0;
            if (step) press(Key::StepK);
            if (step) lane((int)(rng() % kLanes), 15);
            turn(4 + (int)(rng() % 4), (int)(rng() % 41) - 20);
            if (step) lift(Key::StepK);
            if (rng() % 3 == 0) lane(l, (int)(rng() % 400));
            if (rng() % 6 == 0) undoes(rng() % 2);
            if (rng() % 6 == 0) tap(Key::Play);
            run((int)(rng() % 200));
        }
        draw();
    }
    // HARMONY to NEXT, and chords tied up there
    void next(std::mt19937& rng) {
        tap(Key::Lane);
        tap(viewOf(Place::Info).key);
        if (rng() % 2 && !tp->playing) tap(Key::Play);
        for (int n = 6 + (int)(rng() % 12); n > 0; --n) {
            const int had = progLength(pj->grounds[tp->pat].prog);
            for (int k = 0; k < 9 && rng() % 8; ++k) tap(Key::Right);
            turn(rng() % 2 ? 0 : (int)(rng() % 8), (int)(rng() % 7) - 3);
            reached["a chord added at NEXT"] += progLength(pj->grounds[tp->pat].prog) > had;
            if (rng() % 5 == 0) with(rng() % 2 ? Key::Clear : Key::Paste);
            if (rng() % 5 == 0) undoes(rng() % 2);
            if (rng() % 5 == 0) lane((int)(rng() % kLanes), 60);
            run((int)(rng() % 300));
        }
        draw();
    }
    // What 1.3 put on the card and on the pages. A move leaves saved songs with the name before, and what looks at
    // them then has nothing to compare: in one session of four
    void new13(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        switch (x.b % 9) {
            case 0:
            case 1:
            case 2: return digs(rng, moves);
            case 3:
            case 4: return yours(rng);
            case 5: return shares(rng);
            case 6: return lastSave(rng);
            case 7: return envelope(rng);
            default: return next(rng);
        }
    }
    // VARY's knobs on SOUNDS, while songs land from the wires
    void varies(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        tap(Key::PartK);
        for (int n = 4 + (int)(rng() % 10); n > 0; --n) {
            switch (rng() % 8) {
                case 0: turn((int)(rng() % 8), (int)(rng() % 9) - 4); break;
                case 1:
                case 2:
                case 3: turn(4 + (int)(rng() % 4), (int)(rng() % 21) - 6); break;
                case 4: tap(Key::Ok); break;
                case 5: undoes(rng() % 2); break;
                case 6: lane((int)(rng() % kLanes), 15); break;
                default:
                    if (!tp->playing) {
                        tap(Key::Play);
                        break;
                    }
                    midi::Control c;
                    tp->wires.set(Wire::SongChange, 1);
                    c.what = midi::Ctl::LoadSlot;
                    c.index = (uint8_t)(rng() % 3);
                    c.value = 0;
                    sealed([&] { ui->midiControl(c); });
                    ++reached["a song by the wire under VARY"];
            }
            run((int)(rng() % 3 ? rng() % 200 : rng() % 2500));
        }
    }
    void undoes(bool again) {
        if (again) press(Key::Shift);
        tap(Key::SongK);
        if (again) lift(Key::Shift);
    }
    void shore(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        if (tp->playing) tap(Key::Stop);
        dots(Key::Glob);
        if (x.b % 3 == 0) tap(Key::Right);
        ++reached[ui->onPorch() ? "the porch" : ui->onFinds() ? "FINDS" : "CREDITS"];
        if (x.b % 2) run(1500);
        for (int n = 4 + x.c % 12; n > 0; --n) {
            const int k = (int)(rng() % 16);
            if (k < kLanes) lane(k, 15);
            else if (k < 14) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else {
                draw();
                run((int)(rng() % 4000));
            }
            run((int)(rng() % 500));
        }
        if (ui->onPorch()) ++reached["the porch"];
    }
    void steps(const Act& x) {
        static constexpr Key kWith[] = {Key::Copy, Key::Paste, Key::Clear, Key::Right, Key::Left, Key::Up,
                                        Key::Down, Key::Ok,    Key::ModK,  Key::Spare, Key::Osc1, Key::Mute,
                                        Key::Play, Key::Rec,   Key::SongK, Key::Shift};
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        tap(viewOf(Place::Step).key);
        uint32_t held = 0;
        for (int n = 8 + x.c % 24; n > 0; --n) {
            const int k = (int)(rng() % 20);
            if (k >= 15) tap(kWith[rng() % (sizeof kWith / sizeof kWith[0])]);
            else if (k >= kLanes) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else {
                sealed([&] {
                    if (held >> k & 1) ui->layerUp(k);
                    else ui->layerDown(k, inst->blocks() + 1, (uint16_t)(k * 3));
                });
                held ^= 1u << k;
            }
            run((int)(rng() % 4 ? rng() % 60 : rng() % 500));
            if (n % 8 == 0) draw();
        }
        for (int k = 0; k < kLanes; ++k)
            if (held >> k & 1) sealed([&] { ui->layerUp(k); });
    }

    // doors held, SWAP and HOME among them, sometimes CUT turned under them
    void doors(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.b);
        tap(viewOf(Place::World).key);
        if (!tp->playing) tap(Key::Play);
        uint32_t held = 0;
        for (int n = 8 + x.c % 24; n > 0; --n) {
            const int k = (int)(rng() % 14);
            if (k >= kLanes) turn(k - kLanes, (int)(rng() % 41) - 20);
            else if (held >> k & 1) sealed([&] { ui->layerUp(k); });
            else sealed([&] { ui->layerDown(k, inst->blocks() + 1, (uint16_t)(k * 3)); });
            if (k < kLanes) held ^= 1u << k;
            pass((int)(rng() % (rng() % 4 ? 12 : 120)));   // a step at 120 BPM is 172 blocks
        }
        for (int k = 0; k < kLanes; ++k)
            if (held >> k & 1) {
                sealed([&] { ui->layerUp(k); });
                pass((int)(rng() % 6));
            }
    }
    // Hands off, no note is left held
    void keyboard(const Act& x) {
        static constexpr Key kWith[] = {Key::Add,  Key::Add,   Key::Add,  Key::Lane,  Key::Up,  Key::Down,
                                        Key::Left, Key::Right, Key::Play, Key::Stop,  Key::Rec, Key::Spare,
                                        Key::Mute, Key::SongK, Key::Osc1, Key::StepK, Key::Flt1};
        std::mt19937 rng((uint32_t)x.b << 16 | x.c);
        if (!ui->keysOn()) {
            tap(viewOf(Place::Colour).key);
            press(Key::Shift);
            tap(viewOf(Place::Notes).key);
            lift(Key::Shift);
        }
        if (x.a & 4) tap(Key::Add);
        reached["KEYS"] += ui->keysOn();
        uint32_t held = 0;
        for (int n = 8 + x.c % 24; n > 0; --n) {
            const int k = (int)(rng() % 20);
            if (k == 19) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else if (k == 18) {
                if (ui->shift()) lift(Key::Shift);
                else press(Key::Shift);
            } else if (k >= 15) tap(kWith[rng() % (sizeof kWith / sizeof kWith[0])]);
            else {
                const int l = k % kLanes;
                sealed([&] {
                    if (held >> l & 1) ui->layerUp(l);
                    else ui->layerDown(l, inst->blocks() + rng() % 2, (uint16_t)(rng() % kBlock));
                });
                held ^= 1u << l;
            }
            if (ui->litLane() >= 0) ++reached["a lit note"];
            if (rng() % 3) run((int)(rng() % 4 ? rng() % 60 : rng() % 900));
            if (n % 8 == 0) draw();
        }
        for (int l = 0; l < kLanes; ++l)
            if (held >> l & 1) sealed([&] { ui->layerUp(l); });
        if (ui->shift()) lift(Key::Shift);
        if (x.a & 1) return;
        switch (x.a / 8 % 4) {
            case 0: tap(Key::Lane); break;
            case 1:
                if (ui->litLane() >= 0) tap(Key::Add);
                else tap(Key::Lane);
                break;
            case 2:
                press(Key::Lane);
                lane(x.b % kLanes, 15);
                lift(Key::Lane);
                tap(Key::Lane);
                break;
            default:
                if (tp->playing) tap(Key::Stop);
                tap(Key::Stop);
        }
        run(200);
        if (ui->litLane() < 0 && !ui->exporting() && inst->sequencer()->handHolds())
            fail("a note of the lane keys has no end");
    }
    bool hasDepot() const { return pj->grounds[tp->pat].worlds[0].type == core::unit::Switchyard; }

    void play(const Act& x, int i) {
        const int a = x.a, b = x.b, c = x.c, kind = x.what % 156;
        const Key any = (Key)(b % (int)Key::Count);
        char t[96];
        snprintf(t, sizeof t, "action %d (%d %d %d %d %d)", i, x.what, a, b, c, x.wait);
        at = t;
        if (loud) {
            printf("%s on %s %d%s\n", t, ui->mode() == Mode::Save ? "SAVE" : viewOf(ui->place()).name, ui->face() + 1,
                   tp->playing ? ", playing" : "");
            fflush(stdout);
        }
        ++acts;
        if (takes && x.what >= 43000 && kind < 144) {
            if (x.what % 3) records(x);
            else varies(x);
        } else if (files && x.what >= 32000 && x.what < 43000 && kind < 144) new13(x);
        else if (kind < 40 && b % 5 == 0) keyboard(x);
        else if (kind < 40 && a % 3 && hasDepot()) doors(x);
        else if (kind < 40 && a % 3 && waits) {
            if (b & 1) shore(x);
            else steps(x);
        } else if (kind < 22)
            for (int n = a % 5; n >= 0; --n) {
                turn(b % 8, (c >> n) % 9 - 4);
                pass(3);
            }
        else if (kind < 30) {
            if (a & 1) press(Key::Shift);
            for (int n = 0; n < 3; ++n) turn((b >> n) % 8, (c >> n) % 7 - 3);
            if (a & 1) lift(Key::Shift);
        } else if (kind < 40) {
            const bool sh = a % 4 == 0;
            if (sh) press(Key::Shift);
            lane(b % kLanes, c % 3 ? 20 : c % 700);
            if (sh) lift(Key::Shift);
        } else if (kind < 52) {
            const ViewRow& v = viewOf((Place)(a % (int)Place::Count));
            if ((Place)(a % (int)Place::Count) != Place::Home) tap(v.key);
            else tap(Key::Lane);
            for (int n = b % 3; n > 0; --n) tap(Key::Right);
            for (int n = c % 4; n > 0; --n) turn((c >> n) % 8, (c >> (2 * n)) % 9 - 4);
        } else if (kind < 64) {
            const bool sh = a % 4 == 0;
            if (sh) press(Key::Shift);
            press(any);
            run(c % 8 ? 15 : c % 1200);
            if (any != Key::Shift || !sh) lift(any);
            if (sh) lift(Key::Shift);
        } else if (kind < 78) {
            static constexpr Key kHeld[] = {Key::Rec,   Key::Mute,  Key::Fill,  Key::StepK, Key::StepK, Key::Spare,
                                            Key::Lane,  Key::Copy,  Key::Paste, Key::ModK,  Key::Glob,  Key::Info,
                                            Key::Shift, Key::Clear, Key::PartK, Key::File};
            const Key h = kHeld[a % (int)(sizeof kHeld / sizeof kHeld[0])];
            const bool sh = b % 5 == 0;
            if (sh) press(Key::Shift);
            press(h);
            run(c % 60);
            for (int n = b % 4; n >= 0; --n) {
                const int d = (c >> n) + 37 * n;
                if ((b >> (3 + n)) & 1) lane(d % kLanes, 15);
                else if ((b >> (7 + n)) & 1) turn(d % 8, d / 8 % 9 - 4);
                else if (d % 7 == 0) send(midi::Type::ControlChange, d % 16, d % 120, d / 7 % 128);
                else if ((Key)(d % (int)Key::Count) != h && (Key)(d % (int)Key::Count) != Key::Shift)
                    tap((Key)(d % (int)Key::Count));
                run(d % 40);
            }
            lift(h);
            if (sh) lift(Key::Shift);
        } else if (kind < 84) {
            for (int n = a % 6; n >= 0; --n) {
                const int d = b * 7 + n * c;
                const midi::Type ty = (midi::Type)(d / 3 % 12);
                send(ty, (d >> 5) % 16, (d >> 9) % 128, (d >> 3) % 128);
                if (ty == midi::Type::NoteOn && d % 5) {
                    run(d % 50);
                    send(midi::Type::NoteOff, (d >> 5) % 16, (d >> 9) % 128, 0);
                }
                pass(4);
            }
        } else if (kind < 85) {
            if (a % 3) {
                leader(*tp, 1);
                pass(4);
                send(b % 4 ? midi::Type::Start : midi::Type::Continue, 0, 0, 0);
            }
            for (int n = 0; n < 24 + a % 100; ++n) {
                send(midi::Type::Clock, 0, 0, 0);
                pass(4 + b % 12);
            }
            if (c % 3) {
                send(midi::Type::Stop, 0, 0, 0);
                pass(4);
            }
            if (c % 5) leader(*tp, 0);
        } else if (kind < 86) {
            tap(kOpens[b % kOpenKeys]);
            press(Key::Info);
            turn(a % 8, 1);
            lift(Key::Info);
            for (int n = 0; n < 6; ++n) {
                send(midi::Type::ControlChange, c % 16, 20 + c % 60, (b >> n) % 128);
                run(30);
            }
        } else if (kind < 90) {
            const HeapOpen own;
            switch (a % 7) {
                case 0: sv.pulled = !sv.pulled; break;
                case 1: sv.saveFails = !sv.saveFails; break;
                case 2: sv.deleteFails = !sv.deleteFails; break;
                case 3: sv.readFails = !sv.readFails; break;
                case 4:
                    sv.fellBack = !sv.fellBack;
                    sv.peekMissing = b % 4;
                    break;
                case 5:
                    if (auto& f = sv.card[b % 4]; !f.empty())
                        f[(size_t)c * 131 % f.size()] ^= (uint8_t)(1 << b % 8), damaged |= 1u << b % 4;
                    break;
                case 6:
                    sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = sv.fellBack = false;
                    sv.peekMissing = 0;
                    break;
            }
        } else if (kind < 92) {
            if (!tp->playing) tap(Key::Play);
            run(a % 2500);
        } else if (kind < 94) {
            if (a & 1) tap(Key::Glob);
            tap(Key::Rec);
            if (!tp->playing) tap(Key::Play);
            run(b % 1500);
        } else if (kind < 97) {
            for (int n = a % 8; n >= 0; --n) {
                tap(Key::SongK);
                if (ui->asking()) {
                    run(400);
                    tap(Key::SongK);
                }
            }
            for (int n = b % 5; n > 0; --n) {
                press(Key::Shift);
                tap(Key::SongK);
                lift(Key::Shift);
            }
            atItsSlot();
        } else if (kind < 99) {
            tap(Key::File);
            if (c % 4 == 0) turn(5, c / 4 % 9 - 4);
            turn(4, a % 11 - 5);
            const bool sh = b % 3 == 0;
            std::vector<uint8_t> was[kCardSlots];
            {
                const HeapOpen own;
                for (int s = 0; s < kCardSlots; ++s) was[s] = sv.card[s];
            }
            static Project left;
            const bool takes = ui->recKeeps();
            {
                const HeapOpen own;
                copyClean(*pj, *tp, sv, left);
            }
            const auto okKey = [&] {
                if (sh) press(Key::Shift);
                tap(Key::Ok);
                if (sh) lift(Key::Shift);
            };
            okKey();
            if (ui->asking()) {
                run(300);
                okKey();
            }   // without SHIFT the second one would load
            const HeapOpen own;
            for (int s = 0; s < kCardSlots; ++s)
                if (sv.card[s] != was[s] && !sv.card[s].empty()) savedPlays(s, sh ? nullptr : &left, takes);
        } else if (kind < 100) run(2500);
        else if (kind < 106) {
            press(Key::StepK);
            for (int n = a % 4; n >= 0; --n) {
                turn((b >> n) % 8, (c >> n) % 21 - 10);
                run(20);
                if (n == 1 && c % 3 == 0) tap(kOpens[b % kOpenKeys]);
            }
            if (a % 5 < 3) {
                tap(Key::Glob);
                tap(Key::Ok);
            }
            lift(Key::StepK);
            if (a % 5 > 2)
                for (int n = b % 8; n >= 0; --n) {
                    send(midi::Type::ControlChange, 0, midi::ControlMap::kMorphCC, n ? (c >> n) % 128 : 0);
                    run(c % 200);
                }
            else {
                press(Key::Glob);
                for (int n = 0; n < cap::kHandSlots; ++n)
                    if (pj->hand[n] >= kMintBase) lane(n, 15);
                lift(Key::Glob);
                run(b % 2000);
            }
        } else if (kind < 110) {
            if (tp->playing) tap(Key::Stop);
            dots(Key::Lane);
            if (a % 3 == 0) {
                for (int n = 0; n < 8; ++n) turn(n, (b >> n) % 5 - 2);
                tap(Key::Ok);
            } else {
                press(Key::Lane);
                for (int n = a % 6; n >= 0; --n) lane((b >> (2 * n)) % kLanes, 15);
                lift(Key::Lane);
                for (int n = 0; n < 8; ++n) turn(n, (c >> n) % 5 - 2);
            }
            if (a & 8) tap(Key::Rec);
            tap(Key::Play);
            run(c % 3000);
        } else if (kind < 116 && tp->songPlaying) {
            if (!ui->taking() && a % 3) tap(Key::Rec);
            if (c % 3 == 0) press(Key::Shift);
            tap(kOpens[b % kOpenKeys]);
            lift(Key::Shift);
            for (int n = a % 12; n >= 0; --n) {
                turn((c >> n) % 8, (b >> n) % 5 - 2);
                run(30 + c % 90);
            }
            press(Key::Mute);
            lane(b % kLanes, 15);
            lift(Key::Mute);
            run(c % 4000);
        } else if (kind < 120) {
            tap(Key::File);
            for (int n = 0; n < 60 && ui->slot() != kCardSlots; ++n) turn(4, 1);
            turn(5, a % 5 - 2);
            turn(6, b % 5 - 2);
            tap(Key::Ok);
            for (int n = c % 60; n > 0 && ui->exporting(); --n) pass(1);
        } else if (kind < 126) {
            tap(Key::PartK);
            press(Key::Spare);
            for (int n = 0; n < 1 + b % 5; ++n) {
                turn(3, a % 2 ? 1 : -1);
                run(c % 3 ? 20 : 200);
            }
            for (int n = c % 4; n > 0; --n) {
                turn(3, a % 2 ? -1 : 1);
                run(a % 3 * 90);
            }
            lift(Key::Spare);
            if (c % 5 == 0) tap(Key::SongK);
            if (b % 3 == 0)
                for (int n = b / 3 % 14; n > 0; --n) turn(0, 1);
            for (int n = 0; n < 4; ++n) {
                turn((b >> n) % 5, (c >> n) % 9 - 4);
                run(20);
            }
            if (a % 4) tap(Key::Ok);
        }
        // the governor takes voices and detail away, and gives them back
        else if (kind < 130)
            cpu = a % 3 ? 0.0f : (float)(b % 130) * 0.01f;
        else if (kind < 134) {
            tap(Key::Lane);
            dots(Key::PartK);
            if (a % 3 == 0) {
                for (int n = 0; n < 80; ++n) turn(4, 1);
                turn(1, b % 5);
                turn(2, c % 9 - 4);
                tap(Key::Ok);
                if (b % 3) tap(Key::Ok);
            } else {
                turn(a % 2 ? 4 : 5, b % 19 - 9);
                const bool sh = c % 3 == 0;
                if (sh) press(Key::Shift);
                tap(Key::Ok);
                if (sh) lift(Key::Shift);
            }
            if (c % 4 == 0) {
                for (int i = 0; i < 2; ++i) {
                    press(Key::Clear);
                    tap(Key::Ok);
                    lift(Key::Clear);
                }
                run(b % 300);
                if (a & 1) tap(Key::SongK);
            }
        } else if (kind < 137) {
            tap(Key::Lane);
            tap(Key::PartK);
            for (int n = 0; n < 40; ++n) turn(0, -1);
            turn(0, 1);
            for (int n = a % 4; n >= 0; --n) {
                lane((b >> n) % kLanes, 15);
                turn(4, (c >> n) % 9 - 4);
                tap(Key::Ok);
                run(c % 900);
            }
        } else if (kind < 140) {
            tap(Key::Glob);
            for (int n = 0; n < cap::kHandSlots; ++n)
                if (pj->hand[n] >= kMintBase) {
                    press(Key::Glob);
                    lane(n, 15);
                    lift(Key::Glob);
                    break;
                }
            for (int n = a % 9; n > 0; --n) tap(Key::Right);
            press(Key::Copy);
            tap(Key::Ok);
            lift(Key::Copy);
            if (b % 3 == 0) {
                tap(Key::File);
                turn(4, c % 9 - 4);
                tap(Key::Ok);
                if (ui->asking()) tap(Key::Ok);
                tap(Key::Glob);
            }
            press(Key::Paste);
            tap(Key::Ok);
            lift(Key::Paste);
        } else if (kind < 143) {
            pj->hand[a % cap::kHandSlots] = kDeck[b % kDeckCards].id;
            if (c % 3)
                for (const auto& d : kDeck)
                    if (!strcmp(d.name, "Another Drummer")) pj->hand[a % cap::kHandSlots] = d.id;
            if (!tp->playing) tap(Key::Play);
            for (int n = b % 3; n >= 0; --n) {
                press(Key::Glob);
                lane(a % cap::kHandSlots, 15);
                lift(Key::Glob);
                run(1000 + c % 3000);
            }
        } else if (kind < 147) {
            if (!tp->playing) tap(Key::Play);
            dots(Key::Lane);
            for (int n = a % 4; n >= 0; --n) {
                turn(7, (b >> n) % 9 - 4);
                if ((a >> (4 + n)) & 1) tap(Key::SongK);
                else tap(Key::Ok);
                run((c >> n) % 5 ? (c >> n) % 1500 : 4000);
            }
        } else if (kind < 151) {
            if (tp->playing) tap(Key::Stop);
            if (pj->rowLen) {
                tap(Key::File);
                ui->slot_ = kNewRow + a % (kFactoryProjects - 1);
                for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
                    tap(Key::Ok);
                    run(50);
                }
            }
            dots(Key::Lane);
            press(Key::Rec);
            tap(Key::Play);
            lift(Key::Rec);
            for (int n = 2 + b % 6; n > 0; --n) {
                static constexpr Key kWith[] = {Key::Lane, Key::Lane, Key::Mute, Key::Glob};
                const Key h = kWith[(c >> n) % 4];
                press(h);
                lane((b >> n) % kLanes, 15);
                lift(h);
                if (c % 3 == 0) {
                    press(Key::Fill);
                    run(300);
                    lift(Key::Fill);
                }
                turn((a >> n) % 8, (b >> n) % 5 - 2);
                run((c >> n) % 5000);
            }
            if (a % 4) tap(Key::Stop);
        } else if (kind < 153) {
            const int slot = b % 4;
            sv.pulled = sv.saveFails = false;
            if (a % 3 == 1) {
                cardOut(a / 3, b, c);
                atItsSlot();
                return check();
            }
            const HeapOpen own;
            sv.card[slot].clear();
            tap(Key::File);
            ui->slot_ = slot;
            press(Key::Shift);
            tap(Key::Ok);
            lift(Key::Shift);
            if (ui->asking()) {
                press(Key::Shift);
                tap(Key::Ok);
                lift(Key::Shift);
            }
            if (!sv.card[slot].empty()) {
                savedPlays(slot);
                if (c % 3 == 0) {
                    ui->slot_ = slot;
                    for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
                        tap(Key::Ok);
                        run(50);
                    }
                }
            }
        } else if (kind < 155) {
            press(Key::Shift);
            tap(Key::Rec);
            lift(Key::Shift);
            turn(2, a % 3 ? -1 : 1);
            tap(Key::Rec);
            run(200 + c % 800);
            if (b % 3 == 0) tap(Key::Rec);
            tap(kOpens[b % kOpenKeys]);
            ++reached["REC left with a take"];
        } else {
            lane(b % kLanes, 15);
            tap(Key::Lane);
            tap(viewOf(Place::Notes).key);
            for (int n = 0; n < 6; ++n) {
                turn(6 + n % 2, (c >> n) % 21 - 10);
                run(b % 200);
            }
        }
        if (ui->shift()) lift(Key::Shift);
        run(x.wait % 4 ? x.wait % 60 : x.wait % 600);
        if (ui->exporting() && x.wait % 3 == 0) {
            tap(Key::Stop);
            run(20);
        }
        if (x.wait % 3 == 0) draw();
        check();
    }

    uint32_t damaged = 0;   // a bit for each slot whose file was
    // The card goes out while songs are left for others, and it or another comes back
    void cardOut(int a, int b, int c) {
        const auto load = [&](int row) {
            if (ui->mode() != Mode::ProjectM) tap(Key::File);
            ui->slot_ = row;
            for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
                tap(Key::Ok);
                run(300);
            }
            run(tp->playing ? 2500 : 200);
        };
        if (a % 2) {
            if (tp->playing) tap(Key::Stop);
        } else if (!tp->playing) tap(Key::Play);
        load(b % 5 ? b % 4 : kNewRow);
        const int left = c / 3 % 4 ? 1 + c % 3 : 0;   // 0: the song from the slot is still there when the card goes
        for (int n = left; n > 0; --n) {
            if (n == left - a / 2 % 2) {
                sv.pulled = true;
                ui->cardNews(Toast::NoCard);
            }
            tap(Key::Lane);
            turn(1, 1);
            if ((c >> n) & 1) {
                StepCore& here = pj->grounds[tp->pat % kGrounds].steps[(b >> n) % 16];
                setStepOn(here, !stepOn(here));
                ui->undoing().more();
            }
            run(700);
            load((b >> n) % 3 ? kNewRow + (b >> n) % 3 : (b >> n) % 4);
        }
        if (!sv.pulled) {
            sv.pulled = true;
            ui->cardNews(Toast::NoCard);
        }
        if (c % 5 == 0 || !left) {
            const HeapOpen own;
            std::swap(sv.card[0], sv.card[1]);
            std::swap(sv.left[0], sv.left[1]);
            damaged |= damaged & 3 ? 3 : 0;
        }
        run(500);
        sv.pulled = false;
        ui->refreshCard();
        ui->cardNews(Toast::None);
        run(b % 2 ? 1500 : 20);
        atItsSlot();
        for (int n = 1 + a / 4 % 4; n > 0; --n) {
            tap(Key::SongK);
            if (ui->asking()) {
                run(400);
                tap(Key::SongK);
            }
            run(tp->playing ? 2500 : 200);
            atItsSlot();
        }
        ++reached["the card out while songs are left"];
    }
    // A stopped song waits to fit its Grounds while REC waits for PLAY (Ui::fitGround): fit them as copyClean does
    static void fitted(Project& pj) {
        for (int g = 0; g < kGrounds; ++g) fitBars(pj, g, barsToFit(pj, g));
    }

    // What the panel calls a slot's saved song is what the slot has, or SAVE overwrites another without a word
    void atItsSlot() {
        const int slot = ui->loadedSlot();
        if (sv.readFails || sv.fellBack || sv.peekMissing || sv.renamed) return;
        if (slot < 0 || (damaged >> slot & 1) || sv.pulled || ui->exporting() || tp->song.waits() || ui->edited() ||
            sv.card[slot].empty())
            return;
        static Project now, then;
        const HeapOpen own;
        copyClean(*pj, *tp, sv, now);
        MemSink mine;
        writeProject(now, mine, lib.get());
        MemSource a(mine.bytes), b(sv.card[slot]);
        if (!readProject(a, *exportRoom, now, lib.get()) || !readProject(b, *exportRoom, then, lib.get())) {
            fail("the song of slot " + std::to_string(slot + 1) + " cannot be read");
            return;
        }
        fitted(then);
        ++reached["a song held against its slot"];
        memcpy(now.name, then.name, sizeof now.name);   // a refused save leaves the name it was to get
        if (projectMark(now) != projectMark(then))
            fail("the panel has it as the saved song of slot " + std::to_string(slot + 1) +
                 ", and the slot has another");
    }

    // Stopped and left alone, the card has the song, without what a card, TEMP or a slot's kit has on it (Ui::keepWork)
    void rest() {
        if (ui->exporting() || ui->recording().state == REC_TAKING) return;
        const bool out = sv.pulled, full = sv.saveFails;
        const int recorder = ui->recording().state;
        sv.saveFails = false;
        if (tp->playing) tap(Key::Stop);
        else if (full) tap(Key::Shift);   // a card that refused is asked again at the next key
        if (tp->playing) return;
        run(1000);   // keepWork waits for 0.8 s of rest
        if (out) {
            sv.pulled = false;
            ui->cardNews(Toast::None);
            run(1000);
        }   // main.cpp, cardStartedAgain
        sv.pulled = out;
        sv.saveFails = full;
        if (ui->recording().state != recorder) return;   // it heard a sound: nothing is kept during a take
        static Project now, clean;
        copyClean(*pj, *tp, sv, clean);
        if (performing(*tp)) now = clean;
        else {   // Panel::clean fits a Ground's length once no REDO is there: that is all the two may differ in
            now = *pj;
            for (int g = 0; g < kGrounds; ++g) fitBars(now, g, barsToFit(now, g));
            if (projectMark(now) != projectMark(clean)) {
                fail(
                    "stopped, something is on the song that performing() does not know of: the card gets it as the player's own");
                return;
            }
            now = *pj;
        }
        MemSink song;
        {
            const HeapOpen own;
            writeProject(now, song, lib.get());
        }
        ++reached["the card looked at after STOP"];
        const std::vector<uint8_t>& card = sv.work.empty() ? started : sv.work;
        if (song.bytes == card) return;
        static Project kept;
        {
            const HeapOpen own;
            MemSource a(card), b(song.bytes);
            if (!readProject(a, *exportRoom, kept, lib.get()) || !readProject(b, *exportRoom, now, lib.get())) {
                fail("stopped and left alone, the card has a song that cannot be read");
                return;
            }
        }
        // a library phrase that no lane plays is not the player's: app/ProjectMark.h
        if (projectMark(kept) == projectMark(now) || (sv.renamed && playApart(kept, now).empty())) return;
        size_t i = 0;
        while (((const uint8_t*)&kept)[i] == ((const uint8_t*)&now)[i]) ++i;
        char t[240];
        snprintf(
            t, sizeof t,
            "stopped and left alone, the card has %s song from byte %zu: %s (recorder %d, TEMP held %d, waiting %d, kit waiting %d)",
            sv.work.empty() ? "no" : "another", i, where(i).c_str(), ui->recording().state, ui->tempHeld(),
            tempPending(tp->temp), kitPending(tp->kit));
        fail(t);
    }

    // Slot `s`, read back, plays what is here, or the song a load `left`, but for its name; `takes`: a take went into
    // its row first
    void savedPlays(int s, const Project* left = nullptr, bool takes = false) {
        static Project now, then;
        if (left) now = *left;
        else copyClean(*pj, *tp, sv, now);
        MemSource src(sv.card[s]);
        int missing = 0;
        if (!readProject(src, *exportRoom, then, lib.get(), &missing)) {
            fail("the song saved cannot be read");
            return;
        }
        fitted(then);
        if (takes && left)
            memcpy((void*)&now.moves, &then.moves, offsetof(Project, rowLoop) - offsetof(Project, moves));
        const std::string apart = playApart(now, then);
        ++reached[left ? "a song that left played" : "a saved song played"];
        if (!apart.empty())
            fail((left ? "the song a load left has other notes in its slot: "
                       : "saved and loaded, it plays other notes: ") +
                 apart);
        if (!left) return;
        memcpy(now.name, then.name, sizeof(now.name));
        if (projectMark(now) != projectMark(then)) fail("the song a load left is another in its slot");
    }
    void demoLanes(float* peak) {
        cpu = 0.0f;
        sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = sv.fellBack = false;
        tap(Key::Lane);
        tap(Key::File);
        ui->slot_ = kDemoRow;
        for (int i = 0; i < 3 && (i == 0 || ui->asking()); ++i) {
            tap(Key::Ok);
            pass(4);
        }
        tap(Key::Lane);
        run(3000);
        for (int l = 0; l < kLanes; ++l) {
            ui->layerDown(l, inst->blocks() + 1, 0);
            peak[l] = 0.0f;
            float x[kBlock], y[kBlock];
            for (int b = 0; b < 400; ++b, samples += kBlock) {
                if (b % 12 == 0) {
                    sv.now = 1000 + (uint32_t)(samples * 1000 / (uint64_t)kRate);
                    ui->tick();
                }
                if (b == 200) ui->layerUp(l);
                inst->watch();
                inst->beginBlock();
                inst->render(x, y, kBlock);
                for (int i = 0; i < kBlock; ++i) peak[l] = std::max(peak[l], std::max(fabsf(x[i]), fabsf(y[i])));
            }
            run(1500);
        }
    }

    // But for what the device works out by itself: resting sounds and amps, slices, loop joins, and a Ground's bit for
    // a lock that is gone
    void undoAll() {
        static Project was, now;
        const auto song = [&](Project& o) {
            copyClean(*pj, *tp, sv, o);
            o.idle = o.ampHeld = 0;
            memset((void*)o.slices, 0, sizeof o.slices);
            memset((void*)o.loops, 0, sizeof o.loops);
            for (Ground& g : o.grounds) memset(g.locked, 0, sizeof g.locked);
        };
        const auto step = [&](bool again) {
            if (again) press(Key::Shift);
            for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) {
                if (n) run(300);
                tap(Key::SongK);
            }
            if (again) lift(Key::Shift);
        };
        tap(Key::Lane);
        run(1500);   // what a TEMP kept becomes a gesture once the hands have rested
        song(was);
        int back = 0, again = 0;
        for (int left = ui->undoing().undos(); ui->undoing().top(); ++back) {   // the oldest may be spent
            step(false);
            if (ui->undoing().undos() >= left) {
                fail("UNDO stays where it is, with " + std::to_string(left) + " left");
                return;
            }
            left = ui->undoing().undos();
        }
        for (int left = ui->undoing().redos(); left && again < back; ++again) {
            step(true);
            if (ui->undoing().redos() >= left) {
                fail("REDO stays where it is, with " + std::to_string(left) + " left");
                return;
            }
            left = ui->undoing().redos();
        }
        reached["a change undone and done again"] += again;
        if (again != back) fail(std::to_string(back) + " changes undone, " + std::to_string(again) + " done again");
        song(now);
        const uint8_t *a = (const uint8_t*)&was, *b = (const uint8_t*)&now;
        size_t i = 0;
        while (i < sizeof(Project) && a[i] == b[i]) ++i;
        if (i < sizeof(Project))
            fail("all undone and done again, the song is another at byte " + std::to_string(i) + ": " + where(i));
    }

    void finish() {
        at = "the end";
        reached["a song kept a part a pass while it played"] += sv.packed;
        if (sv.packTorn) fail("a song kept while it played is not all of one moment");
        for (int i = 0; i < 400 && ui->exporting(); ++i) {
            press(Key::Stop);
            pass(1);
            lift(Key::Stop);
        }
        if (ui->exporting()) fail("EXPORT does not end");
        for (int i = 0; i < 128; ++i) {
            for (int ch = 0; ch < 16; ++ch) {
                if (!(i % 4) && ch == 0) pass(2);
                send(midi::Type::NoteOff, ch, i, 0);
                if (ch % 8 == 7) pass(1);
            }
        }
        for (int ch = 0; ch < 16; ++ch) {
            send(midi::Type::ControlChange, ch, 64, 0);
            pass(1);
        }
        if (tp->playing) tap(Key::Stop);
        tap(Key::Stop);
        if (tp->playing) fail("STOP does not stop it");
        const auto sounding = [&] {
            for (int l = 0; l < kSounds; ++l)
                if (inst->activeVoices(l))
                    return "lane " + std::to_string(l + 1) + " (engine " + std::to_string(pj->sounds[l].engine) +
                        ") still sounds";
            for (int ch = 0; ch < 16; ++ch)
                for (int n = 0; n < 128; ++n)
                    if (outNotes[ch][n])
                        return "MIDI note " + std::to_string(n) + ", sent on channel " + std::to_string(ch + 1) +
                            ", has no end";
            return std::string();
        };
        run(500);
        int most = 100;   // seconds: a STRING at its longest rings for forty
        for (int l = 0; l < kSounds; ++l) {
            if (pj->sounds[l].engine != core::unit::Sampler || pj->sounds[l].params[0] < 0) continue;
            const SampleItem& it = lib->items[pj->sounds[l].params[0]];
            most = std::max(most, (int)(32 * (uint64_t)it.length / std::max(it.rate, 1u)));   // five octaves down
        }
        for (int i = 0; i < 2 * most && !sounding().empty(); ++i) run(500);
        if (!sounding().empty()) fail(sounding() + " " + std::to_string(most) + " s after STOP");
        if (inst->aheadHeld()) fail("a prebuilt patch is still held");
        sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = false;
        undoAll();
        draw();
        check();
        MemSink once, twice;
        writeProject(*pj, once, lib.get());
        MemSource src(once.bytes);
        int missing = 0;
        if (!readProject(src, *exportRoom, *copy, lib.get(), &missing)) {
            fail("the song does not come back from the card");
            return;
        }
        writeProject(*copy, twice, lib.get());
        if (once.bytes != twice.bytes) {
            size_t i = 0;
            while (i < once.bytes.size() && i < twice.bytes.size() && once.bytes[i] == twice.bytes[i]) ++i;
            fail("the song comes back from the card as another: " + std::to_string(once.bytes.size()) + " and " +
                 std::to_string(twice.bytes.size()) + " bytes, apart from " + std::to_string(i));
            if (loud)
                for (size_t k = 0; k < sizeof(Project); ++k)
                    if (((const uint8_t*)pj.get())[k] != ((const uint8_t*)copy.get())[k]) {
                        printf("  first at %zu: %s\n", k, where(k).c_str());
                        break;
                    }
        }
        copyClean(*pj, *tp, sv, *copy);
        sv.pulled = sv.saveFails = false;
        if (!sv.saveSlot(0, *copy)) fail("the song cannot be saved");
        else savedPlays(0);
        static const std::vector<float> fresh = [] {
            std::vector<float> v(kLanes);
            Player p(0);
            p.demoLanes(v.data());
            return v;
        }();
        setSampleLib(lib.get());
        onCard = &sv;
        float peak[kLanes];
        demoLanes(peak);
        for (int l = 0; l < kLanes; ++l)
            if (fresh[l] > 0.02f && peak[l] < fresh[l] * 0.1f) {
                char t[120];
                snprintf(t, sizeof t, "after it, lane %d of the demo peaks at %.4f, not %.4f", l + 1, (double)peak[l],
                         (double)fresh[l]);
                fail(t);
            }
    }
};

constexpr int kRestEach = 4;   // in every other session: a STOP keeps the hands from what takes a while to come
bool session(uint32_t seed, const std::vector<Act>& v, bool rests = true) {
    rests = rests && seed % 2;
    Player p(seed);
    for (size_t i = 0; i < v.size() && !p.bad; ++i) {
        p.play(v[i], (int)i);
        if (rests && !p.bad && v[i].wait % kRestEach == 0) p.rest();
    }
    if (!p.bad) p.finish();
    return !p.bad;
}

// As the board plays it, and with every sound looked at in every block: a difference is a change nobody named
// (Instrument::findMoved). A process each, so that nothing is left over.
std::vector<uint32_t> hearing(uint32_t seed, const std::vector<Act>& v, bool all, bool whole) {
    std::vector<uint32_t> out;
    FILE* f = tmpfile();
    if (!f) return out;
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        alarm(600);
        everywhere = all;
        out.reserve(size_t{1} << 23);
        heard = &out;
        static Player& p = *new Player(seed);
        for (size_t i = 0; i < v.size() && !p.bad; ++i) p.play(v[i], (int)i);
        if (whole && !p.bad) p.finish();
        fwrite(out.data(), 4, out.size(), f);
        fflush(f);
        fflush(stdout);
        exit(p.bad ? 1 : 0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    // it failed by itself: nothing to compare
    if (!WIFEXITED(status) || WEXITSTATUS(status)) {
        fclose(f);
        return out;
    }
    rewind(f);
    for (uint32_t h; fread(&h, 4, 1, f) == 1;) out.push_back(h);
    fclose(f);
    return out;
}
bool soundsTheSame(uint32_t seed, int n, bool whole = true) {   // whole: its end too (STOP, all undone, the demo)
    const std::vector<Act> v = actsOf(seed, n);
    const std::vector<uint32_t> told = hearing(seed, v, false, whole), all = hearing(seed, v, true, whole);
    if (loud) printf("seed %u: %zu and %zu blocks\n", seed, told.size(), all.size());
    if (!told.empty() && told == all) return true;
    size_t b = 0;
    while (b < told.size() && b < all.size() && told[b] == all[b]) ++b;
    printf(
        "  seed %u, %d actions: from block %zu of %zu it is another sound than with every sound looked at in every block (long_play_test both %u 1 %d)\n",
        seed, n, b, all.size(), seed, n);
    return false;
}

bool failsAlone(uint32_t seed, const std::vector<Act>& v) {
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        const int null = open("/dev/null", O_WRONLY);
        dup2(null, 1);
        dup2(null, 2);
        alarm(120);
        _exit(session(seed, v) ? 0 : 1);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return !WIFEXITED(status) || WEXITSTATUS(status) != 0;
}
// Failures that long plays found, shrunk: a kit over a card that then goes; the name of a kit that came off; a door let
// go right after SWAP; the REC screen left with a take running; a new song that needs a slot; first, a take too long
// for a lane on three of them
bool foundBefore() {
    files = false;
    takes = true;
    const bool lanes = session(19100001,
                               {{61686, 4559, 34070, 31978, 52471},
                                {56086, 14838, 29783, 24939, 21301},
                                {7983, 12147, 31964, 15706, 52264},
                                {40714, 36251, 28976, 43229, 20638},
                                {50129, 42431, 61275, 47995, 54134},
                                {32628, 54871, 62298, 4572, 30501},
                                {52688, 53731, 47607, 41822, 39959},
                                {54614, 58575, 21716, 29078, 13488},
                                {59110, 53775, 36715, 16221, 62415},
                                {53834, 15349, 14666, 64735, 28991}},
                               false);
    takes = false;
    return lanes &&
        session(73002,
                {{146, 29359, 51092, 31868, 477},
                 {97, 12452, 45507, 51696, 22786},
                 {119, 44412, 1018, 39370, 16066},
                 {153, 12630, 3869, 3110, 43419},
                 {146, 36178, 41435, 3799, 11663},
                 {27, 48289, 65297, 18988, 46616},
                 {120, 3579, 6198, 48083, 36501},
                 {114, 20479, 42393, 55172, 25667}},
                false) &&
        session(9601,
                {{145, 55725, 22458, 7135, 9447},
                 {86, 1897, 3055, 58429, 28615},
                 {148, 38137, 62813, 38987, 982},
                 {85, 55812, 42059, 14065, 24185},
                 {144, 48898, 1743, 2758, 54083},
                 {102, 11566, 39025, 62147, 60807},
                 {148, 22007, 34954, 19550, 20303},
                 {41, 3376, 58326, 43577, 56907},
                 {144, 51506, 27358, 12672, 41999},
                 {106, 58909, 17668, 31001, 15258}},
                false) &&
        session(651, {{15, 63347, 41626, 25800, 11648}}, false) && session(9, {{154, 1, 1, 400, 1}, {0, 3, 2, 5, 0}}) &&
        session(8002,
                {{62, 25498, 63324, 34105, 33246}, {74, 32737, 21603, 965, 36306}, {97, 48683, 50974, 43782, 59433}},
                false);
}
int shrink(uint32_t seed, int n) {
    std::vector<Act> v = actsOf(seed, n);
    if (!failsAlone(seed, v)) {
        printf("seed %u: %d actions, none fails\n", seed, n);
        return 0;
    }
    for (size_t cut = v.size() / 2; cut; cut /= 2)
        for (size_t from = v.size(); from > 0;) {
            from = from > cut ? from - cut : 0;
            std::vector<Act> less = v;
            less.erase(less.begin() + (long)from, less.begin() + (long)std::min(from + cut, less.size()));
            if (failsAlone(seed, less)) v = less;
        }
    printf("seed %u: %zu actions of %d are enough:\n", seed, v.size(), n);
    fflush(stdout);
    loud = true;
    session(seed, v);
    return 1;
}

}   // namespace

int main(int argc, char** argv) {
    // Before cardFiles(): each play makes its own folder of presets. Seeds: a card and a TEMP let go and heard late;
    // lanes worked out again that had not moved
    if (argc < 2) {
        takes = files = false;
        for (const auto& [s, n] : {std::pair{520u, 8}, {33022u, 34}, {34022u, 24}})
            if (!soundsTheSame(s, n, false)) ++fails;
        takes = files = true;
    }
    if (argc > 2 && !strcmp(argv[1], "shrink")) cardFiles();
    if (argc > 2 && !strcmp(argv[1], "shrink")) return shrink((uint32_t)atol(argv[2]), argc > 3 ? atoi(argv[3]) : 400);
    if (argc > 2 && !strcmp(argv[1], "both")) {
        loud = getenv("DBOY_LOUD") != nullptr;
        const uint32_t from = (uint32_t)atol(argv[2]);
        const int n = argc > 3 ? atoi(argv[3]) : 1, each = argc > 4 ? atoi(argv[4]) : 60;
        for (uint32_t s = from; s < from + (uint32_t)n; ++s)
            if (!soundsTheSame(s, each)) ++fails;
        printf("%d sessions played both ways: %d sound different\n", n, fails);
        return fails ? 1 : 0;
    }
    cardFiles();
    const uint32_t seed = argc > 1 ? (uint32_t)atol(argv[1]) : 1;
    const int sessions = argc > 2 ? atoi(argv[2]) : 3, each = argc > 3 ? atoi(argv[3]) : 32;
    loud = getenv("DBOY_LOUD") != nullptr;
    for (uint32_t s = seed; s < seed + (uint32_t)sessions; ++s) {
        alarm(60 + (unsigned)each);   // a session that never comes back is stopped, and the last line names it
        if (sessions == 1 || getenv("DBOY_SEEDS")) {
            printf("seed %u\n", s);
            fflush(stdout);
        }
        if (!session(s, actsOf(s, each))) {
            ++fails;
            printf("  seed %u, %d actions: long_play_test shrink %u %d\n", s, each, s, each);
        }
    }
    if (argc < 2 && !foundBefore()) {
        ++fails;
        printf("  one found before\n");
    }
    if (getenv("DBOY_REACHED"))
        for (const auto& [name, n] : reached) printf("%8ld  %s\n", n, name.c_str());
    printf("%d sessions, %ld actions, %.0f s of sound, %ld frames drawn: %d failed\n", sessions, acts,
           (double)blocks * kBlock / kRate, frames, fails);
    return fails ? 1 : 0;
}
