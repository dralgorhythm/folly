#pragma once
// The screens the firmware draws, each reached through the UI as the panel reaches it, for render_screens (PPM files)
// and screens_golden_test (the reference images).
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../../web/src/PictureNames.h"
#include "core/capacity/Kits.h"
#include "core/capacity/Screen.h"
#include "CardLib.h"
#include "PresetHost.h"
#include "HostServices.h"
#include "ToRow.h"
#include "app/Row.h"
#include "app/FactoryPhrases.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Spelling.h"
#include "app/Starters.h"
#include "app/Cards.h"
#include "app/Ui.h"
#include "engines/Bow.h"
#include "engines/ColourParams.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/VoiceTune.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Screen.h"
#include "gfx/Splash.h"
#include "gfx/scenes/EffectScenes.h"
#include "gfx/scenes/Scene.h"
#include "views/WorldView.h"
#include "worlds/Owls.h"
#include "worlds/Pawnshop.h"
#include "worlds/Registry.h"
#include "app/Toasts.h"
#include "app/Deck.h"
#include "audio/Strip.h"

using namespace app;
namespace px = engines::prism;

inline std::string lowered(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

// Preloaded for the host. Each is named as its world or engine is, so a new one is only a file there. A build with a
// staged page has its pictures too (content/art), as its card does.
inline const gfx::BackdropShelf& testBackdrops() {
    static gfx::BackdropShelf shelf;
    static std::vector<uint8_t> bytes[cap::kBackdrops];
    static bool loaded = false;
    if (loaded) return shelf;
    loaded = true;
    const std::string here = __FILE__, tests = here.substr(0, here.rfind('/')) + "/../",
                      dir = tests + "board/backdrops/";
    const auto add = [&](const std::string& path, core::UnitId id) {
        if (id == core::kNoUnit || shelf.count == cap::kBackdrops) {
            printf("backdrop %s: no unit of that name, or the shelf is full\n", path.c_str());
            exit(1);
        }
        std::ifstream file(path, std::ios::binary);
        std::vector<uint8_t>& b = bytes[shelf.count];
        b.assign(std::istreambuf_iterator<char>(file), {});
        if (!gfx::Backdrop::parse(b.data(), b.size(), shelf.bd[shelf.count])) return false;
        shelf.world[shelf.count++] = id;
        return true;
    };
    std::vector<std::string> names;
    for (const auto& f : std::filesystem::directory_iterator(dir))
        if (f.path().extension() == ".nbd") names.push_back(f.path().stem().string());
    std::sort(names.begin(), names.end());   // a folder's own order differs from machine to machine
    for (const std::string& name : names) add(dir + name + ".nbd", pictureNamed(name));
    struct Staged {
        const char* name;
        bool on, cast = true;
    };
    static const Staged kStaged[] = {
        {"evening", true},       {"porch", true},       {"finds_beach", true},
        {"finds_village", true}, {"finds_woods", true}, {"finds_lake", true},
    };
    for (const Staged& p : kStaged)
        for (const std::string& name : {std::string(p.name), std::string(p.name) + "_cast"}) {
            const std::string path = tests + "../content/art/" + name + ".nbd";
            if (p.on && (p.cast || name == p.name) && !add(path, pictureNamed(name))) {
                printf("%s is not a stored picture\n", path.c_str());
                exit(1);
            }
        }
    return shelf;
}

// MY FOLLY/BD/SPLASH.NBD; tools/art/splash.py writes content/art/splash.nbd
inline const gfx::Backdrop* splashScenery() {
    static gfx::Backdrop bd;
    static std::vector<uint8_t> bytes;
    static bool ok = false, loaded = false;
    if (loaded) return ok ? &bd : nullptr;
    loaded = true;
    const std::string here = __FILE__, path = here.substr(0, here.rfind('/')) + "/../../content/art/splash.nbd";
    if (FILE* f = fopen(path.c_str(), "rb")) {
        uint8_t buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n);
        fclose(f);
        ok = gfx::Backdrop::parse(bytes.data(), bytes.size(), bd);
    }
    return ok ? &bd : nullptr;
}

struct QuietSink : app::NoteSink {
    int32_t noteOn(const app::NoteStart&, int) override { return 0; }
    void noteOff(int, int32_t, int) override {}
};

// built once: a sweep deals it thousands of times
inline void dealDemo(Project& pj) {
    static const std::unique_ptr<const Project> demo([] {
        Project* p = new Project;
        makeDemo(*p);
        return p;
    }());
    pj = *demo;
}
struct Rig;
inline void phraseLane(Rig& r, uint16_t id);
struct Rig {
    Project* pj = new Project;
    Transport tp;
    SampleLib* lib = new SampleLib;
    HostServices sv;
    Ui* ui;
    Rig() {
        // built once
        static const std::unique_ptr<const Project> fresh([] {
            Project* p = new Project;
            makeDefaultProject(*p);
            return p;
        }());
        *pj = *fresh;
        static std::vector<int16_t> store(kFactoryFrames);   // read only, the same for every Rig: built once
        static const SampleLib* factory = [] {
            SampleLib* l = new SampleLib;
            buildFactorySamples(*l, store.data(), store.size());
            return l;
        }();
        *lib = *factory;
        ui = new Ui(*pj, tp, *lib, sv);
        views::setBackdrops(&testBackdrops());
    }
    ~Rig() {
        delete ui;
        delete seq;
        delete lib;
        delete pj;
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;
    // `blocks`: of 128 frames at 48 kHz
    QuietSink sink;
    Sequencer* seq = nullptr;
    HitRing ring;
    void play(int blocks, int frames = 128) {
        if (!seq) {
            seq = new Sequencer(*pj, tp, sink);
            seq->setSampleRate(48000);
            seq->setHitRing(&ring);
            sv.ring = &ring;
            sv.seq = seq;
        }
        if (!tp.playing) key(Key::Play);
        for (int b = 0; b < blocks; ++b) {
            seq->process(frames, sv.now);
            if ((b + 1) * frames % 1024 == 0) {
                sv.now += 21;
                ui->tick();
            }
        }
    }
    // `blocks` 0: not started. `lane`: one that taps slot A
    void starter(const char* key, int lane, int blocks) {
        dealStarter(*pj, cardId(key), 0, true);
        ui->layerDown(lane);
        ui->layerUp(lane);
        if (blocks > 0) play(blocks);
        this->key(Key::Osc1);
    }
    // Role scroll (app/HotSet.h): `ids`, built-in presets, are the lane's alternates (from flash, so the picture needs
    // no card)
    app::HotSound altSlots[cap::kKitAlts];
    app::HotSet hot;
    void alternates(const char* key, int lane, Role role, std::initializer_list<int> ids) {
        dealStarter(*pj, cardId(key), 0, true);
        pj->sounds[lane].role = (uint8_t)role;
        hot.init(altSlots, cap::kKitAlts);
        for (int id : ids) {
            app::HotSound h{};
            h.id = (uint16_t)id;
            h.role = (uint8_t)role;
            app::makeSound(h.sound, presetEngine(id), engines::paramsOf);
            applyPresetSound(h.sound.engine, h.sound.params, h.sound.colour, id);
            h.sound.role = h.role;
            hot.add(h);
        }
        sv.hot = &hot;
        ui->layerDown(lane);
        ui->layerUp(lane);
        this->key(Key::PartK);
        for (int i = 0; i < 30 && !ui->browseAlts(); ++i) ui->turn(0, -1);
    }
    void prism(Key k, int face, std::initializer_list<std::pair<int, int>> values) {
        makeSound(sound(3), core::unit::Prism, engines::paramsOf);
        for (const auto& [p, v] : values) sound(3).params[p] = (int16_t)v;
        ui->layerDown(3);
        ui->layerUp(3);
        key(k);
        for (int i = 0; i < face; ++i) key(Key::Right);
        sv.now += 1500;   // past the page name's toast
    }
    void engine(core::UnitId id, Key k, int face) {
        makeSound(sound(3), id, engines::paramsOf);
        ui->layerDown(3);
        ui->layerUp(3);
        key(k);
        for (int i = 0; i < face; ++i) key(Key::Right);
        sv.now += 1500;   // past the page name's toast
    }
    void struckLane(int lane, uint32_t ms) {
        tp.playing = 1;
        tp.hitAtMs[lane] = sv.now;
        sv.now += ms;
    }
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
    }
    // what waits for the hand to rest lands
    void rests() {
        for (int i = 0; i < 20; ++i) {
            sv.now += 33;
            ui->tick();
        }
    }
    void muteKeys(std::initializer_list<int> lanes) {
        ui->keyDown(Key::Mute);
        sv.now += 300;
        ui->tick();
        for (int l : lanes) {
            ui->layerDown(l);
            ui->layerUp(l);
        }
        ui->keyUp(Key::Mute);
    }
    // C, P or the small ring held, and three bars: on what the page marks
    void markedKey(Key verb) {
        ui->keyDown(verb);
        key(Key::Ok);
        ui->keyUp(verb);
    }
    void heldKey(Key verb) {   // long enough that the key alone is no tap
        ui->keyDown(verb);
        sv.now += 400;
        ui->tick();
        key(Key::Ok);
        ui->keyUp(verb);
    }
    void shiftKey(Key k) {
        ui->keyDown(Key::Shift);
        key(k);
        ui->keyUp(Key::Shift);
    }
    // on the page of that key, with the lane keys turned to what it gives
    void turnedOnPage(Key k, KeysAre to) {
        if (ui->place() != viewOfKey(k)->place) key(k);
        if (ui->keysAre() != to) shiftKey(k);
    }
    void mixPage(int page) {
        const MixPages::Run run = MixPages::runOf(page);
        if (ui->mode() != Mode::Mixer || ui->mixPages().run().first != run.first) {
            const Key k = viewOf(run.key).key;
            if (page >= MixPages::Filter) shiftKey(k);
            else key(k);
        }
        while (ui->mixPages().page() != page) key(Key::Right);
        rests();
    }   // it has slid in
    // Its own faces, then those of everything's half of it (nine dots and the key). False: it has no such face
    bool openFace(const ViewRow& row, int face) {
        ui->debugFirstPages();
        if (row.place != Place::Home) openRow(row);
        if (face >= ui->faces()) {
            if ((face -= ui->faces()) >= wholeFacesOf(row.place)) return false;
            shiftKey(row.key);
        }
        while (face-- > 0) nextFace();
        return true;
    }
    // on its first preset, as choosing it there leaves it
    void holds(int lane, int place, core::UnitId effect) {
        const fx::lane::EffectDesc& d = *fx::lane::find(effect);
        fx::lane::Settings& s = pj->sounds[lane].slots;
        fx::lane::Record& to = s.rec[s.places()[place]];
        to.effect = effect;
        fx::lane::defaults(d, to.v);
        if (d.nPresets) memcpy(to.v, d.presets[0].v, sizeof(int16_t) * d.nParams);
    }
    void songPage() { shiftKey(Key::Lane); }   // SONG
    // held, looked at and let go: it stays picked
    void pickStep(int i) {
        ui->layerDown(i);
        sv.now += 500;
        ui->tick();
        ui->layerUp(i);
    }
    void stepNext() { turnedOnPage(Key::Sub, KeysAre::Steps); }   // STEPS, and the lane keys its steps
    // its key, and nine dots where it stands behind one
    void openRow(const ViewRow& row) {
        if (row.behind) shiftKey(row.key);
        else key(row.key);
    }
    void nextFace() { key(Key::Right); }
    void soundPage(int pg) {
        const Place p = placeOfSoundPage(pg, ui->project().sounds[ui->sel()].engine);
        if (p == Place::Count) return;
        if (ui->place() != p) key(viewOf(p).key);
        for (int i = 0; i < kFacesPerKey && ui->page() != pg; ++i) key(Key::Right);
    }
    LaneHead& lane(int i) { return pj->grounds[tp.pat].lanes[i]; }
    StepCore& st(int l, int i) { return stepAt(pj->grounds[tp.pat], l, i); }
    // until a take's bars are read: a page reads some of them a picture
    void reads() {
        app::UiFrameState f;
        for (int i = 0; i < 24; ++i) ui->frame(f);
    }
    // A step's note as the position its lane counts (app/Spelling.h): set the lane's ROOT and PITCH before its notes
    int notch(int l, int i) { return stepNotch(*pj, pj->grounds[tp.pat], l, st(l, i)); }
    void setNotch(int l, int i, int n) { setStepNotch(*pj, pj->grounds[tp.pat], l, i, n); }
    // Each note keeps its position: turning the knob alone keeps what each note sounds, and so moves its position
    void pitchOf(int l, Follow f) {
        int was[cap::kMaxSteps];
        for (int i = 0; i < cap::kMaxSteps; ++i) was[i] = notch(l, i);
        lane(l).pitch = (uint8_t)f;
        for (int i = 0; i < cap::kMaxSteps; ++i)
            if (stepOn(st(l, i)) || lens::tagged(stepMarks(st(l, i)))) setNotch(l, i, was[i]);
    }
    void lock(int l, int i, int key, int v) { setLock(pj->grounds[tp.pat], stepPos(l, i), (uint8_t)key, (int16_t)v); }
    void chord(int l, int i, int c) { lock(l, i, lockKeyOfStep(LS_CHORD), c); }
    Sound& sound(int i) { return pj->sounds[i]; }
    // page pg of a sound's parameters (a sampler: its lane page index)
    int16_t* page(int s, int pg) { return pj->sounds[s].params + pg * kParamsPerPage; }
    // a sampler's SAMPLE: the sound's value and a step's lock
    static constexpr int kSmpKey = 0;
    // a stock card's samples, on lane 8
    std::deque<std::string> paths;
    void card() {
        fillCard(*lib, paths);
        ui->layerDown(7);
        ui->layerUp(7);
    }
    // the knob key stays down
    void folder(int enc, int n) {
        ui->keyDown(Key::Spare);
        for (int i = 0; i < n; ++i) ui->turn(enc, 1);
    }
    void pick(int enc, int n) {
        ui->keyUp(Key::Spare);
        for (int i = 0; i < n; ++i) ui->turn(enc, 1);
    }
};
// Four lanes are an owl each; the page is that of the first
inline void owlsAt(Rig& r, int preset) {
    makeDemo(*r.pj);
    WorldSetup& w = r.pj->grounds[0].worlds[0];
    w = WorldSetup{};
    w.type = core::unit::Owls;
    memcpy(w.knobs, worlds::owls::kPreset[preset].knobs, sizeof w.knobs);
    constexpr int kFirstOwl = 4;   // the lane that plays GREAT GRAY
    for (int i = 0; i < worlds::owls::kChannels; ++i) {
        r.lane(kFirstOwl + i).over = 1;
        r.lane(kFirstOwl + i).world = 0;
        r.lane(kFirstOwl + i).channel = (uint8_t)i;
    }
    r.ui->layerDown(kFirstOwl);
    r.ui->layerUp(kFirstOwl);
    r.key(Key::Osc1);
}
// PAWNSHOP on lane 3, which it hears; shopHears() tells it what came in there (no engine sounds in a Rig)
inline constexpr int kShopLane = 2;
inline void pawnshopAt(Rig& r) {
    makeDemo(*r.pj);
    WorldSetup& w = r.pj->grounds[0].worlds[0];
    w = WorldSetup{};
    w.type = core::unit::Pawnshop;
    w.hear = kShopLane;
    w.quantize = 0;
    memcpy(w.knobs, worlds::pawnshop::kPreset[worlds::pawnshop::kShortNotice].knobs, sizeof w.knobs);
    r.pj->sounds[kShopLane].engine = core::unit::Live;
    intoWorld(r.lane(kShopLane), 0, worlds::pawnshop::kAll);
    r.ui->layerDown(kShopLane);
    r.ui->layerUp(kShopLane);
    r.key(Key::Osc1);
}
// two bars played, then `quiet` ones, over and over: call it once a picture or oftener
inline void shopHears(Rig& r, Sequencer& seq, int quiet) {
    constexpr char kPlayed[] = "L..M..H.L.M...H.";   // LOW, MIDDLE and TOP
    static int last = -1, name = 0;
    const int step = r.tp.gstep;
    if (step < 0 || step == last) return;
    if (step < last) name = 0;
    last = step;
    seq.listening(1u << kShopLane, 1);
    const char c = kPlayed[step % 16];
    if (step / 16 % (2 + quiet) < 2 && c != '.')
        seq.found((double)seq.sampleClock(), 60 + step * 13 % 60, 1 + name++ % worlds::kNamesAlive,
                  c == 'L'       ? worlds::pawnshop::kLow
                      : c == 'M' ? worlds::pawnshop::kMiddle
                                 : worlds::pawnshop::kHigh);
}
inline void pawnshopPlays(Rig& r, int bars) {
    pawnshopAt(r);
    r.play(0);
    while (r.tp.gstep < bars * 16 + 5) {
        r.play(1);
        shopHears(r, *r.seq, 14);
    }
}
// as STEPS' PHRASE knob leaves it, kept in the project
inline void phraseLane(Rig& r, uint16_t id) {
    for (int i = 0; i < factoryPhraseCount(); ++i) {
        Phrase ph;
        if (!factoryPhrase(i, ph) || ph.id != id) continue;
        setSource(r.pj->grounds[r.tp.pat].lanes[0], SRC_PHRASE);
        r.ui->takePhrase(0, ph);
    }
}

