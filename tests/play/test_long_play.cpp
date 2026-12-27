// The whole instrument played at random, for as long as you like: the panel, the sequencer, the sound engine, the effects, the screen, MIDI, the
// recorder, EXPORT and a card that is pulled, fills up and hands back damaged files. Built with the address and undefined-behaviour checks. After
// every action the song must be valid (sanitize changes nothing in it), the sound finite and no louder than full scale, the audio let go of, and no
// memory taken (the board's heap is sealed after start-up). Every song saved plays the same notes once it is loaded. Now and then it is stopped and the
// hands come off: the card has the song then, as a power cut would find it. After STOP everything falls silent,
// every MIDI note sent is ended, UNDO to the start and REDO to the end give the same song, it comes back from the card as it was, and the demo
// loaded then sounds on every lane as on a fresh start.
//
//   ctest --test-dir tests/build -R long_play     a few short sessions
//   tools/long_play.sh [minutes] [first seed]     long ones on every core; prints the seed of each that fails, and its shortest list of actions
//   long_play_test <seed> [sessions] [actions]    those sessions
//   long_play_test both <seed> [sessions] [actions]   those sessions, each played twice for the sound to be the same (hearing)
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
#include "audio/Instrument.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "midi/ControlMap.h"
#include "midi/MidiTypes.h"
#include "app/Finds.h"
#include "app/Performers.h"
#include "app/Sequencer.h"

namespace {

constexpr int kBlock = 32;   // the board's audio block (Global.h I2S_BLOCK_SIZE)
constexpr double kRate = 44100.0;
constexpr float kFull = 1.0001f;   // full scale: the limiter's ceiling, and rounding

int fails = 0;
long acts = 0, blocks = 0, frames = 0;
std::map<std::string, long> reached;   // what the hands got to, so a feature nobody reaches any more is seen (printed with DBOY_REACHED=1)
bool loud = false;   // name every action as it is played

// The song's parts, the kits and the alternates the card holds: read once, only read from then on
struct CardFiles {
    std::vector<std::vector<uint8_t>> kits;   // the files: a kit is read against the samples a card has
    KitAlts alts;
    CardFiles() {
        shippedPresets();
        alts.init(new KitAltRow[cap::kKitAltRows], cap::kKitAltRows);
        const std::string dir = std::string(DBOY_PLAY_DIR) + "/../../content/kits/", made = std::string(DBOY_PLAY_DIR) + "/../../content/made/kits/";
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
        if (kits.empty()) { printf("FAIL no kits in %s\n", made.c_str()); exit(1); }
    }
};
const CardFiles& cardFiles() { static const CardFiles* c = new CardFiles; return *c; }

struct NoFiles : audio::ExportFiles {   // EXPORT's files: counted, and thrown away
    bool fails = false;
    size_t written = 0;
    bool open(const char*, const char*) override { return !fails; }
    bool write(const void*, size_t n) override { written += n; return !fails; }
    bool rewrite(uint32_t, const void*, size_t) override { return !fails; }
    bool close(bool) override { return !fails; }
};

// The MIDI socket: the notes sent and not ended yet
int outNotes[16][128];
bool midiOut(const uint8_t* b, int n) {
    for (; n >= 3; b += 3, n -= 3) {   // (a clock is one byte)
        const int ch = b[0] & 15, what = b[0] >> 4;
        if (what == 9 && b[2]) ++outNotes[ch][b[1] & 127];
        if (what == 8 || (what == 9 && !b[2])) outNotes[ch][b[1] & 127] = 0;
    }
    return true;
}

// Every note the sequencer starts, for two songs that should be one
struct Notes : NoteSink {
    std::vector<uint32_t> n;
    int32_t noteOn(const NoteStart& s, int) override {
        n.insert(n.end(), {(uint32_t)s.tick, (uint32_t)s.lane << 24 | (uint32_t)(uint8_t)s.pitch << 16 | (uint32_t)(uint8_t)s.slice << 8 | (uint32_t)(s.vel01 * 127.0f + 0.5f)});
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};
// What `pj` plays from PLAY, a second or two in each Ground or `bars` of its song (`ground` -1)
std::vector<uint32_t> notesOf(const Project& from, int ground, int bars) {
    static Project pj;   // (a song that plays moves its own values)
    pj = from;
    const std::unique_ptr<Transport> tp(new Transport);
    Notes out;
    const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
    if (ground < 0) { tp->songPlaying = 1; tp->startRow = 0; }
    else tp->pat = (uint8_t)ground;
    tp->playing = 1;
    const int steps = bars * cap::kStepsPerBar;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < steps; ++b) seq->process(256, (uint32_t)b * 6);
    return out.n;
}
// Where two songs first play apart; empty: nowhere
std::string playApart(const Project& a, const Project& b) {
    for (int g = a.rowLen ? -1 : 0; g < kGrounds; ++g) {
        const int bars = g < 0 ? 24 : 2 * a.grounds[g].bars;
        if (notesOf(a, g, bars) != notesOf(b, g, bars)) return g < 0 ? "the song" : "Ground " + std::to_string(g + 1);
    }
    return "";
}

struct PlayServices : HostServices {   // the board's services: HostServices' card, and a real engine, recorder and EXPORT
    audio::Instrument* inst = nullptr;
    audio::Recorder recorder;
    std::vector<int16_t> takeRoom = std::vector<int16_t>(12 * 44100);
    std::unique_ptr<audio::SongExport> exporter;
    bool rendering = false;
    NoFiles files;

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
    void previewPreset(int part, int p) override { const HeapOpen files; if (presetLoad(p)) inst->previewPreset(part, p); }   // (the host reads files with the C library)
    void previewOver() override { inst->endTrial(); }
    int activeVoices(int p) override { return inst->activeVoices(p); }
    float cpuLoad() override { return inst->cpuLoad(); }
    int degradeLevel() override { return inst->degradeLevel(); }
    void setAutoDegrade(bool on) override { inst->setAutoDegrade(on); }
    void throwSend(int l, int s, bool on) override { inst->throwSend(l, s, on); }
    void slotOn(int s, bool on) override { inst->slotOn(s, on); }
    void insertOn(int l, bool on) override { inst->insertOn(l, on); }
    void stopAllSound() override { inst->stopAllSound(); }

    bool recAvailable() override { return true; }
    void recListen(const RecSettings& s, bool on) override {
        recorder.setSource(s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output);
        recorder.setMonitor(on ? s.monitor / 127.0f : 0.0f);
        recorder.setListening(on);
    }
    bool recStart(const RecSettings& s) override {
        audio::Recorder::Config c;
        c.source = s.source == 0 ? audio::Recorder::Line : audio::Recorder::Output;
        c.channel = s.channel;
        c.autoCapture = s.autoCapture != 0;
        c.threshold = powf(10.0f, s.thresholdDb / 20.0f);
        c.stopSeconds = kRecStops[s.stop < kRecStopChoices ? s.stop : 0];
        c.bars = s.need ? kRecBars[s.bars] : 0;
        c.rate = (uint32_t)kRate;
        recorder.start(takeRoom.data(), (uint32_t)takeRoom.size(), c);
        return true;
    }
    void recStop() override { recorder.stop(); }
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
    }
    int recKeep() override {
        if (recorder.state() != audio::Recorder::Done) return -1;
        recorder.clear();
        return saveFails || pulled ? -1 : recNext;
    }
    void recDiscard() override { recorder.stop(); recorder.clear(); }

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
};

float cpu = 0.0f;   // the load the engine is told
constexpr Key kOpens[] = {Key::Osc1, Key::Osc2, Key::Sub, Key::Flt1, Key::Flt2, Key::Grit, Key::ModK, Key::Mixer, Key::Info, Key::Lane, Key::PartK};   // keys that open pages
constexpr int kOpenKeys = sizeof kOpens / sizeof kOpens[0];

struct Act { uint16_t what, a, b, c, wait; };
std::vector<Act> actsOf(uint32_t seed, int n) {
    std::mt19937 rng(seed);
    std::vector<Act> v;
    for (int i = 0; i < n; ++i) v.push_back({(uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng(), (uint16_t)rng()});
    return v;
}

// Effects in the lanes' slots, as many as run at once, each with values of its own; two AMPs among them, which is all there are to lend
void laneEffects(Project& pj, uint32_t seed) {
    std::mt19937 rng(seed + 77);
    for (int i = 0; i < cap::kLaneFxRunning; ++i) {
        fx::lane::Record& r = pj.sounds[i % kLanes].slots.rec[i / kLanes];
        const fx::lane::EffectDesc& d = i < 2 ? *fx::lane::find(core::unit::LaneAmp) : *fx::lane::at((int)(rng() % (uint32_t)fx::lane::count()));
        r = {};   // (the demo's bell has a DELAY here, with more values than most)
        r.effect = d.id;
        for (int k = 0; k < d.nParams; ++k) r.v[k] = (int16_t)(d.params[k].lo + (int)(rng() % (uint32_t)(d.params[k].hi - d.params[k].lo + 1)));
    }
}

// SWITCHYARD in slot A of every Ground, with the lanes that can aboard: its doors are for the hands (Player::doors)
void depot(Project& pj, uint32_t seed) {
    std::mt19937 rng(seed + 1723);
    for (Ground& g : pj.grounds) {
        WorldSetup& w = g.worlds[0];
        w = WorldSetup{};
        w.type = core::unit::Switchyard;
        for (uint8_t& k : w.knobs) k = (uint8_t)(rng() % 128);
        for (LaneHead& h : g.lanes) if (canRide(h) && rng() % 4) setRide(h, 1);
    }
}

// Every block's sound in a hash that goes on from block to block, for hearing() to compare two plays of one session.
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
    std::string at;   // the action being played
    std::vector<uint8_t> started;   // the song it began on, which the card need not have
    bool bad = false;
    bool waits = false;   // the hands go to the shores and to STEPS' held keys

    explicit Player(uint32_t seed) {
        static std::vector<int16_t> store(kFactoryFrames);
        static const SampleLib* factory = [] { SampleLib* l = new SampleLib; buildFactorySamples(*l, store.data(), store.size()); return l; }();
        *lib = *factory;
        if (seed & 1) fillCard(*lib, paths, seed & 4 ? kMaxSamples - lib->count : 2500);   // a card full of samples, none of them read yet
        setSampleLib(lib.get());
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
        static Kit* const room = new Kit[cap::kKitBank];   // the card's kits, and room for the ones this player keeps
        sv.kitBank.init(room, cap::kKitBank);
        for (const std::vector<uint8_t>& b : cardFiles().kits) {
            MemSource src(b);
            if (sv.kitBank.next() && readKit(src, *copy, *sv.kitBank.next(), lib.get())) sv.kitBank.add();
        }
        sv.hasKits = true;
        waits = seed % 4 == 1;
        if (waits && seed & 4) for (const FindRow& r : kFindRows) sv.finds += std::to_string(r.id) + " LAST NIGHT\n";   // every one of them found: the porch
        sv.seed = seed * 2654435761u + 1;
        sv.canKeepPlaying = seed & 2;
        sv.packEvery = 8;
        sv.inst = inst.get();
        for (int s = 0; s < 3; ++s) { makeFactoryProject((int)((seed + (uint32_t)s) % kFactoryProjects), *copy); sv.saveSlot(s, *copy); }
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
        ui->phrases();   // (the factory's bank is made at the first look, on the host)
        ui->startedOn({(int16_t)kDemoRow, false});
        { gfx::Canvas cv(arena.data(), arena.size()); gfx::drawScreen(cv, *ui); }   // (and the pictures' tables)
        pass(8);
        { MemSink song; writeProject(*pj, song, lib.get()); started = song.bytes; }
        at = "the start, before any action: the test's own setup";
        check();
    }
    ~Player() { setSampleLib(nullptr); }

    void fail(const std::string& why) {
        if (!bad) printf("FAIL %s: %s\n", at.c_str(), why.c_str());
        bad = true;
    }

    // One pass of the board's main loop (main.cpp), with `n` audio blocks after it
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
        ui->tick();
        { const HeapOpen files; hotSet.step(*pj, cardFiles().alts); }
        inst->setLivePart(ui->part());
        inst->watch();
        inst->prebuild();
        if (inst->fxFault()) { fail("an effect went non-finite"); inst->clearFx(); }
        if (inst->voicesGone()) fail("a lane ended its voices: an engine's sound was no number (EngineLanes::endGone silences it before the output, so it is asked for here)");
        float l[kBlock], r[kBlock];
        uint32_t rx[2 * kBlock];
        for (int b = 0; b < n; ++b, samples += kBlock) {
            if (sv.rendering) continue;   // (EXPORT has the instrument: the board plays silence)
            inst->beginBlock();
            inst->render(l, r, kBlock);
            ++blocks;
            if (const uint32_t m = inst->unnamed()) { char t[120]; snprintf(t, sizeof t, "a block moved sounds or effects (%x) and did not say so (Sequencer::moved)", m); fail(t); }
            for (uint32_t& w : rx) w = (samples / 20000 & 1) ? (uint32_t)noise() >> 2 : 0;   // the line input: noise that comes and goes
            for (int i = 0; i < kBlock; ++i)
                if (!(fabsf(l[i]) <= kFull && fabsf(r[i]) <= kFull)) { char t[80]; snprintf(t, sizeof t, "the sound is at %g, %g", (double)l[i], (double)r[i]); fail(t); break; }
            sv.recorder.block(rx, l, r, kBlock, inst->barNow(kBlock));
            if (heard && heard->size() < heard->capacity()) {   // (its room is taken before: nothing may take memory here)
                uint32_t h = heard->empty() ? 2166136261u : heard->back(), w = 0;
                for (const float* side : {l, r}) for (int i = 0; i < kBlock; ++i) { memcpy(&w, side + i, 4); h = (h ^ w) * 16777619u; }
                heard->push_back(h);
            }
        }
        if (gLateAllocs != late) { fail("memory taken while playing, " + std::to_string(gLateAllocs - late) + " times"); gLateAllocs = late; }
    }
    void run(int ms) { for (int left = (int)(ms * kRate / 1000 / kBlock); left > 0; left -= 12) pass(left < 12 ? left : 12); }

    void draw() {
        const HeapSealed sealed;
        const long late = gLateAllocs;
        ui->settle();
        gfx::Canvas cv(arena.data(), arena.size());
        gfx::drawScreen(cv, *ui);
        ++frames;
        if (cv.overflowed()) fail("the display list overflowed");
        if (gLateAllocs != late) { fail("memory taken to draw"); gLateAllocs = late; }
    }
    void check() {
        if (const int s = ui->loadedSlot(); s >= kCardSlots || (s < kDemoRow && s != kNoSlot)) fail("the song is from a row there is not: " + std::to_string(s));
        static Project now;
        now = *pj;
        if (tp->songKit.on) putKitPart(now, *tp->songKit.home);   // (the song's kit is on: the player's own sounds are what a save writes, and what the locks are for)
        *copy = now;
        { const HeapOpen own; sanitize(*copy); }
        for (size_t g = 0; g < sizeof pj->grounds / sizeof pj->grounds[0]; ++g)   // (Ground::locked may keep a bit for a lock that is gone, never lack one)
            for (int i = 0; i < cap::kLanes; ++i) copy->grounds[g].locked[i] |= now.grounds[g].locked[i];
        if (memcmp((const void*)copy.get(), (const void*)&now, sizeof(Project))) {
            const uint8_t *a = (const uint8_t*)copy.get(), *b = (const uint8_t*)&now;
            size_t i = 0;
            while (a[i] == b[i]) ++i;
            fail("the song is not valid at byte " + std::to_string(i) + ": " + where(i) + ", " + std::to_string(b[i]) + " should be " + std::to_string(a[i]));
        }
        ++reached[std::string("page ") + (ui->mode() == Mode::Save ? "SAVE" : viewOf(ui->place()).name) + " " + std::to_string(ui->face() + 1)];
        for (const Sound& so : pj->sounds) ++reached["engine " + std::to_string(so.engine)];
        for (const Ground& g : pj->grounds) for (const WorldSetup& w : g.worlds) ++reached["world " + std::to_string(w.type)];
        const std::pair<const char*, int> seen[] = {{"a take's knob moves", pj->moves.n}, {"a take's changes", pj->nRowEvents}, {"a song", pj->rowLen}, {"a minted card", pj->mints}, {"cards on the table", tp->cards.any()},
            {"the song plays", tp->songPlaying}, {"another song on the bar", tp->song.landed}, {"a song made by playing", tp->draft.on}, {"TEMP", ui->tempHeld()}, {"THROW", ui->thrown(0) | ui->thrown(1)}, {"a learned knob", ui->controllers().count()},
            {"EXPORT", ui->exporting()}, {"RECORDER", sv.recorder.state() != audio::Recorder::Idle}, {"a clock from outside", tp->playing && tp->clockExt}, {"solo", tp->solo}, {"a Round", ui->rowRound()}, {"a Round over what plays", tp->rowNext != RowNext::None}, {"a sound on trial", ui->trying() >= 0}, {"a kit of the player's", sv.kitWrites}, {"a kit deleted", sv.kitDeletes}, {"fewer voices for the CPU", sv.degradeLevel()}};
        for (const auto& [name, n] : seen) reached[name] += n != 0;
        for (int s = 0; s < kTableSlots; ++s) reached["card " + std::to_string(tp->cards.idAt((CardSlot)s))] += tp->cards.idAt((CardSlot)s) != 0;
        for (const LaneHead& h : pj->grounds[tp->pat].lanes) { reached["LEAN"] += h.lean != 0; reached["LILT"] += h.accent != 0; }
        for (int i = 0; i < pj->rowLen; ++i) reached["a song slot on a kit"] += pj->row[i].kit != 0;
        if (sv.held) fail("the audio is held " + std::to_string(sv.held) + " times");
    }
    static std::string where(size_t i) {
        const auto in = [&](size_t from, size_t each, size_t n, const char* what) { return i >= from && i < from + each * n ? what + std::string(" ") + std::to_string((i - from) / each) + " byte " + std::to_string((i - from) % each) : std::string(); };
        std::string s = in(offsetof(Project, grounds), sizeof(Ground), sizeof(Project::grounds) / sizeof(Ground), "Ground");
        if (s.empty()) s = in(offsetof(Project, sounds), sizeof(Sound), sizeof(Project::sounds) / sizeof(Sound), "sound");
        if (s.empty()) s = in(offsetof(Project, fx), 1, offsetof(Project, loops) - offsetof(Project, fx), "from fx");
        return s.empty() ? "elsewhere" : s;
    }

    // ---- the hands
    std::map<int, bool> down;
    template <class F>
    void sealed(F&& f) {
        const HeapSealed s;
        const long late = gLateAllocs;
        f();
        if (gLateAllocs != late) { fail("memory taken by a press, " + std::to_string(gLateAllocs - late) + " times"); gLateAllocs = late; }
    }
    void press(Key k) { sealed([&] { ui->keyDown(k); }); }
    void lift(Key k) { sealed([&] { ui->keyUp(k); }); }
    void tap(Key k) { press(k); pass(4); lift(k); }
    void turn(int e, int d) { sealed([&] { ui->turn(e, d); }); }
    void lane(int i, int ms) { sealed([&] { ui->layerDown(i, inst->blocks() + 1, (uint16_t)(i % kBlock)); }); run(ms); sealed([&] { ui->layerUp(i); }); }
    void send(midi::Type t, int ch, int a, int b) { in.push({t, (uint8_t)ch, (uint8_t)a, (uint8_t)b}); }

    // INFO's shores: a rhythm knocked on the lane keys, with rests long enough for the answer, and the places looked through
    void shore(const Act& x) {
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        if (tp->playing) tap(Key::Stop);
        tap(viewOf(Place::Info).key);
        for (int n = 0; n < 4 && !ui->onKnock() && !ui->onFinds(); ++n) tap(Key::Right);
        if (x.b % 3 == 0) tap(Key::Right);
        ++reached[ui->onKnock() ? "the knock" : ui->onPorch() ? "the porch" : ui->onFinds() ? "FINDS" : "INFO, no shore"];
        if (x.b % 2) run(1500);
        for (int n = 4 + x.c % 12; n > 0; --n) {
            const int k = (int)(rng() % 16);
            if (k < kLanes) lane(k, 15);
            else if (k < 14) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else { draw(); run((int)(rng() % 4000)); }
            run((int)(rng() % 500));
        }
        if (ui->onPorch()) ++reached["the porch"];
    }
    // STEP: its keys held, together, over a knob, another key and a line that passes
    void steps(const Act& x) {
        static constexpr Key kWith[] = {Key::Copy, Key::Paste, Key::Clear, Key::Right, Key::Left, Key::Up, Key::Down, Key::Ok, Key::ModK, Key::Spare, Key::Osc1, Key::Mute, Key::Play, Key::Rec, Key::SongK, Key::Shift};
        std::mt19937 rng((uint32_t)x.a << 16 | x.c);
        tap(viewOf(Place::Step).key);
        uint32_t held = 0;
        for (int n = 8 + x.c % 24; n > 0; --n) {
            const int k = (int)(rng() % 20);
            if (k >= 15) tap(kWith[rng() % (sizeof kWith / sizeof kWith[0])]);
            else if (k >= kLanes) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else { sealed([&] { if (held >> k & 1) ui->layerUp(k); else ui->layerDown(k, inst->blocks() + 1, (uint16_t)(k * 3)); }); held ^= 1u << k; }
            run((int)(rng() % 4 ? rng() % 60 : rng() % 500));
            if (n % 8 == 0) draw();
        }
        for (int k = 0; k < kLanes; ++k) if (held >> k & 1) sealed([&] { ui->layerUp(k); });
    }

    // The ten lane keys on SWITCHYARD's page, down and up at any moment while it plays: doors held, SWAP and HOME among them, sometimes CUT turned under them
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
            pass((int)(rng() % (rng() % 4 ? 12 : 120)));   // (a step at 120 BPM is 172 blocks)
        }
        for (int k = 0; k < kLanes; ++k) if (held >> k & 1) { sealed([&] { ui->layerUp(k); }); pass((int)(rng() % 6)); }
    }
    // KEYS and its lit notes: keys down and up at any moment, over a page, a lane, an octave, STOP, REC and TEMP. Hands off, no note is left held
    void keyboard(const Act& x) {
        static constexpr Key kWith[] = {Key::Add, Key::Add, Key::Add, Key::Lane, Key::Up, Key::Down, Key::Left, Key::Right, Key::Play, Key::Stop, Key::Rec, Key::Spare, Key::Mute, Key::SongK, Key::Osc1, Key::StepK, Key::Flt1};
        std::mt19937 rng((uint32_t)x.b << 16 | x.c);
        if (!ui->keysOn()) { tap(viewOf(Place::Colour).key); press(Key::Shift); tap(viewOf(Place::Notes).key); lift(Key::Shift); }
        if (x.a & 4) tap(Key::Add);
        reached["KEYS"] += ui->keysOn();
        uint32_t held = 0;
        for (int n = 8 + x.c % 24; n > 0; --n) {
            const int k = (int)(rng() % 20);
            if (k == 19) turn((int)(rng() % 8), (int)(rng() % 9) - 4);
            else if (k == 18) { if (ui->shift()) lift(Key::Shift); else press(Key::Shift); }
            else if (k >= 15) tap(kWith[rng() % (sizeof kWith / sizeof kWith[0])]);
            else {
                const int l = k % kLanes;
                sealed([&] { if (held >> l & 1) ui->layerUp(l); else ui->layerDown(l, inst->blocks() + rng() % 2, (uint16_t)(rng() % kBlock)); });
                held ^= 1u << l;
            }
            if (ui->litLane() >= 0) ++reached["a lit note"];
            if (rng() % 3) run((int)(rng() % 4 ? rng() % 60 : rng() % 900));   // (or in the same pass)
            if (n % 8 == 0) draw();
        }
        for (int l = 0; l < kLanes; ++l) if (held >> l & 1) sealed([&] { ui->layerUp(l); });
        if (ui->shift()) lift(Key::Shift);
        if (x.a & 1) return;   // (what is lit plays on into what comes next)
        switch (x.a / 8 % 4) {
        case 0: tap(Key::Lane); break;
        case 1: if (ui->litLane() >= 0) tap(Key::Add); else tap(Key::Lane); break;
        case 2: press(Key::Lane); lane(x.b % kLanes, 15); lift(Key::Lane); tap(Key::Lane); break;
        default: if (tp->playing) tap(Key::Stop); tap(Key::Stop);
        }
        run(200);
        if (ui->litLane() < 0 && !ui->exporting() && inst->sequencer()->handHolds()) fail("a note of the lane keys has no end");
    }
    bool hasDepot() const { return pj->grounds[tp->pat].worlds[0].type == core::unit::Switchyard; }

    void play(const Act& x, int i) {
        const int a = x.a, b = x.b, c = x.c, kind = x.what % 156;
        const Key any = (Key)(b % (int)Key::Count);
        char t[96];
        snprintf(t, sizeof t, "action %d (%d %d %d %d %d)", i, kind, a, b, c, x.wait);
        at = t;
        if (loud) { printf("%s on %s %d%s\n", t, ui->mode() == Mode::Save ? "SAVE" : viewOf(ui->place()).name, ui->face() + 1, tp->playing ? ", playing" : ""); fflush(stdout); }
        ++acts;
        if (kind < 40 && b % 5 == 0) keyboard(x); else
        if (kind < 40 && a % 3 && hasDepot()) doors(x); else
        if (kind < 40 && a % 3 && waits) { if (b & 1) shore(x); else steps(x); } else
        if (kind < 22) for (int n = a % 5; n >= 0; --n) { turn(b % 8, (c >> n) % 9 - 4); pass(3); }
        else if (kind < 30) { if (a & 1) press(Key::Shift); for (int n = 0; n < 3; ++n) turn((b >> n) % 8, (c >> n) % 7 - 3); if (a & 1) lift(Key::Shift); }
        else if (kind < 40) { const bool sh = a % 4 == 0; if (sh) press(Key::Shift); lane(b % kLanes, c % 3 ? 20 : c % 700); if (sh) lift(Key::Shift); }
        else if (kind < 52) {   // a page, and its faces
            const ViewRow& v = viewOf((Place)(a % (int)Place::Count));
            if ((Place)(a % (int)Place::Count) != Place::Home) tap(v.key); else tap(Key::Lane);
            for (int n = b % 3; n > 0; --n) tap(Key::Right);
            for (int n = c % 4; n > 0; --n) turn((c >> n) % 8, (c >> (2 * n)) % 9 - 4);
        }
        else if (kind < 64) { const bool sh = a % 4 == 0; if (sh) press(Key::Shift); press(any); run(c % 8 ? 15 : c % 1200); if (any != Key::Shift || !sh) lift(any); if (sh) lift(Key::Shift); }
        else if (kind < 78) {   // a key held, and something done with it
            static constexpr Key kHeld[] = {Key::Rec, Key::Mute, Key::Fill, Key::StepK, Key::StepK, Key::Spare, Key::Lane, Key::Copy, Key::Paste, Key::ModK, Key::Glob, Key::Info, Key::Shift, Key::Clear, Key::PartK, Key::File};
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
                else if ((Key)(d % (int)Key::Count) != h && (Key)(d % (int)Key::Count) != Key::Shift) tap((Key)(d % (int)Key::Count));
                run(d % 40);
            }
            lift(h);
            if (sh) lift(Key::Shift);
        }
        else if (kind < 84) {   // MIDI in
            for (int n = a % 6; n >= 0; --n) {
                const int d = b * 7 + n * c;
                const midi::Type ty = (midi::Type)(d / 3 % 12);
                send(ty, (d >> 5) % 16, (d >> 9) % 128, (d >> 3) % 128);
                if (ty == midi::Type::NoteOn && d % 5) { run(d % 50); send(midi::Type::NoteOff, (d >> 5) % 16, (d >> 9) % 128, 0); }
                pass(4);
            }
        }
        else if (kind < 85) {   // a clock from outside, now and then with the song following it: GLOBAL's CLOCK
            if (a % 3) { leader(*tp, 1); pass(4); send(b % 4 ? midi::Type::Start : midi::Type::Continue, 0, 0, 0); }
            for (int n = 0; n < 24 + a % 100; ++n) { send(midi::Type::Clock, 0, 0, 0); pass(4 + b % 12); }
            if (c % 3) { send(midi::Type::Stop, 0, 0, 0); pass(4); }
            if (c % 5) leader(*tp, 0);
        }
        else if (kind < 86) {   // a controller that learns a knob, and turns it
            tap(kOpens[b % kOpenKeys]);
            press(Key::Info); turn(a % 8, 1); lift(Key::Info);
            for (int n = 0; n < 6; ++n) { send(midi::Type::ControlChange, c % 16, 20 + c % 60, (b >> n) % 128); run(30); }
        }
        else if (kind < 90) {   // the card
            const HeapOpen own;
            switch (a % 7) {
                case 0: sv.pulled = !sv.pulled; break;
                case 1: sv.saveFails = !sv.saveFails; break;
                case 2: sv.deleteFails = !sv.deleteFails; break;
                case 3: sv.readFails = !sv.readFails; break;
                case 4: sv.fellBack = !sv.fellBack; sv.peekMissing = b % 4; break;
                case 5: if (auto& f = sv.card[b % 4]; !f.empty()) f[(size_t)c * 131 % f.size()] ^= (uint8_t)(1 << b % 8), damaged |= 1u << b % 4; break;   // a bit gone bad
                case 6: sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = sv.fellBack = false; sv.peekMissing = 0; break;
            }
        }
        else if (kind < 92) { if (!tp->playing) tap(Key::Play); run(a % 2500); }
        else if (kind < 94) { if (a & 1) tap(Key::Glob); tap(Key::Rec); if (!tp->playing) tap(Key::Play); run(b % 1500); }   // a take
        else if (kind < 97) {   // back, and on again
            for (int n = a % 8; n >= 0; --n) { tap(Key::SongK); if (ui->asking()) { run(400); tap(Key::SongK); } }
            for (int n = b % 5; n > 0; --n) { press(Key::Shift); tap(Key::SongK); lift(Key::Shift); }
            atItsSlot();
        }
        else if (kind < 99) {   // PROJECTS: a row, loaded or saved
            tap(Key::File);
            if (c % 4 == 0) turn(5, c / 4 % 9 - 4);   // (a Starter Pack)
            turn(4, a % 11 - 5);
            const bool sh = b % 3 == 0;
            std::vector<uint8_t> was[kCardSlots];
            { const HeapOpen own; for (int s = 0; s < kCardSlots; ++s) was[s] = sv.card[s]; }
            static Project left;
            const bool takes = ui->recKeeps();
            { const HeapOpen own; copyClean(*pj, *tp, sv, left); }
            const auto okKey = [&] { if (sh) press(Key::Shift); tap(Key::Ok); if (sh) lift(Key::Shift); };
            okKey();
            if (ui->asking()) { run(300); okKey(); }   // (without SHIFT the second one would load)
            const HeapOpen own;
            for (int s = 0; s < kCardSlots; ++s) if (sv.card[s] != was[s] && !sv.card[s].empty()) savedPlays(s, sh ? nullptr : &left, takes);
        }
        else if (kind < 100) run(2500);
        else if (kind < 106) {   // TEMP: knobs turned in one hold, sent home, kept as a card of its own or left to MORPH's pedal
            press(Key::StepK);
            for (int n = a % 4; n >= 0; --n) { turn((b >> n) % 8, (c >> n) % 21 - 10); run(20); if (n == 1 && c % 3 == 0) tap(kOpens[b % kOpenKeys]); }
            if (a % 5 < 3) { tap(Key::Glob); tap(Key::Ok); }
            lift(Key::StepK);
            if (a % 5 > 2) for (int n = b % 8; n >= 0; --n) { send(midi::Type::ControlChange, 0, midi::ControlMap::kMorphCC, n ? (c >> n) % 128 : 0); run(c % 200); }
            else { press(Key::Glob); for (int n = 0; n < cap::kHandSlots; ++n) if (pj->hand[n] >= kMintBase) lane(n, 15); lift(Key::Glob); run(b % 2000); }
        }
        else if (kind < 110) {   // the song: typed in or dealt as a Round, played, and played into
            if (tp->playing) tap(Key::Stop);
            tap(Key::Glob);
            if (!ui->onSong()) tap(Key::Right);
            if (a % 3 == 0) { for (int n = 0; n < 8; ++n) turn(n, (b >> n) % 5 - 2); press(Key::Shift); tap(Key::Add); lift(Key::Shift); }
            else { press(Key::Lane); for (int n = a % 6; n >= 0; --n) lane((b >> (2 * n)) % kLanes, 15); lift(Key::Lane); for (int n = 0; n < 8; ++n) turn(n, (c >> n) % 5 - 2); }
            if (a & 8) tap(Key::Rec);
            tap(Key::Play);
            run(c % 3000);
        }
        else if (kind < 116 && tp->songPlaying) {   // hands on a song that plays
            if (!ui->taking() && a % 3) tap(Key::Rec);
            if (c % 3 == 0) press(Key::Shift);   // everything's half of it
            tap(kOpens[b % kOpenKeys]);
            lift(Key::Shift);
            for (int n = a % 12; n >= 0; --n) { turn((c >> n) % 8, (b >> n) % 5 - 2); run(30 + c % 90); }
            press(Key::Mute); lane(b % kLanes, 15); lift(Key::Mute);
            run(c % 4000);
        }
        else if (kind < 120) {   // EXPORT, heard out or stopped
            tap(Key::File);
            for (int n = 0; n < 60 && ui->slot() != kCardSlots; ++n) turn(4, 1);
            turn(5, a % 5 - 2);
            turn(6, b % 5 - 2);
            tap(Key::Ok);
            for (int n = c % 60; n > 0 && ui->exporting(); --n) pass(1);
        }
        else if (kind < 126) {   // SOUNDS: another instrument, and one of its presets
            tap(Key::PartK);
            press(Key::Spare);   // TYPE, there and some of the way back: quick, or stopping on each
            for (int n = 0; n < 1 + b % 5; ++n) { turn(3, a % 2 ? 1 : -1); run(c % 3 ? 20 : 200); }
            for (int n = c % 4; n > 0; --n) { turn(3, a % 2 ? -1 : 1); run(a % 3 * 90); }
            lift(Key::Spare);
            if (c % 5 == 0) tap(Key::SongK);
            if (b % 3 == 0) for (int n = b / 3 % 14; n > 0; --n) turn(0, 1);   // (any engine, up to the last)
            for (int n = 0; n < 4; ++n) { turn((b >> n) % 5, (c >> n) % 9 - 4); run(20); }
            if (a % 4) tap(Key::Ok);
        }
        else if (kind < 130) cpu = a % 3 ? 0.0f : (float)(b % 130) * 0.01f;   // the CPU as busy as this: the governor takes voices and detail away, and gives them back
        else if (kind < 134) {   // KITS: one put on, the song's sounds kept as one, one deleted and brought back
            tap(Key::Lane);
            tap(Key::PartK);
            for (int n = 0; n < 40; ++n) turn(0, -1);
            if (a % 3 == 0) {
                for (int n = 0; n < 80; ++n) turn(4, 1);
                turn(1, b % 5); turn(2, c % 9 - 4);
                tap(Key::Ok);
                if (b % 3) tap(Key::Ok);
            } else {
                turn(a % 2 ? 4 : 5, b % 19 - 9);
                const bool sh = c % 3 == 0;
                if (sh) press(Key::Shift);
                tap(Key::Ok);
                if (sh) lift(Key::Shift);
            }
            if (c % 4 == 0) { for (int i = 0; i < 2; ++i) { press(Key::Clear); tap(Key::Ok); lift(Key::Clear); } run(b % 300); if (a & 1) tap(Key::SongK); }
        }
        else if (kind < 137) {   // ALTERNATES: a lane's sound from another build of the kit
            tap(Key::Lane);
            tap(Key::PartK);
            for (int n = 0; n < 40; ++n) turn(0, -1);
            turn(0, 1);
            for (int n = a % 4; n >= 0; --n) { lane((b >> n) % kLanes, 15); turn(4, (c >> n) % 9 - 4); tap(Key::Ok); run(c % 900); }
        }
        else if (kind < 140) {   // a card of the song's own, copied, into this song or another
            tap(Key::Glob);
            for (int n = 0; n < cap::kHandSlots; ++n) if (pj->hand[n] >= kMintBase) { press(Key::Glob); lane(n, 15); lift(Key::Glob); break; }
            for (int n = a % 9; n > 0; --n) tap(Key::Down);
            press(Key::Copy); tap(Key::Ok); lift(Key::Copy);
            if (b % 3 == 0) { tap(Key::File); turn(4, c % 9 - 4); tap(Key::Ok); if (ui->asking()) tap(Key::Ok); tap(Key::Glob); }
            press(Key::Paste); tap(Key::Ok); lift(Key::Paste);
        }
        else if (kind < 143) {   // Another Drummer, or any card there is, down and lifted over what plays
            pj->hand[a % cap::kHandSlots] = kDeck[b % kDeckCards].id;
            if (c % 3) for (const auto& d : kDeck) if (!strcmp(d.name, "Another Drummer")) pj->hand[a % cap::kHandSlots] = d.id;
            if (!tp->playing) tap(Key::Play);
            for (int n = b % 3; n >= 0; --n) { press(Key::Glob); lane(a % cap::kHandSlots, 15); lift(Key::Glob); run(1000 + c % 3000); }
        }
        else if (kind < 147) {   // a Round over what plays, one after the other, and back
            if (!tp->playing) tap(Key::Play);
            tap(Key::Glob);
            if (!ui->onSong()) tap(Key::Right);
            for (int n = a % 4; n >= 0; --n) {
                turn(7, (b >> n) % 9 - 4);
                if ((a >> (4 + n)) & 1) tap(Key::SongK);
                else { press(Key::Shift); tap(Key::Add); lift(Key::Shift); }
                run((c >> n) % 5 ? (c >> n) % 1500 : 4000);
            }
        }
        else if (kind < 151) {   // a song made by playing: no song yet, REC on, and Grounds, mutes, FILL and cards on the way
            if (tp->playing) tap(Key::Stop);
            if (pj->rowLen) {
                tap(Key::File);
                ui->slot_ = kNewRow + a % (kFactoryProjects - 1);
                for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) { tap(Key::Ok); run(50); }
            }
            tap(Key::Glob);
            if (!ui->onSong()) tap(Key::Right);
            press(Key::Rec); tap(Key::Play); lift(Key::Rec);
            for (int n = 2 + b % 6; n > 0; --n) {
                static constexpr Key kWith[] = {Key::Lane, Key::Lane, Key::Mute, Key::Glob};
                const Key h = kWith[(c >> n) % 4];
                press(h); lane((b >> n) % kLanes, 15); lift(h);
                if (c % 3 == 0) { press(Key::Fill); run(300); lift(Key::Fill); }
                turn((a >> n) % 8, (b >> n) % 5 - 2);
                run((c >> n) % 5000);
            }
            if (a % 4) tap(Key::Stop);
        }
        else if (kind < 153) {   // SAVE, whatever plays and whatever is on the table, and now and then loaded again there and then
            const int slot = b % 4;
            sv.pulled = sv.saveFails = false;
            if (a % 3 == 1) { cardOut(a / 3, b, c); atItsSlot(); return check(); }
            const HeapOpen own;
            sv.card[slot].clear();
            tap(Key::File);
            ui->slot_ = slot;
            press(Key::Shift); tap(Key::Ok); lift(Key::Shift);
            if (ui->asking()) { press(Key::Shift); tap(Key::Ok); lift(Key::Shift); }
            if (!sv.card[slot].empty()) {
                savedPlays(slot);
                if (c % 3 == 0) { ui->slot_ = slot; for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) { tap(Key::Ok); run(50); } }
            }
        }
        else if (kind < 155) {   // the REC screen left with a take running, done or waited for, which keeps it
            press(Key::Shift); tap(Key::Rec); lift(Key::Shift);
            turn(2, a % 3 ? -1 : 1);   // (CAPTURE: at once, or at the first sound)
            tap(Key::Rec);
            run(200 + c % 800);
            if (b % 3 == 0) tap(Key::Rec);
            tap(kOpens[b % kOpenKeys]);
            ++reached["REC left with a take"];
        }
        else {   // STEPS: LILT and LEAN
            lane(b % kLanes, 15);
            tap(Key::Lane);
            tap(viewOf(Place::Notes).key);
            for (int n = 0; n < 6; ++n) { turn(6 + n % 2, (c >> n) % 21 - 10); run(b % 200); }
        }
        if (ui->shift()) lift(Key::Shift);
        run(x.wait % 4 ? x.wait % 60 : x.wait % 600);
        if (ui->exporting() && x.wait % 3 == 0) { tap(Key::Stop); run(20); }
        if (x.wait % 3 == 0) draw();
        check();
    }

    uint32_t damaged = 0;   // a bit a slot whose file was, so far
    // The card goes out while songs are left for others, comes back, or another card with other songs does, and the songs are asked for with UNDO (#1940)
    void cardOut(int a, int b, int c) {
        const auto load = [&](int row) {
            if (ui->mode() != Mode::ProjectM) tap(Key::File);
            ui->slot_ = row;
            for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) { tap(Key::Ok); run(300); }
            run(tp->playing ? 2500 : 200);
        };
        if (a % 2) { if (tp->playing) tap(Key::Stop); }
        else if (!tp->playing) tap(Key::Play);
        load(b % 5 ? b % 4 : kNewRow);
        const int left = c / 3 % 4 ? 1 + c % 3 : 0;   // (none: the song that came from the slot is still there when the card goes, #1967)
        for (int n = left; n > 0; --n) {
            if (n == left - a / 2 % 2) { sv.pulled = true; ui->cardNews(Toast::NoCard); }
            tap(Key::Lane);
            turn(1, 1);
            if ((c >> n) & 1) { StepCore& here = pj->grounds[tp->pat % kGrounds].steps[(b >> n) % 16]; setStepOn(here, !stepOn(here)); ui->undoing().more(); }   // (a note in it)
            run(700);
            load((b >> n) % 3 ? kNewRow + (b >> n) % 3 : (b >> n) % 4);
        }
        if (!sv.pulled) { sv.pulled = true; ui->cardNews(Toast::NoCard); }
        if (c % 5 == 0 || !left) { const HeapOpen own; std::swap(sv.card[0], sv.card[1]); std::swap(sv.left[0], sv.left[1]); damaged |= damaged & 3 ? 3 : 0; }   // (another card)
        run(500);
        sv.pulled = false;
        ui->refreshCard();
        ui->cardNews(Toast::None);
        run(b % 2 ? 1500 : 20);
        atItsSlot();
        for (int n = 1 + a / 4 % 4; n > 0; --n) {
            tap(Key::SongK);
            if (ui->asking()) { run(400); tap(Key::SongK); }
            run(tp->playing ? 2500 : 200);
            atItsSlot();
        }
        ++reached["the card out while songs are left"];
    }
    // A song as a slot has it, its Grounds at the length copyClean gives them. A stopped song is written as it is in memory, and there a Ground waits to fit itself while
    // REC waits for PLAY (Ui::fitGround), so the two may be a bar apart and be the same song (#1955).
    static void fitted(Project& pj) { for (int g = 0; g < kGrounds; ++g) fitBars(pj, g, barsToFit(pj, g)); }

    // What the panel calls the saved song of a slot is what the slot has, or SAVE writes over another without a word
    void atItsSlot() {
        const int slot = ui->loadedSlot();
        if (sv.readFails || sv.fellBack || sv.peekMissing) return;   // (the slot has not what was read from it)
        if (slot < 0 || (damaged >> slot & 1) || sv.pulled || ui->exporting() || tp->song.waits() || ui->edited() || sv.card[slot].empty()) return;
        static Project now, then;
        const HeapOpen own;
        copyClean(*pj, *tp, sv, now);
        MemSink mine;
        writeProject(now, mine, lib.get());
        MemSource a(mine.bytes), b(sv.card[slot]);
        if (!readProject(a, *exportRoom, now, lib.get()) || !readProject(b, *exportRoom, then, lib.get())) { fail("the song of slot " + std::to_string(slot + 1) + " cannot be read"); return; }
        fitted(then);
        ++reached["a song held against its slot"];
        memcpy(now.name, then.name, sizeof now.name);   // (a card that refuses a save leaves the name it was to get: #1906)
        if (projectMark(now) != projectMark(then)) fail("the panel has it as the saved song of slot " + std::to_string(slot + 1) + ", and the slot has another");
    }

    // STOP, hands off: what the next start finds on the card is the song, without what a card, TEMP or a slot's kit has on it (Ui::keepWork, #1870 to #1872)
    void rest() {
        if (ui->exporting() || ui->recording().state == REC_TAKING) return;   // (nothing is kept while a take of sound runs: Ui::keepWork)
        const bool out = sv.pulled, full = sv.saveFails;
        sv.saveFails = false;
        if (tp->playing) tap(Key::Stop);
        else if (full) tap(Key::Shift);   // (a card that refused is asked again at the next key)
        if (tp->playing) return;
        run(1000);   // (hands rest for 0.8 s)
        if (out) { sv.pulled = false; ui->cardNews(Toast::None); run(1000); }   // pushed back in (main.cpp, cardStartedAgain)
        sv.pulled = out;
        sv.saveFails = full;
        static Project now, clean;
        copyClean(*pj, *tp, sv, clean);
        if (performing(*tp)) now = clean;
        else {   // (Panel::clean: a Ground fits its length to its lanes only once no REDO is there. That is all the two may differ in, or performing() has missed something)
            now = *pj;
            for (int g = 0; g < kGrounds; ++g) fitBars(now, g, barsToFit(now, g));
            if (projectMark(now) != projectMark(clean)) { fail("stopped, something is on the song that performing() does not know of: the card gets it as the player's own"); return; }
            now = *pj;
        }
        MemSink song;
        { const HeapOpen own; writeProject(now, song, lib.get()); }
        ++reached["the card looked at after STOP"];
        const std::vector<uint8_t>& card = sv.work.empty() ? started : sv.work;
        if (song.bytes == card) return;
        static Project kept;
        {
            const HeapOpen own;
            MemSource a(card), b(song.bytes);
            if (!readProject(a, *exportRoom, kept, lib.get()) || !readProject(b, *exportRoom, now, lib.get())) { fail("stopped and left alone, the card has a song that cannot be read"); return; }
        }
        if (projectMark(kept) == projectMark(now)) return;   // (a phrase of the library's that no lane plays is not the player's: app/ProjectMark.h)
        size_t i = 0;
        while (((const uint8_t*)&kept)[i] == ((const uint8_t*)&now)[i]) ++i;
        char t[240];
        snprintf(t, sizeof t, "stopped and left alone, the card has %s song from byte %zu: %s (recorder %d, TEMP held %d, waiting %d, kit waiting %d)", sv.work.empty() ? "no" : "another", i, where(i).c_str(),
                 ui->recording().state, ui->tempHeld(), tempPending(tp->temp), kitPending(tp->kit));
        fail(t);
    }

    // Slot `s` was just written: read back, it plays what the song here does. A load writes one too, for the song that `left` (#1902): all of it but its name, which the slot gives,
    // and with `takes` the song's row: a load stops the song, and what was being recorded goes into it first (test_song_change.cpp has the row)
    void savedPlays(int s, const Project* left = nullptr, bool takes = false) {
        static Project now, then;
        if (left) now = *left; else copyClean(*pj, *tp, sv, now);
        MemSource src(sv.card[s]);
        int missing = 0;
        if (!readProject(src, *exportRoom, then, lib.get(), &missing)) { fail("the song saved cannot be read"); return; }
        fitted(then);
        if (takes && left) memcpy((void*)&now.moves, &then.moves, offsetof(Project, rowLoop) - offsetof(Project, moves));
        const std::string apart = playApart(now, then);
        ++reached[left ? "a song that left played" : "a saved song played"];
        if (!apart.empty()) fail((left ? "the song a load left has other notes in its slot: " : "saved and loaded, it plays other notes: ") + apart);
        if (!left) return;
        memcpy(now.name, then.name, sizeof(now.name));
        if (projectMark(now) != projectMark(then)) fail("the song a load left is another in its slot");
    }
    // The demo from its row, and how loud each lane is under its key
    void demoLanes(float* peak) {
        cpu = 0.0f;
        sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = sv.fellBack = false;
        tap(Key::Lane);
        tap(Key::File);
        ui->slot_ = kDemoRow;
        for (int i = 0; i < 3 && (i == 0 || ui->asking()); ++i) { tap(Key::Ok); pass(4); }
        tap(Key::Lane);
        run(3000);
        for (int l = 0; l < kLanes; ++l) {
            ui->layerDown(l, inst->blocks() + 1, 0);
            peak[l] = 0.0f;
            float x[kBlock], y[kBlock];
            for (int b = 0; b < 400; ++b, samples += kBlock) {
                if (b % 12 == 0) { sv.now = 1000 + (uint32_t)(samples * 1000 / (uint64_t)kRate); ui->tick(); }
                if (b == 200) ui->layerUp(l);
                inst->watch();
                inst->beginBlock();
                inst->render(x, y, kBlock);
                for (int i = 0; i < kBlock; ++i) peak[l] = std::max(peak[l], std::max(fabsf(x[i]), fabsf(y[i])));
            }
            run(1500);
        }
    }

    // Every gesture still kept is taken back, then done again: the same song. What the device works out by itself is no gesture and stays out of it:
    // which sounds rest and hold an amp, where a sample is sliced and how its loop joins, and the bit a Ground may keep for a lock that is gone.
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
            for (int n = 0; n < 3 && (n == 0 || ui->asking()); ++n) { if (n) run(300); tap(Key::SongK); }
            if (again) lift(Key::Shift);
        };
        tap(Key::Lane);
        run(1500);   // (what a TEMP kept is looked at once the hands have rested, and is a gesture then)
        song(was);
        int back = 0, again = 0;
        for (int left = ui->undoing().undos(); left; ++back) {
            step(false);
            if (ui->undoing().undos() >= left) { fail("UNDO stays where it is, with " + std::to_string(left) + " left"); return; }
            left = ui->undoing().undos();
        }
        for (int left = ui->undoing().redos(); left && again < back; ++again) {
            step(true);
            if (ui->undoing().redos() >= left) { fail("REDO stays where it is, with " + std::to_string(left) + " left"); return; }
            left = ui->undoing().redos();
        }
        reached["a change undone and done again"] += again;
        if (again != back) fail(std::to_string(back) + " changes undone, " + std::to_string(again) + " done again");
        song(now);
        const uint8_t *a = (const uint8_t*)&was, *b = (const uint8_t*)&now;
        size_t i = 0;
        while (i < sizeof(Project) && a[i] == b[i]) ++i;
        if (i < sizeof(Project)) fail("all undone and done again, the song is another at byte " + std::to_string(i) + ": " + where(i));
    }

    void finish() {
        at = "the end";
        reached["a song kept a part a pass while it played"] += sv.packed;
        if (sv.packTorn) fail("a song kept while it played is not all of one moment");
        for (int i = 0; i < 400 && ui->exporting(); ++i) { press(Key::Stop); pass(1); lift(Key::Stop); }
        if (ui->exporting()) fail("EXPORT does not end");
        for (int i = 0; i < 128; ++i) { for (int ch = 0; ch < 16; ++ch) { if (!(i % 4) && ch == 0) pass(2); send(midi::Type::NoteOff, ch, i, 0); if (ch % 8 == 7) pass(1); } }
        for (int ch = 0; ch < 16; ++ch) { send(midi::Type::ControlChange, ch, 64, 0); pass(1); }
        if (tp->playing) tap(Key::Stop);
        tap(Key::Stop);
        if (tp->playing) fail("STOP does not stop it");
        const auto sounding = [&] {
            for (int l = 0; l < kSounds; ++l) if (inst->activeVoices(l)) return "lane " + std::to_string(l + 1) + " (engine " + std::to_string(pj->sounds[l].engine) + ") still sounds";
            for (int ch = 0; ch < 16; ++ch) for (int n = 0; n < 128; ++n) if (outNotes[ch][n]) return "MIDI note " + std::to_string(n) + ", sent on channel " + std::to_string(ch + 1) + ", has no end";
            return std::string();
        };
        for (int i = 0; i < 200 && (i < 1 || !sounding().empty()); ++i) run(500);   // (a STRING at its longest rings for forty seconds)
        if (!sounding().empty()) fail(sounding() + " 100 s after STOP");
        if (inst->aheadHeld()) fail("a prebuilt patch is still held");
        sv.pulled = sv.saveFails = sv.deleteFails = sv.readFails = false;
        undoAll();
        draw();
        check();
        MemSink once, twice;
        writeProject(*pj, once, lib.get());
        MemSource src(once.bytes);
        int missing = 0;
        if (!readProject(src, *exportRoom, *copy, lib.get(), &missing)) { fail("the song does not come back from the card"); return; }
        writeProject(*copy, twice, lib.get());
        if (once.bytes != twice.bytes) {
            size_t i = 0;
            while (i < once.bytes.size() && i < twice.bytes.size() && once.bytes[i] == twice.bytes[i]) ++i;
            fail("the song comes back from the card as another: " + std::to_string(once.bytes.size()) + " and " + std::to_string(twice.bytes.size()) + " bytes, apart from " + std::to_string(i));
            if (loud) for (size_t k = 0; k < sizeof(Project); ++k) if (((const uint8_t*)pj.get())[k] != ((const uint8_t*)copy.get())[k]) { printf("  first at %zu: %s\n", k, where(k).c_str()); break; }
        }
        copyClean(*pj, *tp, sv, *copy);
        sv.pulled = sv.saveFails = false;
        if (!sv.saveSlot(0, *copy)) fail("the song cannot be saved");
        else savedPlays(0);
        static const std::vector<float> fresh = [] { std::vector<float> v(kLanes); Player p(0); p.demoLanes(v.data()); return v; }();
        setSampleLib(lib.get());
        float peak[kLanes];
        demoLanes(peak);
        for (int l = 0; l < kLanes; ++l)
            if (fresh[l] > 0.02f && peak[l] < fresh[l] * 0.1f) { char t[120]; snprintf(t, sizeof t, "after it, lane %d of the demo peaks at %.4f, not %.4f", l + 1, (double)peak[l], (double)fresh[l]); fail(t); }
    }
};