// the panel map comes a part a frame
inline void shiftMapUp(Rig& r) {
    r.sv.now += 400;
    for (int i = 0; i < kShiftMapParts; ++i) {
        r.ui->tick();
        r.sv.now += 40;
    }
}

// two more: a Where card and a Starter (which only the song's page plays)
inline void handDeal(Rig& r) {
    static constexpr const char* kKeys[] = {"M01", "D01", "M13", "M02", "S04"};
    for (int i = 0; i < (int)(sizeof kKeys / sizeof kKeys[0]); ++i) r.pj->hand[i] = app::cardId(kKeys[i]);
}

// cut by the firmware's own slicer at its attacks
// Lane 1's sample is one the card lacks.
inline void missSample(Rig& r) {
    static char path[64];
    r.lib->pathRoom = [](int bytes) { return bytes > 0 && bytes < (int)sizeof path ? path : nullptr; };
    app::setEngine(*r.pj, 0, core::unit::Sampler, engines::paramsOf);
    r.pj->sounds[0].params[2] = r.pj->sounds[0].params[7] = 127;
    r.pj->sounds[0].params[0] = (int16_t)r.lib->addMissing("Mine/Porch Break.wav");
    r.sv.lib = r.lib;
}
inline void filesTick(Rig& r, int n) {
    for (; n > 0; --n) {
        r.sv.now += 20;
        r.ui->tick();
    }
}
inline void filesHeard(Rig& r) {   // the row's WAV is a kick
    if (const int s = r.ui->browse().dig().heard(); s >= 0) {
        r.lib->items[s].data = r.lib->items[0].data;
        r.lib->items[s].length = r.lib->items[0].length;
        r.lib->items[s].rate = r.lib->items[0].rate;
    }
}
// FILES, two folders down, on a file with a long name
inline void filesPage(Rig& r, const char* also = nullptr) {
    static char path[64];
    r.lib->pathRoom = [](int bytes) { return bytes > 0 && bytes < (int)sizeof path ? path : nullptr; };
    r.sv.lib = r.lib;
    r.sv.cardLeft = 11200000000;
    const std::string in = "DRUMS/TAPE KICKS/";
    r.sv.moreFiles = {in + "Long ones/a.wav",
                      in + "Alternates/a.wav",
                      in + "Glove Box Thud.wav",
                      in + "Fuzz Kick 03.wav",
                      in + "Garage Door Kick (slammed twice, far mic) v2.wav",
                      in + "Gravel Kick 01.wav",
                      in + "Hall Kick.wav",
                      in + "Notes on the session.txt",
                      in + "Iron Kick.wav",
                      in + "Jar Lid.wav",
                      in + "Kettle Kick.wav",
                      in + "Lamp Kick.wav",
                      "SNARES/a.wav"};
    if (also) r.sv.moreFiles.push_back(in + also);
    r.key(Key::PartK);
    for (int i = 0; i < 30; ++i) r.ui->turn(0, -1);
    filesTick(r, 3);
    for (int down = 0; down < 2; ++down) {
        r.key(Key::Ok);
        filesTick(r, 3);
    }
    r.key(Key::Right);
    r.key(Key::Right);
    filesTick(r, 20);
    r.key(Key::Ok);
    r.key(Key::Right);
    filesTick(r, 200);
    filesHeard(r);
}
inline void setupSlice(Rig& r) {
    const int kick = r.lib->find("@Kick 808"), snare = r.lib->find("@Snare Crack"), hat = r.lib->find("@Hat Closed");
    const SampleItem kItem = r.lib->items[kick < 0 ? 0 : kick], sItem = r.lib->items[snare < 0 ? 1 : snare],
                     hItem = r.lib->items[hat < 0 ? 2 : hat];
    const uint32_t rate = kItem.rate, stepLen = rate / 8, n = stepLen * 32;   // 120 BPM: an eighth of a second a step
    static std::vector<int16_t> loop;
    loop.assign(n, 0);
    auto hit = [&](const SampleItem& it, uint32_t at, float gain) {
        for (uint32_t i = 0; i < it.length && at + i < n; ++i)
            loop[at + i] = (int16_t)(loop[at + i] + it.data[i] * gain);
    };
    static const char* const kPattern = "K.h.S.h.K.hKS.h.K.h.S.hhK.hKS.hS";
    for (uint32_t s = 0; s < 32; ++s) {
        const char c = kPattern[s];
        if (c == 'K') hit(kItem, s * stepLen, 0.8f);
        else if (c == 'S') hit(sItem, s * stepLen, 0.7f);
        else if (c == 'h') hit(hItem, s * stepLen, 0.35f);
    }
    SampleItem& it = r.lib->items[r.lib->count];
    it = kItem;
    snprintf(it.name, sizeof(it.name), "Drum Loop");
    it.length = n;
    it.data = loop.data();
    const int index = r.lib->count++;
    r.ui->layerDown(7);
    r.ui->layerUp(7);
    r.sound(7).params[Rig::kSmpKey] = (int16_t)index;
    r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SLC : PG_OSC2);
    r.ui->turn(0, 2);   // MODE: SYNC
    r.sv.now += 200;
    r.ui->tick();
}

using ScreenSetup = std::function<void(Rig&)>;
inline void homeRings(Rig& r, int16_t amount, bool muted) {   // DELAY's echoes stand on the tails
    makeDemo(*r.pj);
    r.key(Key::Down);
    int16_t* const c = r.sound(1).colour;
    c[engines::colour::FILTER] = -400;
    c[engines::colour::RESO] = c[engines::colour::REVERB] = amount;
    c[engines::colour::DELAY] = 300;
    for (const int step : {2, 6, 7, 12}) setStepOn(r.st(1, step), true);
    r.sound(1).mute = muted;
    r.rests();
}
inline void twoRates(Rig& r) {
    makeDemo(*r.pj);
    r.pj->grounds[r.tp.pat].bars = 1;
    for (int li = 0; li < 3; ++li) {
        setSource(r.lane(li), SRC_STEPS);
        r.lane(li).len = 16;
    }   // one of each rate
    setStepRate(r.lane(0), PR_HALF);
    setStepRate(r.lane(1), PR_DOUBLE);
    r.play(24 * 125 + 60);
}
using ScreenStateList = std::vector<std::pair<std::string, ScreenSetup>>;

// PITCH on the bar and DECAY on velocity (one turned down), the points getting something now
inline void listenKick(Rig& r) {
    makeDemo(*r.pj);
    Sound& s = r.pj->sounds[0];
    s.movers[0] = moverOn(MSRC_ZERO, 0, 600);
    s.movers[1] = moverOn(MSRC_VEL, 1, -400, MFOL_PER_HIT);
    s.movers[3] = moverOn(moverWorld(0, 1), 3, 250, MFOL_PER_BAR);
    r.sv.listenNow[0] = 0.42f;
    r.sv.listenNow[1] = -0.31f;
    r.sv.listenNow[3] = 0.12f;
}
// a mover of every kind the page draws; the tests have no sound: the waves are worked out here
inline void fourMovers(Rig& r) {
    makeDemo(*r.pj);
    Mover* m = r.pj->sounds[0].movers;
    m[0] = {moverWave(audio::Wave::Sine), MTGT_FILTER, 0, 0, 600, 96, 0, 0, 0};
    m[1] = {moverWave(audio::Wave::Triangle), MTGT_PITCH, (uint8_t)audio::WaveStart::EachNote, 0, 300, 48, 0, 0, 0};
    m[2] = moverOn(moverWorld(0, 0), MTGT_PAN, 700);
    m[3] = moverOn(MSRC_VEL, MTGT_SEND_B, 700, MFOL_PER_HIT);
}
inline void slotMovers(Rig& r) {
    Sound& s = r.pj->sounds[0];
    const core::UnitId held[cap::kLaneFx] = {core::unit::LaneChorus, core::unit::LaneAmp, core::unit::LaneDelay};
    for (int k = 0; k < cap::kLaneFx; ++k) {
        s.slots.rec[k].effect = held[k];
        fx::lane::defaults(*fx::lane::find(held[k]), s.slots.rec[k].v);
    }
    // CHORUS DEPTH and FDBK, AMP TREBLE, DELAY WET
    const uint8_t to[cap::kMovers] = {slotTarget(0, 2), slotTarget(0, 3), slotTarget(1, 3), slotTarget(2, 0)};
    for (int i = 0; i < cap::kMovers; ++i) s.movers[i].target = to[i];
}
// a slow sweep, sides that open and close, the kick on the treble, ENERGY into the reverb
inline void mixMovers(Rig& r) {
    makeDemo(*r.pj);
    Mover* m = r.pj->mixMovers;
    m[0] = {moverWave(audio::Wave::Sine), MIX_FILTER, 0, 0, 600, 96, 0, 0, 0};
    m[1] = {moverWave(audio::Wave::Triangle), MIX_WIDTH, 0, 0, 700, 48, 0, 0, 0};
    m[2] = moverOn(MSRC_LANE, MIX_PUMP, 700);
    m[3] = moverOn(MSRC_ZERO + 2, MIX_INTO, 700);
}
inline void playMovers(Rig& r, int blocks) {
    const Mover* m = r.ui->wholeMix() ? r.pj->mixMovers : r.pj->sounds[0].movers;
    for (int b = 0; b < blocks; b += 8) {
        const float t = (float)b / 375.0f * 4.0f;   // blocks a second, and sixteenths about as many as a kick needs
        for (int i = 0; i < cap::kMovers; ++i) {
            // a full circle; ticks a step
            const float d = (float)m[i].depth * 0.001f,
                        w = i < 2 ? sinf(6.2832f * t * 24.0f / (float)m[i].rate)
                : i == 2          ? sinf(t * 0.7f)
                                  : 0.8f;
            r.sv.moverNows[i].out = m[i].target == MTGT_PITCH ? w * d * d : w * d;
        }
        r.play(8);
    }
}
// long notes that reach the next one, a short one, a pitch played twice, one step's own SLIDE
inline void slideLine(Rig& r) {
    LaneHead& h = r.lane(0);
    setSource(h, SRC_STEPS);
    h.len = 16;
    r.pj->sounds[0].colour[engines::colour::SLIDE] = 60;
    for (int i = 0; i < 16; ++i) setStepOn(r.st(0, i), false);
    struct {
        int at, note;
        float gate;
        int vel;
    } const line[] = {{0, 0, 1, 110}, {1, 12, 1, 100}, {2, 10, 0.5f, 90},
                      {4, 3, 2, 105}, {6, 15, 1, 115}, {7, 15, 1, 80}};
    for (const auto& n : line) {
        StepCore& s = r.st(0, n.at);
        r.setNotch(0, n.at, n.note);
        setStepOn(s, true);
        s.gate = gateOf((int)(n.gate * kGatePerStep));
        s.vel = (uint8_t)n.vel;
        s.prob = 100;
    }
    r.lock(0, 6, kLockColour + engines::colour::SLIDE, 200);
}