constexpr int kRestEach = 4;   // a rest after one action in so many, in every other session: a STOP keeps the hands from what takes a while to come (a song on the bar)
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

// A session played twice: as the board plays it, where the interrupt looks at the sounds it was told moved, and with every sound looked at in every block.
// Another sound is a change that nobody named (Instrument::findMoved). Each play is a process of its own: what a session leaves behind is not in the other.
std::vector<uint32_t> hearing(uint32_t seed, const std::vector<Act>& v, bool all, bool whole) {
    std::vector<uint32_t> out;
    FILE* f = tmpfile();
    if (!f) return out;
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        alarm(600);
        everywhere = all;
        out.reserve(size_t{1} << 23);   // (a session with its end is a tenth of this)
        heard = &out;
        static Player& p = *new Player(seed);
        for (size_t i = 0; i < v.size() && !p.bad; ++i) p.play(v[i], (int)i);
        if (whole && !p.bad) p.finish();
        fwrite(out.data(), 4, out.size(), f);
        fflush(f);
        fflush(stdout);
        exit(p.bad ? 1 : 0);   // (its folder of presets goes with it)
    }
    int status = 0;
    waitpid(child, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status)) { fclose(f); return out; }   // (it failed by itself: nothing to compare)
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
    printf("  seed %u, %d actions: from block %zu of %zu it is another sound than with every sound looked at in every block (long_play_test both %u 1 %d)\n", seed, n, b, all.size(), seed, n);
    return false;
}