inline const ScreenStateList& screenStates() {
    static const ScreenStateList states = [] {
        ScreenStateList all = {
        {"play", [](Rig&) {}},
        {"play_demo", [](Rig& r) { makeDemo(*r.pj); }},
        {"play_demo_on", [](Rig& r) { makeDemo(*r.pj); r.play(6 * 375); }},
        {"play_sel", [](Rig& r) {
             r.ui->layerDown(3); r.ui->layerUp(3);
             laneToSteps(r.pj->grounds[r.tp.pat], 3); setStepOn(r.st(3, 2), true); r.lock(3, 1, lockKey(PG_FLT1, 1), 90); r.chord(3, 4, 2); r.sound(1).mute = 1;
         }},
        // the lane keys' notes stand where the lanes stood, one of them held (Bb minor: names of two letters)
        {"keys_on", [](Rig& r) {
            r.pj->key = 10; r.pj->scale = 2;
            r.key(Key::Grit);
            r.ui->keyDown(Key::Shift); r.key(Key::Osc2); r.ui->keyUp(Key::Shift);
            r.ui->layerDown(2);
        }},
        {"step1", [](Rig& r) {
             r.stepNext(); laneToSteps(r.pj->grounds[r.tp.pat], 0); setStepOn(r.st(0, 2), true); r.lock(0, 0, lockKey(PG_FLT1, 1), 90); r.chord(0, 4, 1);
             r.pickStep(0);
         }},
        {"play_mixed", [](Rig& r) {
             namespace col = engines::colour;
             const int16_t level[] = {0, -60, -120, -200, -300, 0, -60, -30, 0, -90}, filter[] = {0, 0, 0, 0, 0, -500, -800, 400, 700, -300};
             for (int i = 0; i < kSounds; ++i) { r.sound(i).colour[col::LEVEL] = level[i]; r.sound(i).colour[col::FILTER] = filter[i]; }
         }},
        // lanes 1, 4 and 8 just hit, 9 a moment ago; Energy at PEAK, a third of the bar gone
        {"play_lit", [](Rig& r) {
             r.tp.playing = 1; r.tp.shownStep = 5; r.tp.energy = EN_PEAK;
             r.sv.now += 1000;
             for (int li : {0, 3, 7}) r.tp.hitAtMs[li] = r.sv.now;
             r.tp.hitAtMs[8] = r.sv.now - 100;
             r.ui->tick();
         }},
        {"step_melody", [](Rig& r) {
             r.stepNext(); setSource(r.lane(0), SRC_STEPS);
             const int note[] = {0, 7, 12, 10, 3, 5, 15, 12}, vel[] = {120, 70, 100, 40, 127, 60, 110, 90}, gate[] = {28, 16, 56, 10, 30, 20, 90, 12};
             for (int i = 0; i < 8; ++i) if (i != 3 && i != 7) { StepCore& c = r.st(0, i); r.setNotch(0, i, note[i]); setStepOn(c, true); c.vel = (uint8_t)vel[i]; c.gate = (uint8_t)gate[i]; }
             r.st(0, 5).prob = 45; r.chord(0, 4, 2);
             r.pickStep(1);
             r.tp.playing = 1; r.tp.shownStep = 4; r.ui->tick();
         }},
        // early, late, ratchets, an ENERGY window, FILL only, one pass of four, a left-out one with a chance
        {"step_when", [](Rig& r) {
             r.stepNext(); setSource(r.lane(0), SRC_STEPS);
             for (int i = 0; i < 8; ++i) { StepCore& c = r.st(0, i); r.setNotch(0, i, 3 + 5 * (i % 3)); setStepOn(c, true); c.gate = 20; }
             r.st(0, 0).micro = -9; r.st(0, 1).micro = 9; r.st(0, 2).energy = packEnergy(EN_BREAK, EN_PEAK, 4);
             r.st(0, 3).energy = packEnergy(EN_LIFT, EN_PEAK, 3); r.st(0, 4).energy = packEnergy(EN_BREAK, EN_GROUND, 1);
             r.st(0, 5).cond = COND_FILL; r.st(0, 6).cond = condAofB(1, 4); r.st(0, 7).cond = COND_NOT_FILL; r.st(0, 7).prob = 60;
             r.pickStep(2);
             r.tp.playing = 1; r.tp.energy = EN_LIFT; r.tp.shownStep = 2; r.ui->tick();
         }},
        {"step_unheard", [](Rig& r) {   // a lane that follows another: outlines, with what it plays in words
             setSource(r.lane(0), SRC_FOLLOW); r.lane(0).follow = 1;
             for (int i : {0, 3, 6, 10}) setStepOn(r.st(0, i), true);
             r.stepNext();
         }},
        // lane 1 follows lane 2, lane 3 waits for a world, and both have steps of their own
        {"play_unheard", [](Rig& r) {
             setSource(r.lane(0), SRC_FOLLOW); r.lane(0).follow = 1;
             r.lane(2).over = 1; r.lane(2).combine = COMB_WORLD;
             for (int l : {0, 2}) for (int i : {0, 3, 6, 10}) setStepOn(r.st(l, i), true);
         }},
        {"step_drum", [](Rig& r) {
             r.ui->layerDown(7); r.ui->layerUp(7); r.stepNext();
             laneToSteps(r.pj->grounds[r.tp.pat], 7); r.setNotch(7, 2, 5); setStepOn(r.st(7, 2), true); r.st(7, 2).vel = 50; r.setNotch(7, 4, -7);
         }},
        {"notes_picked", [](Rig& r) { r.key(Key::Osc2); r.chord(0, 0, 1); r.chord(0, 4, 8); r.lock(0, 4, lockKeyOfStep(LS_STRUM), 20); r.key(Key::Right); }},
        {"notes_root", [](Rig& r) {   // the step's own CHORD lock makes the FM sound a chord: the lane plays its root
             app::setEngine(*r.pj, 0, core::unit::Fm, engines::paramsOf);
             r.pj->sounds[0].params[engines::fm::CHORD] = engines::fm::kMin7;
             r.pj->sounds[0].voices = 4;
             r.key(Key::Osc2); r.chord(0, 0, 2); r.lock(0, 0, engines::fm::CHORD, engines::fm::kMin7); r.key(Key::Right);
         }},
        {"notes_drum", [](Rig& r) {
             r.ui->layerDown(7); r.ui->layerUp(7); r.stepNext(); r.pickStep(2); r.shiftKey(Key::Sub); r.key(Key::Osc2);
             r.lock(7, 2, Rig::kSmpKey, 2);
         }},
        {"step_tabs", [](Rig& r) { r.stepNext(); r.pj->key = 9; r.pj->scale = 8; r.chord(0, 0, 10); }},
        {"smp", [](Rig& r) { r.ui->layerDown(7); r.ui->layerUp(7); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); }},
        {"lock", [](Rig& r) {
             r.stepNext(); r.lock(0, 4, lockKey(PG_FLT1, 1), 100);
             r.ui->layerDown(4); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SFLT : PG_FLT1); r.ui->layerUp(4); r.sv.now += 2000;
         }},
        {"mix1", [](Rig& r) { r.key(Key::Mixer); }},
        {"mix_muted", [](Rig& r) {
             r.key(Key::Mixer);
             for (int i = 0; i < kSounds; ++i) r.sv.laneNow[i] = i == 9 ? 0.0f : 0.5f / (float)(1 << i);
             r.pj->sounds[1].mute = 1; r.ui->turn(1, -30); r.ui->turn(2, 40); r.ui->turn(3, 15);
             r.sv.now += 5000; r.ui->tick(); }},
        {"mix_duck", [](Rig& r) {   // 90 ms ago: the lanes that duck are on their way back up
             const int16_t duck[] = {0, 0, 200, 0, 0, 350, 600, 1000, 0, 0};
             for (int i = 0; i < kSounds; ++i) r.sound(i).colour[engines::colour::DUCK] = duck[i];
             r.key(Key::Mixer);
             r.struckLane(0, 90);
         }},
        {"mod_held", [](Rig& r) { r.ui->keyDown(Key::Amp); r.sv.now += 50; r.ui->tick(); }},
        {"mute_held", [](Rig& r) { r.ui->keyDown(Key::Mute); r.sv.now += 50; r.ui->tick(); }},
        {"rec_waits", [](Rig& r) { r.key(Key::Rec); r.sv.now += 5000; r.ui->tick(); }},
        {"rec", [](Rig& r) { r.sv.recOn = true; r.shiftKey(Key::Rec); r.key(Key::Rec); static std::vector<int16_t> take(66150); for (size_t i = 0; i < take.size(); ++i) take[i] = (int16_t)(22000.0 * exp(-(double)(i % 22050) / 4000.0) * sin(i * 0.05)); r.sv.recNow.state = app::REC_TAKING; r.sv.recNow.data = take.data(); r.sv.recNow.frames = 66150; r.sv.recNow.peak = 0.5f; r.sv.now += 100; r.ui->tick(); r.reads(); }},
        {"rec_bars_wait", [](Rig& r) { makeDemo(*r.pj); r.sv.recOn = true; r.play(2 * 375); r.shiftKey(Key::Rec); r.sv.now += 100; r.ui->tick(); r.ui->turn(7, 1); r.key(Key::Rec); r.sv.now += 3000; r.ui->tick(); }},
        {"rec_bars", [](Rig& r) {
            makeDemo(*r.pj); r.sv.recOn = true; r.play(2 * 375); r.shiftKey(Key::Rec); r.ui->turn(0, 20); r.sv.now += 100; r.ui->tick(); r.key(Key::Rec);
            static std::vector<int16_t> take(211680);
            for (size_t i = 0; i < take.size(); ++i) take[i] = (int16_t)((i / 26460 % 4 == 2 ? 24000.0 : 14000.0) * exp(-(double)(i % 26460) / 5000.0) * sin((double)i * 0.05));
            r.sv.recNow.state = app::REC_DONE; r.sv.recNow.data = take.data(); r.sv.recNow.frames = 211680; r.sv.recNow.playing = 130000; r.sv.recNow.peak = 0.5f; r.sv.now += 3000; r.ui->tick(); r.reads(); }},
        {"mix_hold", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); for (int l : {0, 2, 6}) r.ui->layerDown(l); for (int i = 0; i < 10; ++i) r.ui->turn(7, -2); }},
        {"mix_demo", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); }},   // no lane a world plays reads "silent"
        {"mix_names", [](Rig& r) {   // the longest words: each must stay in its own lane's column
             makeDemo(*r.pj);
             const int16_t ids[] = {133, 137, 114, 26, 33, 113, 62, 105, 667, 630};
             for (int l = 0; l < kLanes; ++l) r.pj->sounds[l].preset = ids[l];
             r.key(Key::Mixer); }},
        {"browse", [](Rig& r) { r.key(Key::PartK); r.key(Key::Right); r.key(Key::Right); }},
        {"project", [](Rig& r) { r.pj->key = 9; r.pj->scale = 2; r.key(Key::File); }},
        // a lane's own effects, a page each (app/modes/SlotPages.h)
        {"fx_delay_wide", [](Rig& r) { r.holds(0, 0, core::unit::LaneDelay); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[1] = 0; v[2] = 14; v[3] = 550; v[9] = 1000; v[10] = 800; r.key(Key::ModK); }},
        {"fx_room_slaps", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[8] = 0; r.key(Key::ModK); }},
        {"fx_crush_drift", [](Rig& r) { r.holds(0, 0, core::unit::LaneCrush); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[7] = 1000; v[8] = 900; r.key(Key::ModK); }},
        {"fx_phaser_one", [](Rig& r) { r.holds(0, 0, core::unit::LanePhaser); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[8] = 0; r.key(Key::ModK); }},
        {"fx_stutter_luck", [](Rig& r) { r.holds(0, 0, core::unit::LaneStutter); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[8] = 300; r.key(Key::ModK); }},
        {"fx_resonator_detune", [](Rig& r) { r.holds(0, 0, core::unit::LaneResonator); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[8] = 1000; r.sv.levelNow = 0.2f; r.key(Key::ModK); }},
        {"fx_ice_dark", [](Rig& r) { r.holds(0, 0, core::unit::LaneIce); int16_t* const v = r.pj->sounds[0].slots.rec[0].v; v[8] = 100; r.key(Key::ModK); }},
        {"fx_empty", [](Rig& r) { r.key(Key::ModK); }},
        {"fx_delay", [](Rig& r) { r.holds(0, 0, core::unit::LaneDelay); r.holds(0, 1, core::unit::LaneRoom); r.key(Key::ModK); }},
        {"fx_room", [](Rig& r) { r.holds(0, 0, core::unit::LaneDelay); r.holds(0, 1, core::unit::LaneRoom); r.key(Key::ModK); r.key(Key::Right); r.sv.now += 1000; r.ui->tick(); }},
        {"fx_chorus", [](Rig& r) { r.holds(0, 0, core::unit::LaneChorus); r.key(Key::ModK); }},
        {"fx_crush", [](Rig& r) { r.holds(0, 0, core::unit::LaneCrush); r.key(Key::ModK); }},
        {"fx_amp", [](Rig& r) { r.holds(0, 0, core::unit::LaneAmp); r.key(Key::ModK); }},
        {"fx_phaser", [](Rig& r) { r.holds(0, 0, core::unit::LanePhaser); r.key(Key::ModK); }},
        {"fx_stutter", [](Rig& r) { r.holds(0, 0, core::unit::LaneStutter); r.key(Key::ModK); }},
        {"fx_resonator", [](Rig& r) { r.holds(0, 0, core::unit::LaneResonator); r.sv.levelNow = 0.2f; r.key(Key::ModK); }},
        {"fx_bad_line", [](Rig& r) { r.holds(0, 0, core::unit::LaneBadLine); r.key(Key::ModK); }},
        {"fx_ice", [](Rig& r) { r.holds(0, 0, core::unit::LaneIce); r.key(Key::ModK); }},
        {"fx_lamp", [](Rig& r) { r.holds(0, 0, core::unit::LaneLamp); r.sv.sweepNow = 0.12f; r.key(Key::ModK); }},
        {"fx_crease", [](Rig& r) { r.holds(0, 0, core::unit::LaneCrease); r.sv.levelNow = 0.35f; r.key(Key::ModK); }},
        // the four, the vowel, the lane's own voice, a C
        {"fx_singer", [](Rig& r) { r.holds(0, 0, core::unit::LaneSinger); r.sv.levelsNow = {0.3f, 0.3f, 0.3f, 0.3f, 0.6f, 0.2f, 60.0f / 128.0f}; r.key(Key::ModK); }},
        // an A, on C major
        {"fx_shortwave", [](Rig& r) { r.holds(0, 0, core::unit::LaneShortwave); r.sv.levelsNow = {0.2f, 0.9f, 0.7f, 0.3f, 0.4f, 0.6f, 0.5f, 0.2f, 0.1f, 0.1f, 0.05f, 0.7f, 0.1f, 60.0f / 128.0f, 64.0f / 128.0f, 67.0f / 128.0f}; r.key(Key::ModK); }},
        {"fx_comb", [](Rig& r) { r.holds(0, 0, core::unit::LaneChorus); r.pj->sounds[0].slots.rec[0].v[fx::lane::MODEL] = 2; r.key(Key::ModK); }},
        {"fx_choosing", [](Rig& r) { r.key(Key::ModK); r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.sv.now += 1000; r.ui->tick(); }},
        {"fx_preset", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(2, 1); }},
        // no amp left
        {"fx_dark", [](Rig& r) { for (int l = 0; l < 2; ++l) r.holds(l + 1, 0, core::unit::LaneAmp); r.holds(0, 0, core::unit::LaneCrush); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.sv.now += 1000; r.ui->tick(); }},
        {"fx_place", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.holds(0, 1, core::unit::LaneCrush); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(3, 1); }},
        // in this Ground
        {"fx_off", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.key(Key::ModK); r.key(Key::Ok); }},
        // the load control holds off the first and the last
        {"fx_resting", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.holds(0, 1, core::unit::LaneCrush); r.holds(0, 2, core::unit::LaneDelay); r.sv.restingNow[0] = 5; r.key(Key::ModK); }},
        // the pages beside MIX (app/modes/MixPages.h)
        {"mix_filter", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Filter); r.ui->turn(1, 40); r.ui->turn(0, -30); }},
        {"mix_repeat", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.punch[kPunchModel] = 1; r.mixPage(MixPages::Filter); r.ui->turn(0, 30); }},
        {"mix_tape", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.punch[kPunchModel] = 2; r.mixPage(MixPages::Filter); r.ui->turn(0, -30); }},
        {"mix_scope", [](Rig& r) {   // a picture every 33 ms
             static constexpr float kHits[] = {1.0f, 0.0f, 0.45f, 0.0f, 0.8f, 0.6f, 0.0f, 0.3f};   // one a beat
             makeDemo(*r.pj); r.key(Key::Down); r.mixPage(MixPages::Scope);
             alignas(8) static uint8_t arena[gfx::kFrameArenaBytes];
             gfx::Canvas cv(arena, sizeof(arena));
             const int stepMs = 15000 / bpmOf(*r.pj, 0);
             float rings = 0.0f;
             r.tp.playing = 1;
             // no sequencer here: the lanes are in their Worlds
             for (int l = 0; l < cap::kLanes; ++l) r.tp.seat[l] = seatOf(r.pj->grounds[0].lanes[l]);
             for (int f = 0; f * 33 < 30 * stepMs; ++f) {
                 const int step = f * 33 / stepMs, was = f ? (f - 1) * 33 / stepMs : -1;
                 if (step != was && step % cap::kStepsPerBeat == 0 && kHits[step / cap::kStepsPerBeat] > 0.0f) rings = kHits[step / cap::kStepsPerBeat];
                 r.sv.laneNow[r.ui->sel()] = 0.5f * rings;
                 rings *= 0.93f;
                 r.tp.gstep = step; r.tp.shownStep = (int16_t)step; r.tp.pstep = (uint16_t)step;
                 r.sv.now += 33; r.ui->tick();
                 gfx::drawScreen(cv, *r.ui);
             }}},
        {"mix_eq", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Eq); r.ui->turn(2, -6); r.ui->turn(0, 5); }},
        // the knob key held: the knobs behind, on the scene that was there
        {"home_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Down); r.sound(1).colour[engines::colour::FILTER] = -300; r.ui->keyDown(Key::Spare); r.rests(); }},
        // KNOBS tapped: the first knob is TYPE, and it says that they stay
        {"fm_type_behind", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt1, 0); r.key(Key::Spare); }},
        {"mix_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); r.ui->keyDown(Key::Spare); r.rests(); }},
        // nothing behind: it says so
        {"knobs_none", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt2, 0); r.ui->keyDown(Key::Spare); r.sv.now += 300; r.ui->tick(); }},
        {"home_rings_half", [](Rig& r) { homeRings(r, 500, false); }},
        {"home_rings", [](Rig& r) { homeRings(r, 1000, false); }},
        {"home_rings_muted", [](Rig& r) { homeRings(r, 1000, true); }},
        {"movers_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Amp); r.ui->keyDown(Key::Spare); r.rests(); }},
        {"prism_behind", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::O2_LEVEL, 600}}); r.ui->keyDown(Key::Spare); r.rests(); }},
        {"mix_choke", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); r.ui->keyDown(Key::Spare); for (int l : {2, 3}) r.ui->layerDown(l); r.ui->turn(5, 1); for (int l : {2, 3}) r.ui->layerUp(l); r.rests(); }},
        {"mix_eq_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Down); r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->keyDown(Key::Spare); r.ui->turn(0, 5); r.rests(); }},
        {"mix_eq_lane", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->turn(2, -6); r.ui->turn(0, 5); }},
        // a lane's TILT, LOW CUT and WIDTH
        {"mix_eq_lane_more", [](Rig& r) { makeDemo(*r.pj); r.pj->sounds[1].colour[engines::colour::PAN] = 300; r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->turn(3, 40); r.ui->turn(5, 60); r.ui->turn(7, 40); r.rests(); }},
        {"mix_eq_more", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Eq); r.ui->turn(3, 40); r.ui->turn(5, 60); r.ui->turn(7, 90); }},
        // KEEP LOW under a filter that shuts the lows out, half the DRIVE
        {"mix_filter_keep", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Filter); r.ui->turn(0, 40); r.ui->turn(3, 90); r.ui->turn(4, 90); r.ui->turn(7, -60); }},
        {"mix_comp_most", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Comp); r.ui->turn(0, -50); r.ui->turn(6, -60); }},
        {"mix_pump_shape", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.mixPage(MixPages::Pump); r.ui->turn(3, 90); r.ui->turn(4, 60); r.ui->turn(5, 60); r.ui->turn(6, 100); }},
        {"mix_whole", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Whole); }},
        {"mix_comp", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Comp); r.ui->turn(7, 60); r.ui->turn(0, -20); }},
        {"mix_pump", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.mixPage(MixPages::Pump); r.ui->turn(7, 40); }},
        {"mix_pump_by", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(0); r.ui->layerUp(0); r.mixPage(MixPages::Pump); }},
        {"mix_chorus", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.slots[0] = SLOT_CHORUS; r.mixPage(MixPages::SendA); }},
        {"mix_delay", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.ui->turn(7, 40); }},
        {"mix_delay_up", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.key(Key::Spare); r.ui->turn(0, 1); r.ui->turn(0, 1); r.rests(); }},
        {"mix_delay_preset", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.key(Key::Spare); for (int i = 0; i < 6; ++i) r.ui->turn(1, 1); }},
        {"mix_reverb", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendB); r.ui->turn(7, 40); }},
        {"mix_reverb_off", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendB); r.key(Key::Ok); }},
        {"mix_delay_echo", [](Rig& r) {
             r.mixPage(MixPages::SendA); r.ui->turn(1, 40); r.ui->turn(3, 40); r.ui->turn(4, 60);
             r.struckLane(r.ui->part(), 530);
         }},
        {"project-info", [](Rig& r) { r.shiftKey(Key::File); r.ui->tick(); }},
        {"cables_led", [](Rig& r) {
             makeDemo(*r.pj); leader(r.tp, 1); r.tp.extBpm = 124; r.tp.wires.set(app::Wire::KeysPlay, 0);
             r.shiftKey(Key::File); r.tp.playing = 1; ++r.tp.playGen; r.tp.clockExt = 1; r.tp.gstep = r.tp.shownStep = 5; r.tp.heardNote = 1u << 16 | 7u << 8 | 40u; r.tp.notesHeard = 1;
             for (int t = 0; t < 24 * 7; ++t) { r.tp.ticksOut = r.tp.ticksIn = app::Arrivals::more(r.tp.ticksIn, r.sv.now * app::Arrivals::kFine); if (t % 12 == 0) r.tp.pulsesOut = app::Arrivals::more(r.tp.pulsesOut, r.sv.now * app::Arrivals::kFine); r.sv.now += 20; if (t == 164) r.tp.hitAtMs[0] = r.tp.hitAtMs[6] = r.sv.now; r.ui->tick(); }
         }},
        // PLAY on SYNC, and no pulse has come: the toast is long gone
        {"clock_waits", [](Rig& r) { makeDemo(*r.pj); leader(r.tp, 2); r.tp.clockExt = 2; r.key(Key::Play); r.sv.now += 2000; r.ui->tick(); }},
        {"step-notes", [](Rig& r) {   // a KEY lane: lane keys wrote III and V, the frame on III, and the word over it
            int li = 0;
            while (li < app::kLanes && r.pj->sounds[li].engine == core::unit::Sampler) ++li;
            r.ui->keyDown(Key::Shift); r.ui->layerDown(li); r.ui->layerUp(li); r.ui->keyUp(Key::Shift);
            app::Ground& g = r.pj->grounds[r.tp.pat];
            g.lanes[li].pitch = (uint8_t)app::Follow::Key; g.lanes[li].base = 0; app::setSource(g.lanes[li], app::SRC_STEPS);
            r.pj->key = 9; r.pj->scale = 2;
            r.key(Key::Sub); r.key(Key::Sub);
            r.ui->ps.cursor = 0;
            r.ui->layerDown(2); r.ui->layerUp(2); r.ui->layerDown(4); r.ui->layerUp(4);
            r.ui->ps.cursor = 0;
            r.ui->tick();
        }},
        {"deck-row-empty", [](Rig& r) { r.songPage(); }},   // SONG with no song yet: it names the keys that start one
        // CHANGES with no song yet: what it needs first
        {"deck-changes-empty", [](Rig& r) { r.songPage(); r.key(Key::Spare); }},
        // A A B A with a turnaround, the second slot playing, the third picked, two changes placed
        {"deck-row", [](Rig& r) {
            r.pj->grounds[1].bars = 2; r.pj->grounds[2].bars = 4;
            const uint8_t g[] = {0, 1, 0, 2, 0}, times[] = {2, 1, 2, 1, 4};
            for (int i = 0; i < 5; ++i) { app::rowSlotInsert(*r.pj, i, g[i]); r.pj->row[i].times = times[i]; }
            app::rowEventAdd(*r.pj, 1, 16, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            app::rowEventAdd(*r.pj, 3, 0, core::Landing{core::LandKind::Fill, core::LandGrid::Step, 1, 0, 0});
            r.pj->rowLoop = 1;
            r.pj->row[1].kit = 2;   // PORCH LIGHT
            r.pj->row[2].kit = 12;   // TWO WEATHERS
            r.songPage(); r.key(Key::Right); r.key(Key::Right);
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.pat = 1; r.tp.playRow = 1; r.tp.repLeft = 1; r.tp.shownStep = 20;
            r.ui->tick();
        }},
        {"deck-row-move", [](Rig& r) {   // KNOBS tapped: MOVE behind GROUND, on a chorus three steps up
            r.pj->scale = 1;
            for (int i = 0; i < 4; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            r.pj->row[2].move = 3; r.pj->row[3].move = -2;
            r.songPage(); r.key(Key::Right); r.key(Key::Right); r.key(Key::Spare);
        }},
        {"deck-row-take", [](Rig& r) {   // one change placed before, three that have just landed and are not in it yet
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 0, 8, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            r.songPage();
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.pat = 1; r.tp.playRow = 1; r.tp.repLeft = 1; r.tp.shownStep = 13;
            r.key(Key::Rec);
            const int at[] = {4, 10, 12};
            for (int k : at) r.tp.taken.push(app::TakeHit{app::RowEvent{1, 0, (uint16_t)k, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1}}, 0, 0, 0});
            r.ui->tick();
        }},
        {"deck-row-knobs", [](Rig& r) {
            for (int i = 0; i < 2; ++i) app::rowSlotInsert(*r.pj, i, i);
            const auto put = [&](int slot, core::UnitId unit, app::MoveKind kind, int at) { app::moveSet(r.pj->moves, app::moveOf(slot, 0, app::SongKnob{unit, kind, 1, (uint8_t)at}, 100)); };
            put(0, core::unit::Colour, app::MoveKind::Colour, 1); put(0, core::unit::Colour, app::MoveKind::Colour, 6);
            put(1, core::unit::Colour, app::MoveKind::Colour, 3); put(1, core::unit::FxDelay, app::MoveKind::Fx, 0);
            r.songPage();
            r.ui->tick();
        }},
        {"deck-row-change", [](Rig& r) {
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 1, 4, core::Landing{core::LandKind::Fill, core::LandGrid::Step, 1, 0, 0});
            app::rowEventAdd(*r.pj, 1, 22, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            app::rowEventAdd(*r.pj, 1, 28, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 0});
            r.songPage(); r.key(Key::Spare); r.key(Key::Right);
            r.ui->turn(5, 2);
        }},
        {"deck-row-knob", [](Rig& r) {
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 1, 22, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            const auto turn = [&](int step, int value) { app::moveSet(r.pj->moves, app::moveOf(1, (uint32_t)step, app::SongKnob{core::unit::Colour, app::MoveKind::Colour, 1, 5}, value)); };
            turn(18, 200); turn(24, 900); turn(28, 500);
            r.songPage(); r.key(Key::Spare); r.key(Key::Right);
            r.ui->turn(5, 1);
        }},
        {"deck-row-made", [](Rig& r) {   // the slots played so far, the last one going round for the second time
            r.pj->grounds[1].bars = 2;
            r.songPage(); r.key(Key::Rec); r.key(Key::Play);
            r.tp.draft.slots[0].times = 2;
            r.tp.draft.slots[1] = app::RowSlot{1, 2, 0, 0};
            r.tp.draft.n = 2;
            r.tp.pat = 1; r.tp.shownStep = 21; r.tp.pstep = 22;
            r.tp.taken.push(app::TakeHit{app::RowEvent{1, 0, 50, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1}}, 0, 0, 0});
            r.ui->tick();
        }},
        {"deck-round", [](Rig& r) {   // its number, the next card and how far off it is
            app::makeDemo(*r.pj);
            r.songPage();
            r.ui->turn(7, 4);
            r.key(Key::Ok);
            r.sv.now += 5000; r.ui->tick();
            r.key(Key::Right);
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.playRow = 1; r.tp.pat = r.pj->row[1].ground; r.tp.repLeft = r.pj->row[1].times; r.tp.shownStep = 6;
            r.ui->tick();
        }},
        {"deck-round-would", [](Rig& r) {
            app::makeDemo(*r.pj);
            r.songPage();
            r.ui->turn(7, 4);
            r.ui->tick();
        }},
        {"deck-starter-would", [](Rig& r) {
            const uint8_t g[] = {0, 1, 0, 2};
            for (int i = 0; i < 4; ++i) app::rowSlotInsert(*r.pj, i, g[i]);
            r.songPage(); r.key(Key::Right);
            // slowly: a quick turn skips
            for (int i = 0; i < app::kNextParts + 2; ++i) { r.sv.now += 200; r.ui->turn(3, 1); }
            r.ui->tick();
        }},
        {"deck-part-would", [](Rig& r) {
            app::makeFactoryProject(2, *r.pj);   // the first Starter
            for (int i = 0; i < 2; ++i) app::rowSlotInsert(*r.pj, i, 0);
            r.songPage();
            r.ui->turn(3, 1);
            r.ui->tick();
        }},
        // the first start: three knocks from the other shore, and yours
        {"evening", [](Rig& r) { r.sv.newKnock = "NEXT\n0 2 100\n200 2 100\n600 5 100\n"; r.ui->readControllers(); for (int i = 0; i < 40; ++i) r.sv.now += 100, r.ui->tick(); for (int l : {0, 7, 8}) r.ui->layerDown(l), r.ui->layerUp(l); }},
        {"finds", [](Rig& r) {
             for (int id : {2, 3, 5, 6, 8, 9, 13, 14, 16, 19, 21, 25, 26, 32}) r.sv.finds += std::to_string(id) + " NIGHT BUS\n";
             r.ui->readControllers();
             r.shiftKey(Key::Glob); r.ui->turn(0, 0);
             r.ui->turn(1, 1);
         }},
        {"credits", [](Rig& r) {   // the third boat has just gone, the first two are on their way
             r.shiftKey(Key::Glob); r.key(Key::Right); r.ui->turn(0, 0);
             for (int i = 0; i < 3; ++i) { r.ui->turn(0, 1); for (int k = 0; k < 30; ++k) r.sv.now += 100, r.ui->tick(); }
         }},
        {"harmony", [](Rig& r) {   // A minor, four boats, the third borrowed and where you stand; the second sounding
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 4; pg.stack = 1;
            const uint8_t deg[] = {0, 5, 2, 4};
            for (int i = 0; i < 4; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            pg.slots[2].flags = app::kSlotBorrow;
            r.key(Key::Info); r.key(Key::Right); r.key(Key::Right);
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 5; r.tp.chordBar = 1;
            r.ui->tick();
        }},
        {"harmony_played", [](Rig& r) {   // drawn dimmer, with what the slot holds; lanes 3 and 8 play the chords
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 4; pg.stack = 0;
            const uint8_t deg[] = {0, 5, 2, 4};
            for (int i = 0; i < 4; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            for (int l = 0; l < app::kLanes; ++l) r.lane(l).pitch = (uint8_t)(l == 2 || l == 7 ? app::Follow::Chord : app::Follow::Free);
            r.key(Key::Info);
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 3;
            r.ui->tick();
        }},
        // the fourth borrowed (too narrow for the word: its name), no lane plays them
        {"harmony_stopped", [](Rig& r) {
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 8; pg.stack = 0;
            const uint8_t deg[] = {0, 5, 2, 4, 0, 3, 6, 4};
            for (int i = 0; i < 8; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            pg.slots[3].flags = app::kSlotBorrow;
            for (int l = 0; l < app::kLanes; ++l) r.lane(l).pitch = (uint8_t)app::Follow::Free;
            r.key(Key::Info);
            r.ui->tick();
        }},
        // the NEXT berth, past three chords: no chord there yet, CHORD ties one up, the other knobs say so
        {"harmony_next", [](Rig& r) {
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 3; pg.stack = 0;
            const uint8_t deg[] = {0, 5, 2};
            for (int i = 0; i < 3; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            r.key(Key::Info);
            r.ui->harmonyJump(3);
            r.ui->tick();
        }},
        // a beat, half a bar, two bars; one pushed an eighth, a sus4, a seventh over its third, a held bass, one pinned
        // wide and high
        {"harmony_own", [](Rig& r) {
            r.pj->key = 5; r.pj->scale = 1;   // F major: its B is a flat
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 6; pg.stack = 0;
            const uint8_t deg[] = {0, 3, 4, 5, 1, 4}, beats[] = {8, 2, 2, 0, 1, 3};
            for (int i = 0; i < 6; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; pg.own[i] = app::ChordOwn{}; pg.own[i].beats = beats[i]; }
            pg.own[1].stack = app::CK_SEVENTH + 1; pg.own[1].bass = 1;
            pg.own[2].bass = app::kBassHold;
            pg.own[3].push = 2; pg.own[3].stack = app::CK_SUS4 + 1;
            pg.own[5].voice = app::ownVoice(2, 3, 1);
            r.key(Key::Info); r.key(Key::Right);
            r.ui->tick();
        }},
        {"harmony_upper", [](Rig& r) {   // the knob key tapped: the knobs are the key, the scale and the whole Ground's
            r.pj->key = 9; r.pj->scale = 2;
            r.key(Key::Info);
            r.key(Key::Spare);
            r.ui->tick();
        }},
        {"harmony_sixteen", [](Rig& r) {   // no berth left: the view must have gone with you to the last boat
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = cap::kChordSlots; pg.stack = 0;
            for (int i = 0; i < cap::kChordSlots; ++i) { pg.slots[i].degree = (uint8_t)(i * 3 % 7); pg.slots[i].flags = 0; pg.own[i] = app::ChordOwn{}; }
            r.key(Key::Info);
            for (int i = 1; i < cap::kChordSlots; ++i) r.key(Key::Right);
            r.ui->tick();
        }},
        {"harmony_turn", [](Rig& r) {   // TURNAROUND on, its V sounding; Sandpile's GRAIN moves the chords
            r.pj->key = 9; r.pj->scale = 2;
            app::Ground& g = r.pj->grounds[r.tp.pat];
            g.worlds[1].type = core::unit::Sandpile;
            g.prog.length = 3; g.prog.advance = app::ADV_WORLD; g.prog.world = 1; g.prog.channel = 0; g.prog.turnaround = 1;
            r.key(Key::Info);
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 4; r.tp.chordFlags = app::kChordBorrow | app::kChordTurn;
            r.ui->tick();
        }},
        {"project-midi", [](Rig& r) {
             r.pj->sounds[6].out = {11, 0, app::PLAYS_OUT, 12}; r.pj->sounds[5].out.plays = app::PLAYS_HERE; r.pj->sounds[1].out.note = 39;
             r.shiftKey(Key::File); r.key(Key::Right); r.ui->layerDown(6); r.ui->layerUp(6);
             r.tp.heardNote = 1u << 16 | 7u << 8 | 40u; r.tp.notesHeard = 1;
             r.ui->tick();
         }},
        {"taught", [](Rig& r) {
             r.pj->grounds[0].worlds[0].type = core::unit::Fireflies;
             // as the card has them: docs/MIDI.md
             const auto knob = [&](int cc, int ch, char kind, int at, int unit, int index) { r.sv.controllers += std::to_string(cc) + " " + std::to_string(ch) + " " + kind + " " + std::to_string(at) + " " + std::to_string(unit) + " " + std::to_string(index) + "\n"; };
             knob(74, 1, 'V', 6, core::unit::Colour, engines::colour::FILTER); knob(71, 1, 'V', 6, core::unit::Prism, 2); knob(20, 1, 'V', 3, core::unit::Prism, 5); knob(16, 1, 'W', 0, 0, 1);
             knob(11, 1, 'T', 0, 0, 0); knob(7, 1, 'M', 0, 0, 0); knob(17, 2, 'N', 1, 0, 0); knob(18, 2, 'V', 0, core::unit::Modal, 3);
             r.ui->readControllers();
             r.shiftKey(Key::File); r.key(Key::Right); r.key(Key::Right);
             for (const auto& c : {std::pair<int, int>{74, 88}, {71, 30}, {16, 64}, {7, 100}, {74, 96}}) r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)c.first, (uint8_t)c.second});
             r.ui->midiKnobs(); r.ui->tick();
         }},
        {"taught_none", [](Rig& r) { r.shiftKey(Key::File); r.key(Key::Right); r.key(Key::Right); r.ui->tick(); }},
        {"home_out_only", [](Rig& r) { r.pj->sounds[6].out.plays = app::PLAYS_OUT; r.ui->layerDown(6); r.ui->layerUp(6); r.ui->tick(); }},
        {"save-new", [](Rig& r) {
             r.key(Key::PartK);
             int row = 0;
             for (int i = 0; i < r.ui->browseCount(); ++i) if (r.ui->browseItem(i) == 12) row = i;
             while (r.ui->browseIdx() < row) r.key(Key::Right);
             r.key(Key::Ok);
             setSend(*r.pj, r.ui->part(), 0, 40); r.pj->fx.amp[r.ui->part()][0] = 2;
             r.key(Key::Flt1);
             r.ui->keyDown(Key::Add); r.sv.now += 400; r.ui->tick(); r.key(Key::Ok); r.ui->keyUp(Key::Add);
             for (int i = 0; i < 6; ++i) r.key(Key::Right);
         }},
        {"mix_lock", [](Rig& r) {
             r.stepNext();
             // a step held has no whole mix: its lane's page first
             r.ui->layerDown(2); r.key(Key::Mixer); r.ui->layerUp(2); r.mixPage(MixPages::SendA);
             r.ui->turn(2, 40); r.ui->turn(1, 12);
         }},
        {"picker-play", [](Rig& r) { r.card(); r.folder(4, 1); r.pick(4, 12); }},
        {"picker-folder", [](Rig& r) { r.card(); r.folder(4, 3); }},
        {"picker-moved", [](Rig& r) { r.card(); r.folder(4, 3); r.pick(4, 0); }},
        {"picker-end", [](Rig& r) { r.card(); r.folder(4, 2); r.pick(4, 500); }},
        {"picker-sound", [](Rig& r) { r.card(); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.folder(1, 1); r.pick(0, 12); }},
        {"picker-step", [](Rig& r) {
             r.card(); r.stepNext(); r.pickStep(2); r.shiftKey(Key::Sub); r.key(Key::Osc2);
             setStepOn(r.st(7, 2), false);
             r.folder(0, 2); r.pick(0, 5);
         }},
        {"picker-lock", [](Rig& r) {
             r.card(); r.stepNext();
             r.ui->layerDown(2); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.ui->layerUp(2); r.folder(1, 1); r.pick(0, 4);
         }},
        {"picker-file", [](Rig& r) { r.card(); r.folder(4, 2); r.pick(4, 12); r.key(Key::PartK); }},
        // The third kit swapped in while stopped: its row says ON. Then SOUNDS' field: a walk with BRIGHT and LENGTH, and a sound found on ENGINE's short list
        {"browse-trial", [](Rig& r) {
             const auto go = [&r](int knob, int n) { for (int k = 0; k < (n < 0 ? -n : n); ++k) r.ui->turn(knob, n < 0 ? -1 : 1); r.sv.now += 400; r.ui->tick(); };
             for (const int lane : {5, 0}) { r.ui->layerDown(lane); r.ui->layerUp(lane); r.key(Key::PartK); go(1, -30); go(6, lane ? 12 : 5); go(7, lane ? 6 : -4); r.key(Key::Ok); }
             r.play(400); r.key(Key::PartK); go(1, -30);
             go(6, 6); go(7, 7); go(6, 5); go(7, -8); go(6, 5);
             r.sv.now += 90;   // its ring is on the way out
         }},
        {"browse-vary", [](Rig& r) {   // KNOBS held: VARY behind LENGTH, on the lane's own sound
             r.key(Key::PartK);
             r.ui->keyDown(Key::Spare);
             r.ui->turn(7, 7);
             r.sv.now += 400;
             r.ui->tick();
         }},
        {"browse-engine", [](Rig& r) { r.key(Key::PartK); r.ui->turn(1, -30); r.ui->turn(0, 3); r.key(Key::Right); }},
        {"browse-alts", [](Rig& r) { r.alternates("S01", 2, Role::Perc, {907, 908, 914, 915}); r.key(Key::Right); r.key(Key::Ok); }},
        {"project-name", [](Rig& r) { snprintf(r.pj->name, sizeof r.pj->name, "PORCH LIGHT"); r.key(Key::File); toRow(*r.ui, 2); r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift); r.ui->turn(0, 6); }},
        // a project with no kit has no ALTERNATES: the page says so
        {"browse-none", [](Rig& r) { r.key(Key::PartK); r.ui->turn(0, -1); r.ui->turn(0, -1); }},
        {"browse-yours-none", [](Rig& r) { r.key(Key::PartK); r.ui->turn(0, -1); }},
        {"browse-files", [](Rig& r) { filesPage(r); }},
        {"browse-files-used", [](Rig& r) {
             filesPage(r);
             r.sv.songUses.assign(1, SongUse());
             strcpy(r.sv.songUses[0].name, "PAPER TRAM");
             r.sv.songUses[0].uses = true;
             r.key(Key::Right);
             filesTick(r, 20);
             r.markedKey(Key::Clear);
             filesTick(r, 20);
         }},
        {"browse-files-name", [](Rig& r) {
             filesPage(r);
             r.key(Key::Right);
             filesTick(r, 20);
             r.markedKey(Key::Copy);
             r.markedKey(Key::Paste);
             r.ui->turn(1, 3);
             r.sv.now += 3000;
             r.ui->tick();
         }},
        {"browse-files-moving", [](Rig& r) {
             filesPage(r);
             r.key(Key::Right);
             filesTick(r, 20);
             r.markedKey(Key::Copy);
             r.markedKey(Key::Paste);
             r.ui->turn(2, 1);
             r.sv.copyPieces = 1000;
             filesTick(r, 20);
             r.key(Key::Ok);
             filesTick(r, 620);
         }},
        {"browse-files-song", [](Rig& r) {
             filesPage(r, "PAPER TRAM.DBP");
             for (int i = 0; i < 12; ++i) r.key(Key::Right);
             filesTick(r, 20);
         }},
        {"browse-files-folder", [](Rig& r) { filesPage(r); r.key(Key::Left); r.key(Key::Left); r.key(Key::Left); filesTick(r, 3); }},
        {"browse-no-lead", [](Rig& r) {
             r.ui->layerDown(7); r.ui->layerUp(7); r.key(Key::PartK);
             Cell c[8];
             for (int i = 0; i < 30 && (r.ui->cells(c), strcmp(c[0].value.c_str(), "LEAD")); ++i) r.ui->turn(0, 1);
             r.key(Key::Ok);
         }},
        {"browse-kits", [](Rig& r) { r.key(Key::PartK); for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1); r.key(Key::Right); r.key(Key::Right); r.key(Key::Ok); }},
        {"toast", [](Rig& r) { r.key(Key::Mute); r.key(Key::Mute); r.ui->say(Toast::LaneMuted, 1); }},
        {"step_play", [](Rig& r) { r.stepNext(); r.tp.playing = 1; r.tp.shownStep = 5; r.ui->tick(); }},
        // the page says how the lane keys become steps
        {"step_lanes", [](Rig& r) { makeDemo(*r.pj); setSource(r.lane(6), SRC_STEPS); r.ui->layerDown(6); r.ui->layerUp(6); r.key(Key::Sub); r.tp.playing = 1; r.tp.shownStep = 5; r.ui->tick(); }},
        {"harmony_keys", [](Rig& r) { makeDemo(*r.pj); r.turnedOnPage(Key::Info, KeysAre::Chords); r.ui->tick(); }},   // they stay chords
        // they stay the yard's doors
        {"world_doors", [](Rig& r) { r.starter("S33", 0, 18 * 375); r.shiftKey(Key::Osc1); }},
        // an empty one held
        {"step_empty", [](Rig& r) { r.stepNext(); setSource(r.lane(0), SRC_STEPS); r.ui->layerDown(0); r.sv.now += 500; r.ui->tick(); }},
        {"slice", setupSlice},
        {"slice_edit", [](Rig& r) { setupSlice(r); r.key(Key::Ok); r.ui->turn(0, 1); r.ui->turn(1, 1); }},
        {"project-factory", [](Rig& r) { r.key(Key::File); toRow(*r.ui, -1); }},
        {"project-asks", [](Rig& r) {
             r.sv.saveSlot(1, *r.pj); r.ui->refreshCard(); r.ui->tick(); r.pj->bpm = 99; r.key(Key::File);
             toRow(*r.ui, 1);
             r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift); }},
        {"project-unsaved", [](Rig& r) {
             r.sv.saveSlot(1, *r.pj); r.ui->startedOn({1, false}); r.key(Key::File); r.pj->bpm = 99; r.sv.now += 1000; r.ui->tick(); }},
        {"project-last-save", [](Rig& r) {
             r.sv.saveSlot(1, *r.pj); r.pj->bpm = 99; r.sv.saveSlot(1, *r.pj); r.ui->startedOn({1, false}); r.key(Key::File); r.ui->turn(2, -1); }},
        {"project-tells", [](Rig& r) {
             int i = 0;
             do makeFactoryProject(++i, *r.pj);
             while (i < kFactoryProjects - 1 && r.pj->grounds[0].worlds[0].type == core::kNoUnit);
             r.pj->key = 10; r.pj->scale = kScaleMinor;
             r.sv.saveSlot(1, *r.pj); r.ui->refreshCard(); r.key(Key::File); toRow(*r.ui, 1); r.sv.now += 1000; r.ui->tick(); }},
        {"project-missing", [](Rig& r) {
             missSample(r); r.sv.saveSlot(1, *r.pj); r.ui->refreshCard(); r.key(Key::File); toRow(*r.ui, 1); r.sv.now += 1000; r.ui->tick(); }},
        {"sample-missing", [](Rig& r) { missSample(r); r.soundPage(PG_SMP); }},
        {"slices-missing", [](Rig& r) { missSample(r); r.soundPage(PG_SLC); r.ui->turn(0, 1); }},
        {"project-export", [](Rig& r) { r.key(Key::File); toRow(*r.ui, kCardSlots); }},
        // a punched sheet
        {"project-export-midi", [](Rig& r) { r.key(Key::File); toRow(*r.ui, kCardSlots); r.ui->turn(6, 1); r.ui->turn(6, 1); }},
        {"project-export-share", [](Rig& r) { r.key(Key::File); toRow(*r.ui, kCardSlots); for (int i = 0; i < 3; ++i) r.ui->turn(6, 1); }},
        {"project-export-run", [](Rig& r) {
             r.key(Key::File); toRow(*r.ui, kCardSlots);
             r.ui->turn(6, 1); r.sv.exportPercent = 65; r.key(Key::Ok); r.ui->tick(); }},
        // a low pass with some resonance, a level trim and a reverb send; an engine lane's EXCITE and BODY are its C3 row's pages
        {"colour", [](Rig& r) {
             namespace col = engines::colour;
             int16_t* c = r.sound(0).colour;
             c[col::FILTER] = -400; c[col::RESO] = 300; c[col::LEVEL] = -30; c[col::REVERB] = 250;
             r.key(Key::Grit);
         }},
        {"colour_hit", [](Rig& r) {   // every knob up, a hit's envelope half way back
             namespace col = engines::colour;
             int16_t* c = r.sound(0).colour;
             c[col::FILTER] = -550; c[col::RESO] = 450; c[col::ENV] = 500; c[col::DRIVE] = 600; c[col::PAN] = -500; c[col::DELAY] = 400; c[col::REVERB] = 700;
             r.key(Key::Grit);
             r.struckLane(0, 60);
         }},
        {"colour_worn", [](Rig& r) {
             namespace col = engines::colour;
             int16_t* c = r.sound(0).colour;
             c[col::FILTER] = 300; c[col::BITS] = 500; c[col::RATE] = 500; c[col::DRIFT] = 1000;
             r.key(Key::Grit);
         }},
        {"drum_excite", [](Rig& r) { makeSound(r.sound(2), core::unit::Drum, engines::paramsOf); r.ui->layerDown(2); r.ui->layerUp(2); r.key(Key::Flt1); }},
        {"fm_body", [](Rig& r) { makeSound(r.sound(3), core::unit::Fm, engines::paramsOf); r.ui->layerDown(3); r.ui->layerUp(3); r.key(Key::Flt2); }},
        // each on a sound that uses the page, stopped (gfx/PrismFace.cpp)
        {"prism_osc", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::MODEL, px::kFold}, {px::TIMBRE, 520}, {px::SHAPE, 300}, {px::O2_LEVEL, 500}, {px::SUB, 400}}); }},
        {"prism_osc2", [](Rig& r) { r.prism(Key::Flt1, 1, {{px::MODEL, px::kPwm}, {px::O2_LEVEL, 600}, {px::O2_SHAPE, 500}, {px::O2_TUNE, 70}, {px::SUB, 300}}); }},
        {"prism_voice", [](Rig& r) { r.prism(Key::Flt1, 2, {{px::MODEL, px::kSupersaw}, {px::STACK, 4}, {px::SHAPE, 300}, {px::MORPH, 600}, {px::O2_LEVEL, 400}, {px::O2_TUNE, 190}, {px::SUB, 500}}); }},
        {"prism_filter", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 560}, {px::RESO, 600}, {px::FTYPE, px::kLadder}}); }},
        {"prism_amp", [](Rig& r) { r.prism(Key::Flt2, 1, {{px::ATTACK, 120}, {px::DECAY, 900}, {px::SUSTAIN, 450}, {px::RELEASE, 700}, {px::LOW_CUT, 120}, {px::HI_CUT, 9500}}); }},
        {"prism_filter2", [](Rig& r) { r.prism(Key::Flt2, 2, {{px::CUTOFF, 480}, {px::RESO, 500}, {px::F2_TYPE, 2}, {px::F2_CUT, 240}, {px::F2_RESO, 700}, {px::F2_ROUTE, 1}}); }},
        {"prism_soft_dull", [](Rig& r) { r.prism(Key::Flt1, 2, {{px::O2_LEVEL, 400}, {px::O2_TUNE, 190}, {px::SUB, 500}, {px::VEL_TIMB, 400}}); }},
        {"prism_env_bright", [](Rig& r) { r.prism(Key::Flt2, 2, {{px::CUTOFF, 480}, {px::RESO, 500}, {px::F2_TYPE, 2}, {px::F2_CUT, 240}, {px::F2_RESO, 700}, {px::F2_ROUTE, 1}, {px::ENV_TIMB, 800}}); }},
        {"prism_grit", [](Rig& r) { r.prism(Key::Grit, 1, {{px::BITS, 4}, {px::RATE, 60}, {px::COMPAND, 500}, {px::MODEL, px::kFold}, {px::TIMBRE, 200}}); }},
        // a tenth of a second after a note; and a knob that waits for another, turned
        {"prism_osc_play", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::O2_LEVEL, 500}, {px::DECAY, 400}, {px::SUSTAIN, 0}}); r.struckLane(3, 100); }},
        {"prism_filter_play", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 400}, {px::RESO, 600}, {px::FENV, 500}}); r.struckLane(3, 100); }},
        {"prism_amp_play", [](Rig& r) { r.prism(Key::Flt2, 1, {{px::DECAY, 400}, {px::SUSTAIN, 0}}); r.struckLane(3, 100); }},
        {"prism_needs", [](Rig& r) { r.prism(Key::Flt1, 0, {}); r.ui->turn(4, 1); }},
        // the struck engines' pages (gfx/HitFace.cpp), at their defaults; drum_excite and fm_body are above
        {"drum_body", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt2, 0); }},
        {"drum_more", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt1, 1); }},
        {"metal_excite", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt1, 0); }},
        {"metal_body", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt2, 0); }},
        {"modal_excite", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); }},
        {"modal_body", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt2, 0); }},
        {"modal_bounce", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::modal::BOUNCE] = p[engines::modal::SCATTER] = 700; p[engines::modal::NOISE] = 800; p[engines::modal::NOISE_TONE] = 1000; r.rests(); }},
        {"modal_rise", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::modal::RISE] = 400; p[engines::modal::NOISE] = 800; p[engines::modal::NOISE_TONE] = -1000; r.rests(); }},
        {"drum_amp", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt2, 1); r.rests(); }},   // as it starts: the drum falls by itself
        {"metal_amp", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt2, 1); auto& p = r.sound(3).params; p[engines::metal::ATTACK] = 900; p[engines::metal::HI_DECAY] = 8000; r.rests(); }},
        {"modal_amp", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt2, 1); auto& p = r.sound(3).params; p[engines::modal::AMP_DECAY] = 300; p[engines::modal::SUSTAIN] = 500; p[engines::modal::RELEASE] = 120; r.rests(); }},
        {"string_amp", [](Rig& r) { r.engine(core::unit::String, Key::Flt2, 1); auto& p = r.sound(3).params; p[engines::string::ATTACK] = 60; p[engines::string::AMP_DECAY] = 700; p[engines::string::SUSTAIN] = 0; r.rests(); }},
        {"fm_excite", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt1, 0); }},
        {"fm_held", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::fm::IDX_HOLD] = p[engines::fm::KEY_IDX] = 1000; r.rests(); }},
        {"fm_bent", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt2, 0); auto& p = r.sound(3).params; p[engines::fm::BEND] = 480; p[engines::fm::BEND_TIME] = 300; r.rests(); }},
        {"fm_bent_up", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt2, 0); auto& p = r.sound(3).params; p[engines::fm::BEND] = -240; r.rests(); }},
        {"metal_vel_bright", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt1, 0); r.sound(3).params[engines::metal::VEL_BRIGHT] = 1000; r.rests(); }},
        {"string_body", [](Rig& r) { r.engine(core::unit::String, Key::Flt2, 0); }},
        {"string_bounce", [](Rig& r) { r.engine(core::unit::String, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::string::BOUNCE] = p[engines::string::SCATTER] = 700; p[engines::string::NOISE] = 800; p[engines::string::NOISE_TONE] = -1000; r.rests(); }},
        {"string_rise", [](Rig& r) { r.engine(core::unit::String, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::string::RISE] = 400; p[engines::string::NOISE] = 800; p[engines::string::NOISE_TONE] = 1000; r.rests(); }},
        {"string_box", [](Rig& r) { r.engine(core::unit::String, Key::Flt2, 0); auto& p = r.sound(3).params; p[engines::string::WOOD] = 1000; p[engines::string::BOX] = 700; p[engines::string::LET_GO] = 800; r.rests(); }},
        {"string_box_small", [](Rig& r) { r.engine(core::unit::String, Key::Flt2, 0); auto& p = r.sound(3).params; p[engines::string::WOOD] = 250; p[engines::string::BOX] = 0; p[engines::string::LET_GO] = 200; r.rests(); }},
        {"grain_cloud", [](Rig& r) { r.engine(core::unit::Grain, Key::Flt1, 0); }},
        {"grain_body", [](Rig& r) { r.engine(core::unit::Grain, Key::Flt2, 0); }},
        // a few bars in; the lane that taps each world selected
        {"world_fireflies", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(3); r.ui->layerUp(3); r.play(4 * 375); r.key(Key::Osc1); }},
        {"world_sandpile", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.play(6 * 375); r.key(Key::Osc1); }},
        {"world_empty", [](Rig& r) { r.key(Key::Osc1); }},
        // each from the Starter that plays it, a few bars in, the lane on its first channel selected
        {"world_aftershock", [](Rig& r) { r.starter("S02", 3, 8 * 375); }},
        {"world_ringing", [](Rig& r) { r.starter("S03", 2, 8 * 375); }},
        {"world_loom", [](Rig& r) { r.starter("S05", 3, 8 * 375); }},
        {"world_constellation", [](Rig& r) { r.starter("S06", 3, 8 * 375); }},
        {"world_tombola", [](Rig& r) { r.starter("S07", 3, 8 * 375); }},
        {"world_traffic", [](Rig& r) { r.starter("S08", 1, 8 * 375); }},
        // a slot's first world on a lane of steps, which three bars will give it; one that hears a lane
        // DEPOT CAT, its drums aboard: two trams have swapped doors
        {"world_switchyard", [](Rig& r) { r.starter("S33", 0, 18 * 375); }},
        // your two beats said, theirs begun
        {"world_owls", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.play(5 * 375); }},
        // SAW-WHET's lane: the title says what wakes it
        {"world_owls_asleep", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.pj->grounds[0].worlds[0].knobs[worlds::owls::kAwake] = 0; r.ui->layerDown(7); r.ui->layerUp(7); r.play(5 * 375); }},
        // CYCLE ends before their turn
        {"world_owls_cut", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.pj->grounds[0].worlds[0].knobs[worlds::owls::kTurn] = 127; r.pj->grounds[0].worlds[0].cycle = 1; r.play(5 * 375); }},
        // two bars in, the counter full; after quiet ones each thing owes more
        {"world_pawnshop", [](Rig& r) { pawnshopPlays(r, 2); }},
        {"world_pawnshop_owed", [](Rig& r) { pawnshopPlays(r, 5); }},
        {"world_pawnshop_empty",
         [](Rig& r) {
             pawnshopAt(r);
             r.pj->sounds[kShopLane].engine = core::unit::Sampler;   // nothing bought yet
         }},
        {"world_choose", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(3); r.ui->layerUp(3); r.play(4 * 375); r.key(Key::Osc1); r.key(Key::Spare); }},
        {"world_choose_new", [](Rig& r) { r.key(Key::Osc1); for (int i = 0; i < 7; ++i) r.ui->turn(0, 1); r.rests(); r.ui->turn(1, 1); r.rests(); }},
        {"world_choose_hears", [](Rig& r) { r.ui->layerDown(2); r.ui->layerUp(2); r.key(Key::Osc1); r.ui->turn(0, 1); r.ui->turn(0, 1); r.rests(); }},
        // a sweep slower than a bar, and a run from each hit
        {"movers", [](Rig& r) { fourMovers(r); r.key(Key::Amp); playMovers(r, 5 * 375 + 180); }},
        {"movers_rest", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Amp); }},
        {"movers_one", [](Rig& r) { fourMovers(r); r.sound(0).movers[0].rate = 768; r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        {"movers_each_note", [](Rig& r) { fourMovers(r); r.key(Key::Amp); r.ui->turn(1, 1); r.key(Key::Right); playMovers(r, 2 * 375); }},
        // another lane's hits open this one's FILTER
        {"movers_lane_hits", [](Rig& r) { fourMovers(r); Mover& m = r.sound(0).movers[0]; m.source = MSRC_LANE + 1; m.target = MTGT_FILTER; m.rate = 96; m.fade = 0; setSource(r.lane(1), SRC_STEPS); r.lane(1).len = 16; for (const int at : {0, 4, 7, 12}) setStepOn(stepAt(r.pj->grounds[r.tp.pat], 1, at), true); r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        {"movers_mix", [](Rig& r) { mixMovers(r); r.shiftKey(Key::Amp); playMovers(r, 5 * 375 + 180); }},
        {"movers_mix_one", [](Rig& r) { mixMovers(r); r.shiftKey(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        // with the longest names there are
        {"movers_effects", [](Rig& r) { fourMovers(r); slotMovers(r); r.key(Key::Amp); playMovers(r, 5 * 375); }},
        {"movers_effects_one", [](Rig& r) { fourMovers(r); slotMovers(r); r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        // the demo's kick: TUNE A and B up the octave, BEND and the DECAYs where they sound now
        {"listen_knobs", [](Rig& r) { listenKick(r); r.key(viewOf(Place::Excite).key); r.play(2 * 375); }},
        {"listen_knobs_body", [](Rig& r) { listenKick(r); r.key(viewOf(Place::Body).key); r.play(2 * 375); }},
        // the default lane (EUCLID); a lane on WINDUP BOX (a lead: notes), its neighbours in the scroll above and below; one on TRAP ROLL (a hat: hits as tall as loud)
        {"steps_world", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Sub); }},
        {"notes_world", [](Rig& r) {   // RANGE 4, STRAY 30: its hits at their notes
            makeDemo(*r.pj);
            app::LaneHead& l = r.lane(2);
            r.pitchOf(2, app::Follow::Chord); l.range = 4; l.stray = 30;
            r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Osc2);
        }},
        {"steps_fill", [](Rig& r) {   // ACCENT's rims and ROLL's ticks lit
            r.key(Key::Sub);
            r.lane(0).pitch = (uint8_t)app::Follow::Key; r.lane(0).stray = 40; r.lane(0).energy = app::ER_BOTH;
            r.ui->keyDown(Key::Fill);
        }},
        {"notes_phrase", [](Rig& r) {
            phraseLane(r, 18); r.lane(0).pitch = (uint8_t)app::Follow::Key; r.lane(0).energy = app::ER_BOTH;
            r.key(Key::Osc2); r.ui->keyDown(Key::Fill);
        }},
        {"steps_follow", [](Rig& r) { makeDemo(*r.pj); setSource(r.lane(1), SRC_FOLLOW); r.lane(1).follow = 0; r.ui->layerDown(1); r.ui->layerUp(1); r.play(6 * 375); r.key(Key::Sub); }},
        {"steps_euclid", [](Rig& r) { r.key(Key::Sub); }},
        // five hits: a star of threads, the one under way lit
        {"steps_euclid_play", [](Rig& r) { r.lane(0).euK = 5; r.play(20 * 8); r.key(Key::Sub); }},
        {"steps_phrase", [](Rig& r) { phraseLane(r, 18); r.play(20 * 8); r.key(Key::Sub); }},
        {"steps_chords", [](Rig& r) { r.sv.bank = &HostServices::chordPhrase(); r.pj->key = 9; r.pj->scale = kScaleMinor; r.ui->takePhrase(0, r.sv.bank->at(0)); setSource(r.lane(0), SRC_PHRASE); r.key(Key::Sub); }},
        // the second bar of a one-bar Ground: the ring's light at step 12 with the bar half done; on HOME lane 1 at half time, 2 at double, 3 as written
        {"steps_half", [](Rig& r) { twoRates(r); r.key(Key::Sub); }},
        {"home_rates", [](Rig& r) { twoRates(r); }},
        // hits off their lines (over a step's own NUDGE)
        {"lean_ring", [](Rig& r) { r.lane(0).euK = 5; r.lane(0).lean = 9; r.play(20 * 8); r.key(Key::Sub); }},
        {"lean_phrase", [](Rig& r) { phraseLane(r, 18); r.lane(0).lean = -7; r.play(20 * 8); r.key(Key::Sub); }},
        {"lean_world", [](Rig& r) { makeDemo(*r.pj); r.lane(2).lean = 12; r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Sub); }},
        {"lean_home", [](Rig& r) { makeDemo(*r.pj); for (int l = 0; l < app::kLanes; ++l) r.lane(l).lean = (int8_t)(12 - l % 3 * 12); r.play(6 * 375); }},
        {"lean_step", [](Rig& r) { r.lane(0).lean = 8; app::stepAt(r.pj->grounds[0], 0, 4).micro = -12; r.stepNext(); }},
        // hits as tall as they sound: in threes on STEPS and in HOME's rows, on the beats in a phrase
        {"lilt_ring", [](Rig& r) { r.lane(0).euK = 11; r.lane(0).accent = 80; r.play(20 * 8); r.key(Key::Sub); }},
        {"lilt_phrase", [](Rig& r) { phraseLane(r, 49); r.lane(0).accent = -90; r.key(Key::Sub); }},
        {"lilt_home", [](Rig& r) { makeDemo(*r.pj); for (int l = 0; l < app::kLanes; ++l) r.lane(l).accent = (int8_t)(l % 2 ? 90 : -90); r.play(6 * 375); }},
        // with the knob key and a turn there is no map, but big steps
        {"shift_map", [](Rig& r) { r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        {"shift_map_step", [](Rig& r) { r.stepNext(); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        // + and − are the rows
        {"shift_map_list", [](Rig& r) { r.key(viewOf(Place::Memory).key); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        // three bars reads SAVE
        {"shift_map_sound", [](Rig& r) { r.key(Key::Flt1); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        {"shift_turn", [](Rig& r) { r.soundPage(PG_FLT1); r.ui->keyDown(Key::Spare); r.ui->turn(0, 1); r.sv.now += 400; r.ui->tick(); }},
        // stopped, the two cards land at once
        {"hand", [](Rig& r) { handDeal(r); r.ui->keyDown(Key::Glob); }},
        {"deck-table", [](Rig& r) {
             handDeal(r);
             r.key(Key::Glob);
             r.ui->keyDown(Key::Glob); r.ui->layerDown(1); r.ui->layerUp(1); r.ui->keyUp(Key::Glob);
             r.key(Key::Right); r.key(Key::Right);
         }},
        {"hand_knobs", [](Rig& r) {   // HAND with KNOBS held: LANDS stands behind the last of them, off the bar
             handDeal(r);
             r.key(Key::Glob);
             r.ui->keyDown(Key::Spare);
             r.ui->turn(7, -1);
         }},
        {"deck-table-mint", [](Rig& r) {   // TEMP held on FILTER, the third slot emptied, the three bars pressed
             handDeal(r);
             r.pj->hand[2] = 0;
             r.ui->keyDown(Key::StepK);   // the rig starts on HOME: its sixth knob is FILTER
             for (int i = 0; i < 9; ++i) r.ui->turn(5, -3);
             r.key(Key::Glob);
             r.key(Key::Right); r.key(Key::Right);
             r.key(Key::Ok);
         }},
        {"hand_table", [](Rig& r) {
             handDeal(r);
             r.ui->keyDown(Key::Glob);
             r.ui->layerDown(1); r.ui->layerUp(1);   // Nothing on the One: When
             r.ui->layerDown(2); r.ui->layerUp(2);   // Chop It Up: What
             r.ui->keyUp(Key::Glob);
             r.ui->keyDown(Key::Glob);
         }},
        // what waits for the bar line: the one amber mark
        {"wait_mutes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({1, 3, 6}); }},
        // a Ground bars away; that and lanes, with the row's end free; every kind at once beside cards and embers, counted; a Round
        {"next_ground", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Right); }},
        {"next_both", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({1, 3, 6}); r.key(Key::Right); r.key(viewOf(Place::Excite).key); }},
        {"next_all", [](Rig& r) {
             makeDemo(*r.pj); handDeal(r);
             r.play(3 * 375);
             r.muteKeys({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
             r.ui->keyDown(Key::Glob); r.ui->layerDown(1); r.ui->layerUp(1); r.ui->keyUp(Key::Glob);
             r.key(Key::Right);
         }},
        {"next_two_times", [](Rig& r) {
             makeDemo(*r.pj); r.play(3 * 375);
             r.ui->keyDown(Key::Info); r.ui->layerDown(3); r.ui->layerUp(3); r.ui->keyUp(Key::Info);
             r.key(Key::Right);
             r.sv.now += 1500; r.ui->tick();
         }},
        // where a lane key writes, where it does not, and with a key held
        {"rec_writes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.sv.now += 1500; r.ui->tick(); }},
        {"rec_not_here", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.key(Key::File); r.sv.now += 1500; r.ui->tick(); }},
        {"rec_held_key", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.sv.now += 1500; r.ui->tick(); r.ui->keyDown(Key::Mute); r.sv.now += 300; r.ui->tick(); }},
        {"next_lanes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}); }},
        {"card_home", [](Rig& r) {   // LEVEL and REVERB are not where the song has them: each shows where that is
             makeDemo(*r.pj);
             r.tp.cards.land(*r.pj, cardId("D10"), CardCtx{0, 0, nullptr});
             r.key(viewOf(Place::Mix).key);
         }},
        {"card_mutes", [](Rig& r) {
             makeDemo(*r.pj);
             r.pj->sounds[1].mute = 1;
             for (const CardDef& d : kDeck)
                 for (int i = 0; i < d.nFx; ++i) if (d.fx(i).what == CardDo::Mute && d.fx(i).target == CardTarget::AllButHighest) r.pj->hand[0] = d.id;
             r.play(8);
             r.ui->keyDown(Key::Glob);
             r.ui->layerDown(0); r.ui->layerUp(0);
             r.ui->keyUp(Key::Glob);
             r.play(1000);   // (past the bar line)
         }},
        {"wait_mix", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); r.play(3 * 375 + 60); r.muteKeys({1, 3, 9}); }},
        {"wait_cards", [](Rig& r) {
             handDeal(r);
             r.ui->keyDown(Key::Glob);
             r.ui->layerDown(1); r.ui->layerUp(1);
             r.play(3 * 375);
             r.ui->layerDown(2); r.ui->layerUp(2);
             r.ui->layerDown(1); r.ui->layerUp(1);
         }},
        // strip_live is on a page that is none of theirs: two cards, one part burnt down, lane 2 thrown into A and lane 5 into B, FILL held
        {"strip_live", [](Rig& r) {
             makeDemo(*r.pj); handDeal(r);
             r.ui->keyDown(Key::Glob);
             for (int l : {1, 2}) { r.ui->layerDown(l); r.ui->layerUp(l); }
             r.ui->keyUp(Key::Glob);
             r.ui->keyDown(Key::ModK);
             for (int k = 0; k < 2; ++k) { r.ui->layerDown(1); r.ui->layerUp(1); }   // twice: it stays
             for (int k = 0; k < 2; ++k) { r.ui->layerDown(4); r.ui->layerUp(4); }
             r.ui->keyUp(Key::ModK);
             r.play(200);
             r.stepNext();
             r.ui->keyDown(Key::Fill);
             r.play(1100);
         }},
        {"fill_held", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.ui->keyDown(Key::Fill); r.play(330); }},
        {"temp_held", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.ui->keyDown(Key::StepK); r.sv.now += 400; r.ui->tick(); for (int i = 0; i < 12; ++i) r.ui->turn(5, -3); }},
        // until the first frame (gfx::drawSplash): no stone lit yet; all lit, a waning gibbous; a new moon
        {"mark", [](Rig&) {}},
        {"mark_ready", [](Rig&) {}},
        {"mark_new_moon", [](Rig&) {}},
        {"mark_nocard", [](Rig&) {}},
        // nine dots and MIX: gold, the eight knobs are for everything (Last: the cats remember where they looked, and
        // the pages after MIX were drawn without this one)
        {"mix_everything", [](Rig& r) { makeDemo(*r.pj); r.shiftKey(Key::Mixer); r.sv.now += 300; r.ui->tick(); }},
        };
        // every engine that has a scene, 80 ms into a hit
        for (int i = 0; i < engines::count(); ++i) {
            const core::UnitId id = engines::at(i)->id;
            int n = 0;
            const engines::PageDef* pages = enginePages(id, &n);
            for (int p = 0; p < n; ++p)
                if (pages[p].group == engines::Group::Body && gfx::hasScene(id, pages[p])) {
                    all.push_back({lowered(engines::at(i)->name) + "_body_play", [id](Rig& r) {
                                       r.engine(id, Key::Flt2, 0);
                                       r.struckLane(3, 80);
                                   }});
                    break;   // PRISM's AMP has its own state
                }
        }
        all.push_back(
            {"live_hears", [](Rig& r) {   // a string plucked on every beat, a little flat, a picture every 33 ms
                 constexpr int kRate = 48000, kBlock = 32;
                 static audio::Strip strip;
                 static std::vector<int16_t> own(audio::Strip::kOwn), ring(20 * kRate);
                 alignas(8) static uint8_t arena[gfx::kFrameArenaBytes];
                 gfx::Canvas cv(arena, sizeof(arena));
                 strip.init(own.data(), kRate);
                 strip.lend(ring.data(), (uint32_t)ring.size());
                 r.sv.heard = &strip;
                 r.engine(core::unit::Live, Key::Flt1, 0);
                 for (int i = 0; i < 16; i += 4) setStepOn(r.st(3, i), true);
                 r.tp.playing = 1;
                 const double beat = kRate * 60.0 / r.pj->bpm, bar = 4 * beat;
                 double at = 0;
                 for (int f = 0; at < 1.7 * bar; ++f) {
                     for (const double to = f * 0.033 * kRate; at < to; at += kBlock) {
                         float x[kBlock];
                         for (int i = 0; i < kBlock; ++i)
                             x[i] = 0.7f * expf((float)(fmod(at + i, beat) / beat) * -2.0f) *
                                 sinf((float)fmod((at + i) * 6.2831853 * 219 / kRate, 6.2831853));
                         BarNow now;
                         now.playing = true, now.at = fmod(at, bar) < kBlock ? 0 : -1, now.bar = (int)(at / bar);
                         strip.block(x, kBlock, now, 0);
                     }
                     const int step = (int)(at / beat * cap::kStepsPerBeat);
                     r.tp.gstep = step;
                     r.tp.shownStep = (int16_t)step;
                     r.tp.pstep = (uint16_t)step;
                     r.sv.now += 33;
                     r.ui->tick();
                     gfx::drawScreen(cv, *r.ui);
                 }
             }});
        all.push_back({"fx_waits", [](Rig& r) {   // LEVEL turned while HARMONY is OFF
                           r.holds(4, 0, core::unit::LaneVoiceTune);
                           r.ui->layerDown(4);
                           r.ui->layerUp(4);
                           r.key(Key::ModK);
                           r.sv.now += 2000;
                           r.ui->tick();
                           r.ui->turn(5, 1);
                       }});
        all.push_back({"fx_voice_tune", [](Rig& r) {   // three quarters of a bar sung, a picture every 33 ms
                           alignas(8) static uint8_t arena[gfx::kFrameArenaBytes];
                           gfx::Canvas cv(arena, sizeof(arena));
                           constexpr float kNote = 1.0f / 128.0f;
                           static constexpr int8_t kSung[16] = {60, 60, 60, 64, 64, 0, 62, 62, 62, 62, 0, 67, 67};
                           const int stepMs = 15000 / r.pj->bpm;
                           r.pj->scale = 1;
                           r.holds(3, 0, core::unit::LaneVoiceTune);
                           r.sound(3).slots.rec[0].v[5] = 1;   // HARMONY
                           r.ui->layerDown(3);
                           r.ui->layerUp(3);
                           r.key(Key::ModK);
                           r.tp.playing = 1;
                           for (int f = 0; f * 33 < 13 * stepMs; ++f) {
                               const int step = f * 33 / stepMs, into = f * 33 % stepMs, to = kSung[step];
                               r.sv.levelsNow = {};
                               if (to) {
                                   const float off = 0.3f * sinf((float)into * 0.03f) - 0.3f;
                                   r.sv.levelsNow[fx::lane::kTuneHeard] = ((float)to + off) * kNote;
                                   r.sv.levelsNow[fx::lane::kTuneLead] = r.sv.levelsNow[fx::lane::kTuneTo] =
                                       (float)to * kNote;
                                   r.sv.levelsNow[fx::lane::kTuneOther] = (float)(to == 62 ? 67 : to + 4) * kNote;
                                   r.sv.levelsNow[fx::lane::kTuneLoud] = 0.2f;
                                   r.sv.levelsNow[fx::lane::kTuneMay] = 0xab5 / 4096.0f;
                               }
                               r.tp.gstep = step;
                               r.tp.shownStep = (int16_t)step;
                               r.tp.pstep = (uint16_t)step;
                               r.sv.now += 33;
                               r.ui->tick();
                               gfx::drawScreen(cv, *r.ui);
                           }
                       }});
        for (const bool rec : {false, true})   // a cable whose two sides cancel out
            all.push_back({rec ? "rec_cancels" : "live_cancels", [rec](Rig& r) {
                               static audio::Strip strip;
                               static std::vector<int16_t> own(audio::Strip::kOwn);
                               strip.init(own.data(), 48000);
                               strip.cancel(true);
                               r.sv.heard = &strip;
                               r.sv.recOn = true;
                               r.engine(core::unit::Live, Key::Flt1, 0);
                               if (rec) r.shiftKey(Key::Rec);
                           }});
        for (const bool body : {false, true})   // HEARS names another LIVE lane
            all.push_back({body ? "live_deaf_body" : "live_deaf", [body](Rig& r) {
                               static audio::Strip strip;
                               static std::vector<int16_t> own(audio::Strip::kOwn);
                               strip.init(own.data(), 48000);
                               r.sv.heard = &strip;
                               makeSound(r.pj->sounds[1], core::unit::Live, engines::paramsOf);
                               r.pj->hears = 2;
                               r.engine(core::unit::Live, body ? Key::Flt2 : Key::Flt1, 0);
                           }});
        all.push_back({"sampler_sample_play", [](Rig& r) {
                           r.ui->layerDown(8);
                           r.ui->layerUp(8);
                           r.soundPage(PG_SMP);
                           r.struckLane(8, 80);
                       }});
        all.push_back({"sampler_loop_in", [](Rig& r) {   // what comes before LOOP IN plays once
                           r.ui->layerDown(8);
                           r.ui->layerUp(8);
                           r.page(8, lanePageIndex(PG_SMP))[3] = 2;
                           r.page(8, lanePageIndex(PG_LOOP))[LP_XFADE] = 18;
                           r.page(8, lanePageIndex(PG_LOOP))[LP_IN] = 50;
                           r.soundPage(PG_LOOP);
                           r.struckLane(8, 80);
                       }});
        all.push_back({"sampler_filter_play", [](Rig& r) {
                           r.ui->layerDown(8);
                           r.ui->layerUp(8);
                           r.soundPage(PG_SFLT);
                           r.page(8, lanePageIndex(PG_SFLT))[1] = 70;
                           r.page(8, lanePageIndex(PG_SFLT))[4] = 60;
                           r.struckLane(8, 60);
                       }});
        all.push_back({"sampler_amp_waits", [](Rig& r) {   // a one-shot plays out: RELEASE is dim, and says so
                           r.ui->layerDown(8);
                           r.ui->layerUp(8);
                           r.soundPage(PG_SAMP);
                           r.page(8, lanePageIndex(PG_SMP))[3] = 0;
                           r.ui->turn(r.ui->placeOfKnob(3), 1);
                       }});
        // 5 is struck, as the short one (3) lets go. Then on CHORD, and an arpeggio
        all.push_back({"step_slide", [](Rig& r) {
                           slideLine(r);
                           r.stepNext();
                       }});
        all.push_back({"notes_slide", [](Rig& r) {
                           slideLine(r);
                           r.key(Key::Osc2);
                           r.key(Key::Right);
                       }});
        all.push_back({"notes_arp", [](Rig& r) {
                           slideLine(r);
                           Arp& a = r.lane(0).arp;
                           a.mode = 3;
                           a.rate = 3;
                           a.oct = 2;
                           a.gate = 100;
                           r.key(Key::Osc2);
                       }});
        // chord tones, at the distance they sound in the Ground's first chord
        all.push_back({"step_chord_lane", [](Rig& r) {
                           slideLine(r);
                           r.lane(0).pitch = (uint8_t)Follow::Chord;
                           const int tone[] = {0, 4, 7, 0, 3, 0, 2, 2};
                           for (int i = 0; i < 8; ++i) r.setNotch(0, i, tone[i]);   // the page's steps
                           r.stepNext();
                       }});
        // last, because it leaves a preset on the list: a sound saved, then saved over (asked twice)
        all.push_back({"save-replace", [](Rig& r) {
                           if (presetExists(kPresetFirstUser)) {   // from this state, drawn before
                               char file[kPresetFileMax + 1];
                               presetFileNameFor(kPresetFirstUser, presetName(kPresetFirstUser), file);
                               shippedPresets().removeFile(file);
                               presetsOpen(shippedPresets());
                           }
                           r.key(Key::PartK);
                           int row = 0;
                           for (int i = 0; i < r.ui->browseCount(); ++i)
                               if (r.ui->browseItem(i) == 12) row = i;
                           while (r.ui->browseIdx() < row) r.key(Key::Right);
                           r.key(Key::Ok);
                           r.key(Key::Flt1);
                           r.heldKey(Key::Add);
                           r.sv.now += 400;   // sooner, it is the press that opened the page
                           r.key(Key::Ok);
                           r.heldKey(Key::Add);
                           r.sv.now += 400;
                           r.ui->turn(3, 1);
                           r.key(Key::Ok);
                       }});
        // YOURS: that one, and a sampler lane's sample
        all.push_back({"browse-yours", [](Rig& r) {
                           strcpy(r.pj->name, "PAPER TRAM");
                           r.ui->layerDown(7);
                           r.ui->layerUp(7);
                           r.key(Key::Flt1);
                           r.heldKey(Key::Add);
                           r.sv.now += 400;
                           r.key(Key::Ok);
                           r.key(Key::PartK);
                           for (int i = 0; i < 40 && !r.ui->browse().yours(); ++i) r.ui->turn(0, -1);
                           r.sv.now += 5000;
                           r.ui->tick();
                       }});
        all.push_back({"movers_lane_loud", [](Rig& r) {
                           fourMovers(r);
                           Mover& m = r.sound(0).movers[0];
                           m.source = MSRC_LOUD + 1;
                           m.target = MTGT_FILTER;
                           m.rate = 96;
                           m.fade = 0;
                           setSource(r.lane(1), SRC_STEPS);
                           r.lane(1).len = 16;
                           for (const int at : {0, 4, 7, 12}) setStepOn(stepAt(r.pj->grounds[r.tp.pat], 1, at), true);
                           r.key(Key::Amp);
                           r.ui->turn(0, 1);
                           r.key(Key::Right);
                           playMovers(r, 5 * 375);
                       }});
        // CABLES with KNOBS held: what the instrument keeps for itself, the headphones turned down
        all.push_back({"cables_own", [](Rig& r) {
                           makeDemo(*r.pj);
                           r.sv.dims = true;
                           r.sv.light.phones = -12;
                           r.shiftKey(Key::File);
                           r.ui->keyDown(Key::Spare);
                           r.rests();
                       }});
        all.push_back({"modal_amp_body_play", [](Rig& r) {   // the note runs through its envelope
                           r.engine(core::unit::Modal, Key::Flt2, 1);
                           auto& p = r.sound(3).params;
                           p[engines::modal::DECAY] = 1600;
                           p[engines::modal::ATTACK] = 90;
                           p[engines::modal::SUSTAIN] = 600;
                           p[engines::modal::RELEASE] = 900;
                           r.struckLane(3, 160);
                       }});
        // last, as a state's place is the seed of its walk (test_text_fit.cpp)
        all.push_back({"browse-files-hand", [](Rig& r) {   // the next row is loud to the top of its picture
                           filesPage(r);
                           r.key(Key::Right);
                           filesTick(r, 20);
                           r.markedKey(Key::Copy);
                           r.key(Key::Left);
                           filesTick(r, 20);
                           filesHeard(r);
                       }});
        all.push_back({"browse-files-trial", [](Rig& r) {
                           r.pj->sounds[r.ui->part()].engine = core::unit::Sampler;
                           r.pj->sounds[r.ui->part()].params[0] = 1;
                           r.play(400);
                           filesPage(r);
                       }});
        all.push_back({"browse-sample-trial", [](Rig& r) {
                           r.card();
                           r.pj->sounds[r.ui->part()].engine = core::unit::Sampler;
                           r.pj->sounds[r.ui->part()].params[0] = 1;
                           r.play(400);
                           r.key(Key::PartK);
                           r.key(Key::Right);
                           r.sv.now += 400;
                           r.ui->tick();
                       }});
        return all;
    }();
    return states;
}

// Through the strip rasteriser the board uses, as RGB565 (gfx::kWidth x gfx::kHeight). Returns the display list's bytes
// (SIZE_MAX: it overflowed). The caller must have run shippedPresets(). `cuts`, when given, gets how many texts were
// cut with an ellipsis.
inline size_t renderScreen(const std::string& name, const ScreenSetup& setup, std::vector<uint16_t>& fb,
                           int* cuts = nullptr) {
    static uint8_t arena[192 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    fb.assign((size_t)gfx::kWidth * gfx::kHeight, 0);
    Rig r;
    setup(r);
    // past the toasts the setup raised. Not where the toast is the picture (toast, the picker's), nor where a hit's age
    // is (HOME lit, PRISM's and the struck engines' faces), nor the turned knob's word (fx_waits, sampler_amp_waits)
    if (name.rfind("picker", 0) != 0 && name != "play_lit" && name != "colour_hit" && name != "mix_duck" &&
        name != "browse-trial" && name != "mix_delay_echo" && name.rfind("prism", 0) != 0 &&
        name.rfind("_body_play") == std::string::npos && name != "live_hears" && name != "fx_waits" &&
        name != "sampler_amp_waits")
        r.sv.now += 1500;
    if (name == "toast") r.ui->say(Toast::LaneMuted, 1);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    // before the card, or none
    if (name.rfind("mark", 0) == 0) gfx::setSplashScenery(name == "mark_nocard" ? nullptr : splashScenery());
    // the board gives no memory after start-up: what a page needs, the Canvas must have taken
    const HeapSealed sealed;
    if (name == "mark") gfx::drawSplash(cv, gfx::SplashState{});
    else if (name == "mark_ready") gfx::drawSplash(cv, gfx::SplashState{200, gfx::splash::kStoneCount});
    else if (name == "mark_new_moon") gfx::drawSplash(cv, gfx::SplashState{0, 3});
    else if (name == "mark_nocard") gfx::drawSplash(cv, gfx::SplashState{72, 2});
    else gfx::drawScreen(cv, *r.ui);
    for (int y = 0; y < gfx::kHeight; y += 20) {   // strip by strip, as on the board
        const int rows = gfx::kHeight - y < 20 ? gfx::kHeight - y : 20;
        cv.raster(strip, y, rows);
        memcpy(&fb[(size_t)y * gfx::kWidth], strip, sizeof(uint16_t) * gfx::kWidth * rows);
    }
    if (cuts) *cuts = cv.cuts();
    return cv.overflowed() ? (size_t)-1 : cv.used();
}