// The same in a process of its own, quiet: whether it fails, by a check here or a sanitizer's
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
// What long plays found and shrank, played again: a slot's kit lands over a card that then goes, and all of it is undone and done again (#1469)
// A slot's kit comes off it, or the slot goes, and the kit's name stayed in the song (#1650)
// SWAP on the depot, and one of the two doors let go at once (#1723)
// The REC screen left with a take running, then a knob: the song is kept (#1870)
// A load gives a new song with notes in it a slot of its own (#1923)
bool foundBefore() {
    return session(73002, {{146, 29359, 51092, 31868, 477}, {97, 12452, 45507, 51696, 22786}, {119, 44412, 1018, 39370, 16066}, {153, 12630, 3869, 3110, 43419}, {146, 36178, 41435, 3799, 11663},
                           {27, 48289, 65297, 18988, 46616}, {120, 3579, 6198, 48083, 36501}, {114, 20479, 42393, 55172, 25667}}, false) &&
           session(9601, {{145, 55725, 22458, 7135, 9447}, {86, 1897, 3055, 58429, 28615}, {148, 38137, 62813, 38987, 982}, {85, 55812, 42059, 14065, 24185}, {144, 48898, 1743, 2758, 54083},
                          {102, 11566, 39025, 62147, 60807}, {148, 22007, 34954, 19550, 20303}, {41, 3376, 58326, 43577, 56907}, {144, 51506, 27358, 12672, 41999}, {106, 58909, 17668, 31001, 15258}}, false) &&
           session(651, {{15, 63347, 41626, 25800, 11648}}, false) &&
           session(9, {{154, 1, 1, 400, 1}, {0, 3, 2, 5, 0}}) &&
           session(8002, {{62, 25498, 63324, 34105, 33246}, {74, 32737, 21603, 965, 36306}, {97, 48683, 50974, 43782, 59433}}, false);
}
int shrink(uint32_t seed, int n) {
    std::vector<Act> v = actsOf(seed, n);
    if (!failsAlone(seed, v)) { printf("seed %u: %d actions, none fails\n", seed, n); return 0; }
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

}  // namespace

int main(int argc, char** argv) {
    // (before cardFiles() here: each play makes a folder of presets of its own, as what one saves is not the other's)
    // #1603: a card let go between two steps, heard late; a TEMP let go, its effect a block late; lanes worked out again that had not moved
    if (argc < 2) for (const auto& [s, n] : {std::pair{520u, 8}, {33022u, 34}, {34022u, 24}}) if (!soundsTheSame(s, n, false)) ++fails;
    if (argc > 2 && !strcmp(argv[1], "shrink")) cardFiles();
    if (argc > 2 && !strcmp(argv[1], "shrink")) return shrink((uint32_t)atol(argv[2]), argc > 3 ? atoi(argv[3]) : 400);
    if (argc > 2 && !strcmp(argv[1], "both")) {
        loud = getenv("DBOY_LOUD") != nullptr;
        const uint32_t from = (uint32_t)atol(argv[2]);
        const int n = argc > 3 ? atoi(argv[3]) : 1, each = argc > 4 ? atoi(argv[4]) : 60;
        for (uint32_t s = from; s < from + (uint32_t)n; ++s) if (!soundsTheSame(s, each)) ++fails;
        printf("%d sessions played both ways: %d sound different\n", n, fails);
        return fails ? 1 : 0;
    }
    cardFiles();
    const uint32_t seed = argc > 1 ? (uint32_t)atol(argv[1]) : 1;
    const int sessions = argc > 2 ? atoi(argv[2]) : 3, each = argc > 3 ? atoi(argv[3]) : 32;
    loud = getenv("DBOY_LOUD") != nullptr;
    for (uint32_t s = seed; s < seed + (uint32_t)sessions; ++s) {
        alarm(60 + (unsigned)each);   // a session that never comes back is stopped, and the last line says which it was
        if (sessions == 1 || getenv("DBOY_SEEDS")) { printf("seed %u\n", s); fflush(stdout); }
        if (!session(s, actsOf(s, each))) { ++fails; printf("  seed %u, %d actions: long_play_test shrink %u %d\n", s, each, s, each); }
    }
    if (argc < 2 && !foundBefore()) { ++fails; printf("  one found before\n"); }
    if (getenv("DBOY_REACHED")) for (const auto& [name, n] : reached) printf("%8ld  %s\n", n, name.c_str());
    printf("%d sessions, %ld actions, %.0f s of sound, %ld frames drawn: %d failed\n", sessions, acts, (double)blocks * kBlock / kRate, frames, fails);
    return fails ? 1 : 0;
}
