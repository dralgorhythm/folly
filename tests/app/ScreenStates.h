#pragma once
// The screens the firmware draws on the host, each reached through the UI the way the panel reaches it. Shared by render_screens (PPM files to look
// at) and screens_golden_test (the committed reference images). A state is a name and a function that drives a fresh Rig into it.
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
#include "app/WaveLib.h"
#include "engines/Bow.h"
#include "engines/ColourParams.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "fx/lane/LaneFx.h"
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
#include "worlds/Registry.h"
#include "app/Toasts.h"
#include "app/Deck.h"

using namespace app;
namespace px = engines::prism;

// A unit's name as the test files spell it: "Drum" is drum
inline std::string lowered(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

// The backdrops the card holds, preloaded for the host (V01's baked test files, tests/board/backdrops): the worlds' and the engines' scenes draw
// over them. Each is named as its world or engine is, so a new one is only a file there. A build with a staged page has its
// pictures too (content/art), as its card does.
inline const gfx::BackdropShelf& testBackdrops() {
    static gfx::BackdropShelf shelf;
    static std::vector<uint8_t> bytes[cap::kBackdrops];
    static bool loaded = false;
    if (loaded) return shelf;
    loaded = true;
    const std::string here = __FILE__, tests = here.substr(0, here.rfind('/')) + "/../", dir = tests + "board/backdrops/";
    const auto add = [&](const std::string& path, core::UnitId id) {
        if (id == core::kNoUnit || shelf.count == cap::kBackdrops) { printf("backdrop %s: no unit of that name, or the shelf is full\n", path.c_str()); exit(1); }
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
    std::sort(names.begin(), names.end());   // (a folder's own order differs from machine to machine)
    for (const std::string& name : names) add(dir + name + ".nbd", pictureNamed(name));
    struct Staged { const char* name; bool on, cast = true; };
    static const Staged kStaged[] = {
        {"evening", true}, {"porch", true}, {"finds_beach", true}, {"finds_village", true},
        {"finds_woods", true}, {"finds_lake", true},
    };
    for (const Staged& p : kStaged)
        for (const std::string& name : {std::string(p.name), std::string(p.name) + "_cast"}) {
            const std::string path = tests + "../content/art/" + name + ".nbd";
            if (p.on && (p.cast || name == p.name) && !add(path, pictureNamed(name))) { printf("%s is not a stored picture\n", path.c_str()); exit(1); }
        }
    return shelf;
}

// The start-up picture's scenery, as the card holds it (MY FOLLY/BD/SPLASH.NBD; tools/art/splash.py writes content/art/splash.nbd)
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

// makeDemo, built once: a sweep deals it thousands of times
inline void dealDemo(Project& pj) {
    static const std::unique_ptr<const Project> demo([] { Project* p = new Project; makeDemo(*p); return p; }());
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
        static const std::unique_ptr<const Project> fresh([] { Project* p = new Project; makeDefaultProject(*p); return p; }());   // (built once, as the samples below)
        *pj = *fresh;
        static std::vector<int16_t> store(kFactoryFrames);   // (the same frames for every Rig, and read only: built once)
        static const SampleLib* factory = [] { SampleLib* l = new SampleLib; buildFactorySamples(*l, store.data(), store.size()); return l; }();
        *lib = *factory;
        ui = new Ui(*pj, tp, *lib, sv);
        views::setBackdrops(&testBackdrops());
    }
    ~Rig() { delete ui; delete seq; delete lib; delete pj; }   // (a sweep makes thousands of them)
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;
    // The worlds playing (U04): a real sequencer under the Ui, so the WORLD page's copy is the slots' own. `blocks` audio blocks of 128 frames at 48 kHz
    QuietSink sink;
    Sequencer* seq = nullptr;
    HitRing ring;
    void play(int blocks, int frames = 128) {
        if (!seq) { seq = new Sequencer(*pj, tp, sink); seq->setSampleRate(48000); seq->setHitRing(&ring); sv.ring = &ring; sv.seq = seq; }
        if (!tp.playing) key(Key::Play);
        for (int b = 0; b < blocks; ++b) { seq->process(frames, sv.now); if ((b + 1) * frames % 1024 == 0) { sv.now += 21; ui->tick(); } }
    }
    // Starter `key` (C03) dealt with its kit, played `blocks` (0: not started), its world on the page from lane `lane` (one that taps slot A)
    void starter(const char* key, int lane, int blocks) {
        dealStarter(*pj, cardId(key), 0, true);
        ui->layerDown(lane); ui->layerUp(lane);
        if (blocks > 0) play(blocks);
        this->key(Key::Osc1);
    }
    // Role scroll (app/HotSet.h): Starter `key` dealt with its kit, lane `lane` given role `role` and the built-in presets `ids` as its alternates
    // (built from flash, so the picture needs no card), BROWSE turned to ALTERNATES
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
        ui->layerDown(lane); ui->layerUp(lane);
        this->key(Key::PartK);
        for (int i = 0; i < 30 && !ui->browseAlts(); ++i) ui->turn(0, -1);
    }
    // lane 4 on PRISM's default patch with these values over it, opened on a sound key's face
    void prism(Key k, int face, std::initializer_list<std::pair<int, int>> values) {
        makeSound(sound(3), core::unit::Prism, engines::paramsOf);
        for (const auto& [p, v] : values) sound(3).params[p] = (int16_t)v;
        ui->layerDown(3); ui->layerUp(3);
        key(k);
        for (int i = 0; i < face; ++i) key(Key::Right);
        sv.now += 1500;   // past the page name's toast
    }
    // lane 4 on an engine at its defaults, opened on a sound key's face
    void engine(core::UnitId id, Key k, int face) {
        makeSound(sound(3), id, engines::paramsOf);
        ui->layerDown(3); ui->layerUp(3);
        key(k);
        for (int i = 0; i < face; ++i) key(Key::Right);
        sv.now += 1500;   // past the page name's toast
    }
    // playing, `ms` after lane `lane` sounded
    void struckLane(int lane, uint32_t ms) { tp.playing = 1; tp.hitAtMs[lane] = sv.now; sv.now += ms; }
    void key(Key k) { ui->keyDown(k); ui->keyUp(k); }
    void rests() { for (int i = 0; i < 20; ++i) { sv.now += 33; ui->tick(); } }   // the hand: what waits for it lands, and is there
    void muteKeys(std::initializer_list<int> lanes) {   // left M held, these lanes tapped
        ui->keyDown(Key::Mute); sv.now += 300; ui->tick();
        for (int l : lanes) { ui->layerDown(l); ui->layerUp(l); }
        ui->keyUp(Key::Mute);
    }
    void markedKey(Key verb) { ui->keyDown(verb); key(Key::Ok); ui->keyUp(verb); }   // C, P or the small ring held, and three bars: on what the page marks
    void shiftKey(Key k) { ui->keyDown(Key::Shift); key(k); ui->keyUp(Key::Shift); }
    // the keys as the states were first written: STEP's key cycled its faces (STEPS, CHORD, TRACKER), a sound key opened its page
    void mixPage(int page) {   // by its keys: the page's own, nine dots with it for everything's half, then the arrows
        const MixPages::Run run = MixPages::runOf(page);
        if (ui->mode() != Mode::Mixer || ui->mixPages().run().first != run.first) { const Key k = viewOf(run.key).key; if (page >= MixPages::Filter) shiftKey(k); else key(k); }
        while (ui->mixPages().page() != page) key(Key::Right);
        rests();
    }   // (and it has slid in)
    // From HOME, the page of a key: its own faces, then those of everything's half of it (nine dots and the key). False: it has no such face
    bool openFace(const ViewRow& row, int face) {
        ui->debugFirstPages();
        if (row.place != Place::Home) key(row.key);
        if (face >= ui->faces()) {
            if ((face -= ui->faces()) >= wholeFacesOf(row.place)) return false;
            shiftKey(wholeKey(row));
        }
        while (face-- > 0) nextFace();
        return true;
    }
    // Lane `lane` holds an effect in `place` of its FX page, as choosing it there leaves it: on its first preset
    void holds(int lane, int place, core::UnitId effect) {
        const fx::lane::EffectDesc& d = *fx::lane::find(effect);
        fx::lane::Settings& s = pj->sounds[lane].slots;
        fx::lane::Record& to = s.rec[s.places()[place]];
        to.effect = effect;
        fx::lane::defaults(d, to.v);
        if (d.nPresets) memcpy(to.v, d.presets[0].v, sizeof(int16_t) * d.nParams);
    }
    void stepNext() { shiftKey(Key::Sub); }   // STEPS, and the lane keys its steps
    void nextFace() { if (ui->place() == Place::Info) shiftKey(Key::Right); else key(Key::Right); }   // the arrows move a page's faces, and on INFO they walk HARMONY: nine dots with them
    void soundPage(int pg) {
        const Place p = placeOfSoundPage(pg, ui->project().sounds[ui->sel()].engine);
        if (p == Place::Count) return;
        if (ui->place() != p) key(viewOf(p).key);
        for (int i = 0; i < kFacesPerKey && ui->page() != pg; ++i) key(Key::Right);
    }
    // the model as the states poke it (v10): a lane's head and steps on the Ground on show, a step's locks in its pool, a lane's sound
    LaneHead& lane(int i) { return pj->grounds[tp.pat].lanes[i]; }
    StepCore& st(int l, int i) { return stepAt(pj->grounds[tp.pat], l, i); }
    // A step's note as the position its lane counts, read and written (app/Spelling.h): a test sets the lane's ROOT and PITCH before its notes
    int notch(int l, int i) { return stepNotch(*pj, pj->grounds[tp.pat], l, st(l, i)); }
    void setNotch(int l, int i, int n) { setStepNotch(*pj, pj->grounds[tp.pat], l, i, n); }
    // Lane l counts its notes another way, each on the position it had: the lane a state wants, made from one written on another PITCH (turning
    // the knob alone keeps what each note sounds, and so moves its position)
    void pitchOf(int l, Follow f) {
        int was[cap::kMaxSteps];
        for (int i = 0; i < cap::kMaxSteps; ++i) was[i] = notch(l, i);
        lane(l).pitch = (uint8_t)f;
        for (int i = 0; i < cap::kMaxSteps; ++i) if (stepOn(st(l, i)) || lens::tagged(stepMarks(st(l, i)))) setNotch(l, i, was[i]);
    }
    void lock(int l, int i, int key, int v) { setLock(pj->grounds[tp.pat], stepPos(l, i), (uint8_t)key, (int16_t)v); }
    void chord(int l, int i, int c) { lock(l, i, lockKeyOfStep(LS_CHORD), c); }
    Sound& sound(int i) { return pj->sounds[i]; }
    int16_t* page(int s, int pg) { return pj->sounds[s].params + pg * kParamsPerPage; }   // CATHODE's page pg (a sampler: its lane page index)
    static constexpr int kSmpKey = 0;                                                     // a sampler's SAMPLE: the sound's value and a step's lock
    // a stock card's samples, on lane 8 (the sample browser's shots)
    std::deque<std::string> paths;
    void card() { fillCard(*lib, paths); ui->layerDown(7); ui->layerUp(7); }
    void folder(int enc, int n) { ui->keyDown(Key::Spare); for (int i = 0; i < n; ++i) ui->turn(enc, 1); }   // (the knob key stays down)
    void pick(int enc, int n) { ui->keyUp(Key::Spare); for (int i = 0; i < n; ++i) ui->turn(enc, 1); }
};
// OWLS hears the demo's kick, and four lanes are an owl each; the page is that of the first
inline void owlsAt(Rig& r, int preset) {
    makeDemo(*r.pj);
    WorldSetup& w = r.pj->grounds[0].worlds[0];
    w = WorldSetup{};
    w.type = core::unit::Owls;
    memcpy(w.knobs, worlds::owls::kPreset[preset].knobs, sizeof w.knobs);
    constexpr int kFirstOwl = 4;   // the lane that plays BARN
    for (int i = 0; i < worlds::owls::kChannels; ++i) {
        r.lane(kFirstOwl + i).over = 1;
        r.lane(kFirstOwl + i).world = 0;
        r.lane(kFirstOwl + i).channel = (uint8_t)i;
    }
    r.ui->layerDown(kFirstOwl); r.ui->layerUp(kFirstOwl);
    r.key(Key::Osc1);
}
// Lane 1 plays factory phrase `id` (the phrase states): kept in the project, the lane on it, as STEPS' PHRASE knob leaves it
inline void phraseLane(Rig& r, uint16_t id) {
    for (int i = 0; i < factoryPhraseCount(); ++i) {
        Phrase ph;
        if (!factoryPhrase(i, ph) || ph.id != id) continue;
        setSource(r.pj->grounds[r.tp.pat].lanes[0], SRC_PHRASE);
        r.ui->takePhrase(0, ph);
    }
}

// SHIFT is down: the panel map comes, a part a frame
inline void shiftMapUp(Rig& r) {
    r.sv.now += 400;
    for (int i = 0; i < kShiftMapParts; ++i) { r.ui->tick(); r.sv.now += 40; }
}

// the demo's hand plus two more, a Where card and a Starter (which only the DECK page plays), on lane keys 1-5
inline void handDeal(Rig& r) {
    static constexpr const char* kKeys[] = {"M01", "D01", "M13", "M02", "S04"};
    for (int i = 0; i < (int)(sizeof kKeys / sizeof kKeys[0]); ++i) r.pj->hand[i] = app::cardId(kKeys[i]);
}

// a two-bar loop mixed from the built-in drums, cut by the firmware's own slicer at its attacks
inline void setupSlice(Rig& r) {
    const int kick = r.lib->find("@Kick 808"), snare = r.lib->find("@Snare Crack"), hat = r.lib->find("@Hat Closed");
    const SampleItem kItem = r.lib->items[kick < 0 ? 0 : kick], sItem = r.lib->items[snare < 0 ? 1 : snare], hItem = r.lib->items[hat < 0 ? 2 : hat];
    const uint32_t rate = kItem.rate, stepLen = rate / 8, n = stepLen * 32;   // 120 BPM: an eighth of a second a step
    static std::vector<int16_t> loop;
    loop.assign(n, 0);
    auto hit = [&](const SampleItem& it, uint32_t at, float gain) { for (uint32_t i = 0; i < it.length && at + i < n; ++i) loop[at + i] = (int16_t)(loop[at + i] + it.data[i] * gain); };
    static const char* const kPattern = "K.h.S.h.K.hKS.h.K.h.S.hhK.hKS.hS";
    for (uint32_t s = 0; s < 32; ++s) { const char c = kPattern[s]; if (c == 'K') hit(kItem, s * stepLen, 0.8f); else if (c == 'S') hit(sItem, s * stepLen, 0.7f); else if (c == 'h') hit(hItem, s * stepLen, 0.35f); }
    SampleItem& it = r.lib->items[r.lib->count];
    it = kItem;
    snprintf(it.name, sizeof(it.name), "Drum Loop");
    it.length = n; it.data = loop.data();
    const int index = r.lib->count++;
    r.ui->layerDown(7); r.ui->layerUp(7);
    r.sound(7).params[Rig::kSmpKey] = (int16_t)index;
    r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SLC : PG_OSC2);
    r.ui->turn(0, 2);        // MODE: SYNC
    r.sv.now += 200; r.ui->tick();
}

using ScreenSetup = std::function<void(Rig&)>;
inline void homeRings(Rig& r, int16_t amount, bool muted) {   // HOME, on lane 2: FILTER half way down, and RESO and REVERB at one amount; DELAY's echoes stand on the tails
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
    for (int li = 0; li < 3; ++li) { setSource(r.lane(li), SRC_STEPS); r.lane(li).len = 16; }   // count-ok: one of each rate
    setStepRate(r.lane(0), PR_HALF);
    setStepRate(r.lane(1), PR_DOUBLE);
    r.play(24 * 125 + 60);
}
using ScreenStateList = std::vector<std::pair<std::string, ScreenSetup>>;

// the states of the mockup reference shots, then the ones the golden gate adds (every mode and sub-view)
// the demo's kick (DRUM) with PITCH on the bar and DECAY on velocity (one turned down), the points getting something now
inline void listenKick(Rig& r) {
    makeDemo(*r.pj);
    Sound& s = r.pj->sounds[0];
    s.movers[0] = moverOn(MSRC_ZERO, 0, 600);
    s.movers[1] = moverOn(MSRC_VEL, 1, -400, MFOL_PER_HIT);
    s.movers[3] = moverOn(moverWorld(0, 1), 3, 250, MFOL_PER_BAR);
    r.sv.listenNow[0] = 0.42f; r.sv.listenNow[1] = -0.31f; r.sv.listenNow[3] = 0.12f;
}
// MOD: the demo's kick with a mover of every kind the page draws, and what they give out as they play (the tests have no sound: the waves are worked out here)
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
    for (int k = 0; k < cap::kLaneFx; ++k) { s.slots.rec[k].effect = held[k]; fx::lane::defaults(*fx::lane::find(held[k]), s.slots.rec[k].v); }
    const uint8_t to[cap::kMovers] = {slotTarget(0, 2), slotTarget(0, 3), slotTarget(1, 3), slotTarget(2, 0)};   // CHORUS DEPTH and FDBK, AMP TREBLE, DELAY WET
    for (int i = 0; i < cap::kMovers; ++i) s.movers[i].target = to[i];
}
// The mix's four: a slow sweep, sides that open and close, the kick on the treble, ENERGY into the reverb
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
    for (int b = 0; b < blocks; b += 8) {   // count-ok: Rig::play's tick
        const float t = (float)b / 375.0f * 4.0f;   // count-ok: blocks a second, and sixteenths about as many as a kick needs
        for (int i = 0; i < cap::kMovers; ++i) {
            const float d = (float)m[i].depth * 0.001f, w = i < 2 ? sinf(6.2832f * t * 24.0f / (float)m[i].rate) : i == 2 ? sinf(t * 0.7f) : 0.8f;   // count-ok: a full circle; ticks a step
            r.sv.moverNows[i].out = m[i].target == MTGT_PITCH ? w * d * d : w * d;
        }
        r.play(8);   // count-ok: the same
    }
}
// Lane 1 plays a bass line with SLIDE at 60 ms: long notes that reach the next one, a short one, a pitch played twice, one step's own SLIDE
inline void slideLine(Rig& r) {
    LaneHead& h = r.lane(0);
    setSource(h, SRC_STEPS); h.len = 16;
    r.pj->sounds[0].colour[engines::colour::SLIDE] = 60;
    for (int i = 0; i < 16; ++i) setStepOn(r.st(0, i), false);
    struct { int at, note; float gate; int vel; } const line[] = {{0, 0, 1, 110}, {1, 12, 1, 100}, {2, 10, 0.5f, 90}, {4, 3, 2, 105}, {6, 15, 1, 115}, {7, 15, 1, 80}};
    for (const auto& n : line) { StepCore& s = r.st(0, n.at); r.setNotch(0, n.at, n.note); setStepOn(s, true); s.gate = gateOf((int)(n.gate * kGatePerStep)); s.vel = (uint8_t)n.vel; s.prob = 100; }
    r.lock(0, 6, kLockColour + engines::colour::SLIDE, 200);
}

inline const ScreenStateList& screenStates() {
    static const ScreenStateList states = [] {
        ScreenStateList all = {
        {"play", [](Rig&) {}},
        {"play_demo", [](Rig& r) { makeDemo(*r.pj); }},   // HOME on the demo: every lane names its sound (a preset's name; a sampler's sample)
        {"play_demo_on", [](Rig& r) { makeDemo(*r.pj); r.play(6 * 375); }},   // ... playing: the lanes the worlds play show their hits (B7)
        {"play_sel", [](Rig& r) {
             r.ui->layerDown(3); r.ui->layerUp(3);
             laneToSteps(r.pj->grounds[r.tp.pat], 3); setStepOn(r.st(3, 2), true); r.lock(3, 1, lockKey(PG_FLT1, 1), 90); r.chord(3, 4, 2); r.sound(1).mute = 1;
         }},
        {"keys_on", [](Rig& r) {   // KEYS on a sound page: the lane keys' notes stand where the lanes stood, one of them held (Bb minor: names of two letters)
            r.pj->key = 10; r.pj->scale = 2;
            r.key(Key::Grit);
            r.ui->keyDown(Key::Shift); r.key(Key::Osc2); r.ui->keyUp(Key::Shift);
            r.ui->layerDown(2);
        }},
        {"step1", [](Rig& r) {
             r.stepNext(); laneToSteps(r.pj->grounds[r.tp.pat], 0); setStepOn(r.st(0, 2), true); r.lock(0, 0, lockKey(PG_FLT1, 1), 90); r.chord(0, 4, 1);
             r.shiftKey(Key::Right); r.shiftKey(Key::Right);
         }},
        {"play_mixed", [](Rig& r) {   // HOME's blocks: LEVEL is their height, FILTER takes their top or their foot
             namespace col = engines::colour;
             const int16_t level[] = {0, -60, -120, -200, -300, 0, -60, -30, 0, -90}, filter[] = {0, 0, 0, 0, 0, -500, -800, 400, 700, -300};
             for (int i = 0; i < kSounds; ++i) { r.sound(i).colour[col::LEVEL] = level[i]; r.sound(i).colour[col::FILTER] = filter[i]; }
         }},
        {"play_lit", [](Rig& r) {   // HOME while it sounds: lanes 1, 4 and 8 just hit, 9 a moment ago; Energy at PEAK, a third of the bar gone
             r.tp.playing = 1; r.tp.shownStep = 5; r.tp.energy = EN_PEAK;
             r.sv.now += 1000;
             for (int li : {0, 3, 7}) r.tp.hitAtMs[li] = r.sv.now;
             r.tp.hitAtMs[8] = r.sv.now - 100;
             r.ui->tick();
         }},
        {"step_melody", [](Rig& r) {   // STEPS with a tune on it: notes up and down, loud and soft, long and short, one by chance, one a chord
             r.stepNext(); setSource(r.lane(0), SRC_STEPS);
             const int note[] = {0, 7, 12, 10, 3, 5, 15, 12}, vel[] = {120, 70, 100, 40, 127, 60, 110, 90}, gate[] = {28, 16, 56, 10, 30, 20, 90, 12};
             for (int i = 0; i < 8; ++i) if (i != 3 && i != 7) { StepCore& c = r.st(0, i); r.setNotch(0, i, note[i]); setStepOn(c, true); c.vel = (uint8_t)vel[i]; c.gate = (uint8_t)gate[i]; }
             r.st(0, 5).prob = 45; r.chord(0, 4, 2);
             r.shiftKey(Key::Right); r.shiftKey(Key::Right);
             r.tp.playing = 1; r.tp.shownStep = 4; r.ui->tick();
         }},
        {"step_when", [](Rig& r) {   // STEPS at Lift: early, late, ratchets, an ENERGY window, FILL only, one pass of four, a left-out one with a chance
             r.stepNext(); setSource(r.lane(0), SRC_STEPS);
             for (int i = 0; i < 8; ++i) { StepCore& c = r.st(0, i); r.setNotch(0, i, 3 + 5 * (i % 3)); setStepOn(c, true); c.gate = 20; }
             r.st(0, 0).micro = -9; r.st(0, 1).micro = 9; r.st(0, 2).energy = packEnergy(EN_BREAK, EN_PEAK, 4);
             r.st(0, 3).energy = packEnergy(EN_LIFT, EN_PEAK, 3); r.st(0, 4).energy = packEnergy(EN_BREAK, EN_GROUND, 1);
             r.st(0, 5).cond = COND_FILL; r.st(0, 6).cond = condAofB(1, 4); r.st(0, 7).cond = COND_NOT_FILL; r.st(0, 7).prob = 60;
             for (int i = 0; i < 3; ++i) r.shiftKey(Key::Right);
             r.tp.playing = 1; r.tp.energy = EN_LIFT; r.tp.shownStep = 2; r.ui->tick();
         }},
        {"step_unheard", [](Rig& r) {   // steps tapped on a lane that follows another: outlines, with what it plays in words
             setSource(r.lane(0), SRC_FOLLOW); r.lane(0).follow = 1;
             for (int i : {0, 3, 6, 10}) setStepOn(r.st(0, i), true);
             r.stepNext();
         }},
        {"play_unheard", [](Rig& r) {   // HOME: lane 1 follows lane 2 and lane 3 waits for a world, and both have steps of their own
             setSource(r.lane(0), SRC_FOLLOW); r.lane(0).follow = 1;
             r.lane(2).over = 1; r.lane(2).combine = COMB_WORLD;
             for (int l : {0, 2}) for (int i : {0, 3, 6, 10}) setStepOn(r.st(l, i), true);
         }},
        {"step_drum", [](Rig& r) {   // STEPS on a sampler lane: its hits at their pitches
             r.ui->layerDown(7); r.ui->layerUp(7); r.stepNext();
             laneToSteps(r.pj->grounds[r.tp.pat], 7); r.setNotch(7, 2, 5); setStepOn(r.st(7, 2), true); r.st(7, 2).vel = 50; r.setNotch(7, 4, -7);
         }},
        {"notes_picked", [](Rig& r) { r.key(Key::Osc2); r.chord(0, 0, 1); r.chord(0, 4, 8); r.lock(0, 4, lockKeyOfStep(LS_STRUM), 20); r.key(Key::Right); }},
        {"notes_root", [](Rig& r) {   // a chord step whose own CHORD lock makes the FM sound a chord: the lane plays its root, and the header says so
             app::v10::setEngine(*r.pj, 0, core::unit::Fm, engines::paramsOf);
             r.pj->sounds[0].params[engines::fm::CHORD] = engines::fm::kMin7;
             r.pj->sounds[0].voices = 4;
             r.key(Key::Osc2); r.chord(0, 0, 2); r.lock(0, 0, engines::fm::CHORD, engines::fm::kMin7); r.key(Key::Right);
         }},
        {"notes_drum", [](Rig& r) {
             r.ui->layerDown(7); r.ui->layerUp(7); r.key(Key::Osc2); for (int i = 0; i < 3; ++i) r.shiftKey(Key::Right);
             r.lock(7, 2, Rig::kSmpKey, 2);
         }},
        {"step_tabs", [](Rig& r) { r.stepNext(); r.pj->key = 9; r.pj->scale = 8; r.chord(0, 0, 10); }},
        {"flt1", [](Rig& r) { r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SFLT : PG_FLT1); }},
        {"amp", [](Rig& r) { r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SAMP : PG_AMP); }},
        {"osc1", [](Rig& r) { r.page(0, PG_OSC1)[2] = 80; r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); }},
        {"smp", [](Rig& r) { r.ui->layerDown(7); r.ui->layerUp(7); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); }},
        {"lock", [](Rig& r) {
             r.stepNext(); r.lock(0, 4, lockKey(PG_FLT1, 1), 100);
             r.ui->layerDown(4); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SFLT : PG_FLT1); r.ui->layerUp(4); r.sv.now += 2000;
         }},
        {"mix1", [](Rig& r) { r.key(Key::Mixer); }},
        {"mix_muted", [](Rig& r) {   // levels coming out, one lane panned with sends up, one muted
             r.key(Key::Mixer);
             for (int i = 0; i < kSounds; ++i) r.sv.laneNow[i] = i == 9 ? 0.0f : 0.5f / (float)(1 << i);
             r.pj->sounds[1].mute = 1; r.ui->turn(1, -30); r.ui->turn(2, 40); r.ui->turn(3, 15);
             r.sv.now += 5000; r.ui->tick(); }},
        {"mix_duck", [](Rig& r) {   // the kick struck 90 ms ago: the lanes that duck are on their way back up
             const int16_t duck[] = {0, 0, 200, 0, 0, 350, 600, 1000, 0, 0};
             for (int i = 0; i < kSounds; ++i) r.sound(i).colour[engines::colour::DUCK] = duck[i];
             r.key(Key::Mixer);
             r.struckLane(0, 90);
         }},
        {"mod_held", [](Rig& r) { r.ui->keyDown(Key::Amp); r.sv.now += 50; r.ui->tick(); }},   // MOD held: the pill says what a knob does
        {"mute_held", [](Rig& r) { r.ui->keyDown(Key::Mute); r.sv.now += 50; r.ui->tick(); }},   // M held: the pill says what the lane keys do
        {"rec_waits", [](Rig& r) { r.key(Key::Rec); r.sv.now += 5000; r.ui->tick(); }},   // REC tapped while stopped: the pill says what it waits for
        {"rec", [](Rig& r) { r.sv.recOn = true; r.shiftKey(Key::Rec); r.key(Key::Rec); static std::vector<int16_t> take(66150); for (size_t i = 0; i < take.size(); ++i) take[i] = (int16_t)(22000.0 * exp(-(double)(i % 22050) / 4000.0) * sin(i * 0.05)); r.sv.recNow.state = app::REC_TAKING; r.sv.recNow.data = take.data(); r.sv.recNow.frames = 66150; r.sv.recNow.peak = 0.5f; r.sv.now += 100; r.ui->tick(); }},
        {"rec_bars_wait", [](Rig& r) { makeDemo(*r.pj); r.sv.recOn = true; r.play(2 * 375); r.shiftKey(Key::Rec); r.sv.now += 100; r.ui->tick(); r.ui->turn(7, 1); r.key(Key::Rec); r.sv.now += 3000; r.ui->tick(); }},   // four bars: how long until they begin
        {"rec_bars", [](Rig& r) {   // two bars of the song, done, going round
            makeDemo(*r.pj); r.sv.recOn = true; r.play(2 * 375); r.shiftKey(Key::Rec); r.ui->turn(0, 1); r.sv.now += 100; r.ui->tick(); r.key(Key::Rec);
            static std::vector<int16_t> take(211680);
            for (size_t i = 0; i < take.size(); ++i) take[i] = (int16_t)((i / 26460 % 4 == 2 ? 24000.0 : 14000.0) * exp(-(double)(i % 26460) / 5000.0) * sin((double)i * 0.05));
            r.sv.recNow.state = app::REC_DONE; r.sv.recNow.data = take.data(); r.sv.recNow.frames = 211680; r.sv.recNow.playing = 130000; r.sv.recNow.peak = 0.5f; r.sv.now += 3000; r.ui->tick(); }},
        {"mix_hold", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); for (int l : {0, 2, 6}) r.ui->layerDown(l); for (int i = 0; i < 10; ++i) r.ui->turn(0, -2); }},   // three lane keys held, LEVEL turned: three faders move
        {"mix_master", [](Rig& r) {   // the whole mix: MAIN down, COMP half on, PUNCH swung right, WIDTH narrow
             makeDemo(*r.pj); r.key(Key::Mixer);
             r.pj->fx.comp[0] = 1; r.pj->fx.comp[6] = 90; r.pj->fx.punch[kPunchAmount] = 900; r.pj->fx.punch[kPunchWidth] = 40; }},
        {"mix_demo", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); }},   // no lane a world plays reads "silent" (B7)
        {"mix_names", [](Rig& r) {   // the longest words a sound's name has: each stays in its own lane's column
             makeDemo(*r.pj);
             const int16_t ids[] = {133, 137, 114, 26, 33, 113, 62, 105, 667, 630};
             for (int l = 0; l < kLanes; ++l) r.pj->sounds[l].preset = ids[l];
             r.key(Key::Mixer); }},
        {"browse", [](Rig& r) { r.key(Key::PartK); r.key(Key::Right); r.key(Key::Right); }},
        {"project", [](Rig& r) { r.pj->key = 9; r.pj->scale = 2; r.key(Key::File); }},   // MEMORY
        {"osc-bank", [](Rig& r) { waveSet().present[4] = true; r.ui->layerDown(0); r.ui->layerUp(0); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.page(r.ui->part(), PG_OSC1)[0] = (int16_t)(kBasicWaves + 4); r.page(r.ui->part(), PG_OSC1)[1] = 70; }},
        {"osc-bank-missing", [](Rig& r) { r.ui->layerDown(0); r.ui->layerUp(0); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.page(r.ui->part(), PG_OSC1)[0] = (int16_t)(kBasicWaves + 77); }},
        // FX: a lane's own effects, a page each (app/modes/SlotPages.h)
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
        {"fx_singer", [](Rig& r) { r.holds(0, 0, core::unit::LaneSinger); r.sv.levelsNow = {0.3f, 0.3f, 0.3f, 0.3f, 0.6f, 0.2f, 60.0f / 128.0f}; r.key(Key::ModK); }},   // the four, the vowel, the lane's own voice, a C
        {"fx_comb", [](Rig& r) { r.holds(0, 0, core::unit::LaneChorus); r.pj->sounds[0].slots.rec[0].v[fx::lane::MODEL] = 2; r.key(Key::ModK); }},
        {"fx_choosing", [](Rig& r) { r.key(Key::ModK); r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.sv.now += 1000; r.ui->tick(); }},   // an empty place, EFFECT turned once
        {"fx_preset", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(2, 1); }},
        {"fx_dark", [](Rig& r) { for (int l = 0; l < 2; ++l) r.holds(l + 1, 0, core::unit::LaneAmp); r.holds(0, 0, core::unit::LaneCrush); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(0, 1); r.sv.now += 1000; r.ui->tick(); r.sv.now += 1000; r.ui->tick(); }},   // no amp left
        {"fx_place", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.holds(0, 1, core::unit::LaneCrush); r.key(Key::ModK); r.key(Key::Spare); r.ui->turn(3, 1); }},
        {"fx_off", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.key(Key::ModK); r.shiftKey(Key::Ok); }},   // in this Ground
        {"fx_resting", [](Rig& r) { r.holds(0, 0, core::unit::LaneRoom); r.holds(0, 1, core::unit::LaneCrush); r.holds(0, 2, core::unit::LaneDelay); r.sv.restingNow[0] = 5; r.key(Key::ModK); }},   // the load control holds off the first and the last
        // the pages beside MIX, by the arrows (app/modes/MixPages.h)
        {"mix_filter", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Filter); r.ui->turn(1, 40); r.ui->turn(0, -30); }},
        {"mix_repeat", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.punch[kPunchModel] = 1; r.mixPage(MixPages::Filter); r.ui->turn(0, 30); }},
        {"mix_tape", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.punch[kPunchModel] = 2; r.mixPage(MixPages::Filter); r.ui->turn(0, -30); }},
        {"mix_scope", [](Rig& r) {   // two bars played, a picture every 33 ms: the land they left, and the wave
             static constexpr float kHits[] = {1.0f, 0.0f, 0.45f, 0.0f, 0.8f, 0.6f, 0.0f, 0.3f};   // one a beat
             makeDemo(*r.pj); r.key(Key::Down); r.mixPage(MixPages::Scope);
             alignas(8) static uint8_t arena[gfx::kFrameArenaBytes];
             gfx::Canvas cv(arena, sizeof(arena));
             const int stepMs = 15000 / bpmOf(*r.pj, 0);
             float rings = 0.0f;
             r.tp.playing = 1;
             for (int l = 0; l < cap::kLanes; ++l) r.tp.seat[l] = seatOf(r.pj->grounds[0].lanes[l]);   // (no sequencer here: the lanes are in their Worlds)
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
        {"fm_big_steps", [](Rig& r) { r.engine(core::unit::Fm, Key::Flt1, 0); r.ui->keyDown(Key::Spare); r.rests(); }},   // nothing behind: the pill and the bars say big steps before a turn
        // HOME's FILTER with its RESO, and REVERB, on the lane picked: half, full, and full on a muted lane
        {"home_rings_half", [](Rig& r) { homeRings(r, 500, false); }},
        {"home_rings", [](Rig& r) { homeRings(r, 1000, false); }},
        {"home_rings_muted", [](Rig& r) { homeRings(r, 1000, true); }},
        {"movers_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Amp); r.ui->keyDown(Key::Spare); r.rests(); }},
        {"prism_behind", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::O2_LEVEL, 600}}); r.ui->keyDown(Key::Spare); r.rests(); }},
        {"mix_eq_behind", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Down); r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->keyDown(Key::Spare); r.ui->turn(0, 5); r.rests(); }},
        {"mix_eq_lane", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->turn(2, -6); r.ui->turn(0, 5); }},
        {"mix_eq_lane_more", [](Rig& r) { makeDemo(*r.pj); r.pj->sounds[1].colour[engines::colour::PAN] = 300; r.key(Key::Down); r.mixPage(MixPages::LaneEq); r.ui->turn(3, 40); r.ui->turn(5, 60); r.ui->turn(7, 40); r.rests(); }},   // a lane's TILT, LOW CUT and WIDTH
        {"mix_eq_more", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Eq); r.ui->turn(3, 40); r.ui->turn(5, 60); r.ui->turn(7, 90); }},
        {"mix_filter_keep", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Filter); r.ui->turn(0, 40); r.ui->turn(3, 90); r.ui->turn(4, 90); r.ui->turn(7, -60); }},   // KEEP LOW under a filter that shuts the lows out, half the DRIVE
        {"mix_comp_most", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Comp); r.ui->turn(0, -50); r.ui->turn(6, -60); }},
        {"mix_pump_shape", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.mixPage(MixPages::Pump); r.ui->turn(3, 90); r.ui->turn(4, 60); r.ui->turn(5, 60); r.ui->turn(6, 100); }},
        {"mix_whole", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Whole); }},
        {"mix_comp", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::Comp); r.ui->turn(7, 60); r.ui->turn(0, -20); }},
        {"mix_pump", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.mixPage(MixPages::Pump); r.ui->turn(7, 40); }},
        {"mix_pump_by", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(0); r.ui->layerUp(0); r.mixPage(MixPages::Pump); }},   // the lane that pushes the others
        {"mix_chorus", [](Rig& r) { makeDemo(*r.pj); r.pj->fx.slots[0] = SLOT_CHORUS; r.mixPage(MixPages::SendA); }},
        {"mix_delay", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.ui->turn(7, 40); }},
        {"mix_delay_up", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.key(Key::Spare); r.ui->turn(0, 1); r.ui->turn(0, 1); r.rests(); }},
        {"mix_delay_preset", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendA); r.key(Key::Spare); for (int i = 0; i < 6; ++i) r.ui->turn(1, 1); }},
        {"mix_reverb", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendB); r.ui->turn(7, 40); }},
        {"mix_reverb_off", [](Rig& r) { makeDemo(*r.pj); r.mixPage(MixPages::SendB); r.shiftKey(Key::Ok); }},
        {"mix_delay_echo", [](Rig& r) {   // the second echo of the lane's hit is sounding
             r.mixPage(MixPages::SendA); r.ui->turn(1, 40); r.ui->turn(3, 40); r.ui->turn(4, 60);
             r.struckLane(r.ui->part(), 530);
         }},
        {"project-info", [](Rig& r) { r.shiftKey(Key::File); r.ui->tick(); }},   // CABLES: how the four sockets are used
        {"cables_led", [](Rig& r) {   // CABLES while another machine leads: its clock on the wire, the lamp on that pole, lanes in their windows, a key just in
             makeDemo(*r.pj); leader(r.tp, 1); r.tp.extBpm = 124; r.tp.wires.set(app::Wire::KeysPlay, 0);
             r.shiftKey(Key::File); r.tp.playing = 1; ++r.tp.playGen; r.tp.clockExt = 1; r.tp.gstep = r.tp.shownStep = 5; r.tp.heardNote = 1u << 16 | 7u << 8 | 40u; r.tp.notesHeard = 1;
             for (int t = 0; t < 24 * 7; ++t) { r.tp.ticksOut = r.tp.ticksIn = app::Arrivals::more(r.tp.ticksIn, r.sv.now * app::Arrivals::kFine); if (t % 12 == 0) r.tp.pulsesOut = app::Arrivals::more(r.tp.pulsesOut, r.sv.now * app::Arrivals::kFine); r.sv.now += 20; if (t == 164) r.tp.hitAtMs[0] = r.tp.hitAtMs[6] = r.sv.now; r.ui->tick(); }
         }},
        {"clock_waits", [](Rig& r) { makeDemo(*r.pj); leader(r.tp, 2); r.tp.clockExt = 2; r.key(Key::Play); r.sv.now += 2000; r.ui->tick(); }},   // PLAY on SYNC, and no pulse has come: the toast is long gone
        {"step-notes", [](Rig& r) {   // STEP on a KEY lane (H04c): lane keys wrote III and V, the frame on III, and the word over it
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
        {"deck-row-empty", [](Rig& r) { r.key(Key::Glob); r.key(Key::Right); }},   // DECK's ROW face with no song yet: it names the keys that start one
        {"deck-changes-empty", [](Rig& r) { r.key(Key::Glob); r.key(Key::Right); r.key(Key::Right); }},   // CHANGES with no song yet: what it needs first
        {"deck-row", [](Rig& r) {   // ROW (design 13.1): A A B A with a turnaround, the second slot playing, the third picked, two changes placed
            r.pj->grounds[1].bars = 2; r.pj->grounds[2].bars = 4;
            const uint8_t g[] = {0, 1, 0, 2, 0}, times[] = {2, 1, 2, 1, 4};
            for (int i = 0; i < 5; ++i) { app::rowSlotInsert(*r.pj, i, g[i]); r.pj->row[i].times = times[i]; }
            app::rowEventAdd(*r.pj, 1, 16, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            app::rowEventAdd(*r.pj, 3, 0, core::Landing{core::LandKind::Fill, core::LandGrid::Step, 1, 0, 0});
            r.pj->rowLoop = 1;
            r.pj->row[1].kit = 2;   // PORCH LIGHT
            r.pj->row[2].kit = 12;   // TWO WEATHERS
            r.key(Key::Glob); r.key(Key::Right); r.key(Key::Down); r.key(Key::Down);
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.pat = 1; r.tp.playRow = 1; r.tp.repLeft = 1; r.tp.shownStep = 20;
            r.ui->tick();
        }},
        {"deck-row-take", [](Rig& r) {   // the song with a take on (design 13.1): one change placed before, three that have just landed and are not in it yet
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 0, 8, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            r.key(Key::Glob); r.key(Key::Right);
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.pat = 1; r.tp.playRow = 1; r.tp.repLeft = 1; r.tp.shownStep = 13;
            r.key(Key::Rec);
            const int at[] = {4, 10, 12};
            for (int k : at) r.tp.taken.push(app::TakeHit{app::RowEvent{1, 0, (uint16_t)k, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1}}, 0, 0, 0});
            r.ui->tick();
        }},
        {"deck-row-knobs", [](Rig& r) {   // the song moves knobs (design 13.1): two lanes' in the first slot, a lane's and an effect's in the second
            for (int i = 0; i < 2; ++i) app::rowSlotInsert(*r.pj, i, i);
            const auto put = [&](int slot, core::UnitId unit, app::MoveKind kind, int at) { app::moveSet(r.pj->moves, app::moveOf(slot, 0, app::SongKnob{unit, kind, 1, (uint8_t)at}, 100)); };
            put(0, core::unit::Colour, app::MoveKind::Colour, 1); put(0, core::unit::Colour, app::MoveKind::Colour, 6);
            put(1, core::unit::Colour, app::MoveKind::Colour, 3); put(1, core::unit::FxDelay, app::MoveKind::Fx, 0);
            r.key(Key::Glob); r.key(Key::Right);
            r.ui->tick();
        }},
        {"deck-row-change", [](Rig& r) {   // a change picked in the picked slot, stopped: its bar on the sheet, its step ringed
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 1, 4, core::Landing{core::LandKind::Fill, core::LandGrid::Step, 1, 0, 0});
            app::rowEventAdd(*r.pj, 1, 22, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            app::rowEventAdd(*r.pj, 1, 28, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 0});
            r.key(Key::Glob); r.key(Key::Right); r.key(Key::Right); r.key(Key::Down);
            r.ui->turn(5, 2);
        }},
        {"deck-row-knob", [](Rig& r) {   // a knob's recorded turn picked in it (#1436), its way over the second bar of a sheet with a mute on it
            r.pj->grounds[1].bars = 2;
            for (int i = 0; i < 3; ++i) app::rowSlotInsert(*r.pj, i, i % 2);
            app::rowEventAdd(*r.pj, 1, 22, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
            const auto turn = [&](int step, int value) { app::moveSet(r.pj->moves, app::moveOf(1, (uint32_t)step, app::SongKnob{core::unit::Colour, app::MoveKind::Colour, 1, 5}, value)); };
            turn(18, 200); turn(24, 900); turn(28, 500);
            r.key(Key::Glob); r.key(Key::Right); r.key(Key::Right); r.key(Key::Down);
            r.ui->turn(5, 1);
        }},
        {"deck-row-made", [](Rig& r) {   // no song yet, REC + PLAY: the slots played so far, the last one going round for the second time
            r.pj->grounds[1].bars = 2;
            r.key(Key::Glob); r.key(Key::Right); r.key(Key::Rec); r.key(Key::Play);
            r.tp.draft.slots[0].times = 2;
            r.tp.draft.slots[1] = app::RowSlot{1, 2, 0, 0};
            r.tp.draft.n = 2;
            r.tp.pat = 1; r.tp.shownStep = 21; r.tp.pstep = 22;
            r.tp.taken.push(app::TakeHit{app::RowEvent{1, 0, 50, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1}}, 0, 0, 0});
            r.ui->tick();
        }},
        {"deck-round", [](Rig& r) {   // a dealt Round (app/Round.h) playing its second slot: its number, the next card and how far off it is
            app::makeDemo(*r.pj);
            r.key(Key::Glob); r.key(Key::Right);
            r.ui->turn(7, 4);
            r.ui->keyDown(Key::Shift); r.key(Key::Add); r.ui->keyUp(Key::Shift);
            r.sv.now += 5000; r.ui->tick();
            r.key(Key::Down);
            r.tp.playing = 1; r.tp.songPlaying = 1; r.tp.playRow = 1; r.tp.pat = r.pj->row[1].ground; r.tp.repLeft = r.pj->row[1].times; r.tp.shownStep = 6;
            r.ui->tick();
        }},
        {"deck-round-would", [](Rig& r) {   // ROUND turned: the song it would deal, faint, in place of the one there
            app::makeDemo(*r.pj);
            r.key(Key::Glob); r.key(Key::Right);
            r.ui->turn(7, 4);
            r.ui->tick();
        }},
        {"deck-starter-would", [](Rig& r) {   // STARTER turned: the picked slot's Ground as it would be, faint, among the others
            const uint8_t g[] = {0, 1, 0, 2};
            for (int i = 0; i < 4; ++i) app::rowSlotInsert(*r.pj, i, g[i]);
            r.key(Key::Glob); r.key(Key::Right); r.key(Key::Down);
            for (int i = 0; i < app::kNextParts + 2; ++i) { r.sv.now += 200; r.ui->turn(3, 1); }   // (slowly: a quick turn skips)
            r.ui->tick();
        }},
        {"deck-part-would", [](Rig& r) {   // NEXT PART turned: the breakdown of the picked slot's Ground, faint, in a slot of its own
            app::makeFactoryProject(2, *r.pj);   // count-ok: the first Starter
            for (int i = 0; i < 2; ++i) app::rowSlotInsert(*r.pj, i, 0);
            r.key(Key::Glob); r.key(Key::Right);
            r.ui->turn(3, 1);
            r.ui->tick();
        }},
        {"evening", [](Rig& r) { r.key(Key::Info); r.shiftKey(Key::Right); for (int i = 0; i < 40; ++i) r.sv.now += 100, r.ui->tick(); for (int l : {0, 7, 8}) r.ui->layerDown(l), r.ui->layerUp(l); }},   // INFO's second: three knocks from the other shore, and yours
        {"finds", [](Rig& r) {   // INFO's last: a light for each thing found
             for (int id : {2, 3, 5, 6, 8, 9, 13, 14, 16, 19, 21, 25, 26, 32}) r.sv.finds += std::to_string(id) + " NIGHT BUS\n";
             r.ui->readControllers();
             r.key(Key::Info); r.ui->turn(0, 0);
             for (int i = 0; i < 2; ++i) r.shiftKey(Key::Right);
             r.ui->turn(1, 1);
         }},
        {"credits", [](Rig& r) {   // the page after FINDS: the third boat has just gone, the first two are on their way
             r.key(Key::Info); r.ui->turn(0, 0);
             for (int i = 0; i < 3; ++i) r.shiftKey(Key::Right);
             for (int i = 0; i < 3; ++i) { r.ui->turn(0, 1); for (int k = 0; k < 30; ++k) r.sv.now += 100, r.ui->tick(); }
         }},
        {"harmony", [](Rig& r) {   // INFO's face one, the jetty (#1923): A minor, four boats, the third borrowed and where you stand; the second sounding
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 4; pg.stack = 1;
            const uint8_t deg[] = {0, 5, 2, 4};
            for (int i = 0; i < 4; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            pg.slots[2].flags = app::kSlotBorrow;
            r.key(Key::Info); r.key(Key::Right); r.key(Key::Right);
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 5; r.tp.chordBar = 1; r.tp.queuedSlot = 2; r.tp.queuedDegree = 2; r.tp.queuedFlags = app::kChordBorrow;
            r.ui->tick();
        }},
        {"harmony_played", [](Rig& r) {   // a chord played over the second slot: drawn dimmer, with what the slot holds; lanes 3 and 8 play the chords
            r.pj->key = 9; r.pj->scale = 2;
            app::Progression& pg = r.pj->grounds[r.tp.pat].prog;
            pg.length = 4; pg.stack = 0;
            const uint8_t deg[] = {0, 5, 2, 4};
            for (int i = 0; i < 4; ++i) { pg.slots[i].degree = deg[i]; pg.slots[i].flags = 0; }
            for (int l = 0; l < app::kLanes; ++l) r.lane(l).pitch = (uint8_t)(l == 2 || l == 7 ? app::Follow::Chord : app::Follow::Free);
            r.key(Key::Info);
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 3; r.tp.queuedSlot = 2; r.tp.queuedDegree = 2;
            r.ui->tick();
        }},
        {"harmony_stopped", [](Rig& r) {   // stopped: the keys write. Eight chords, the fourth borrowed (too narrow for the word: its name), no lane plays them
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
        {"harmony_own", [](Rig& r) {   // chords with their own: a beat, half a bar, two bars; one pushed an eighth, a sus4, a seventh over its third, a held bass, one pinned wide and high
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
        {"harmony_sixteen", [](Rig& r) {   // sixteen chords, no berth left: the view has gone with you to the last boat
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
            r.tp.playing = 1; r.tp.chordSlot = 1; r.tp.chordDegree = 4; r.tp.chordFlags = app::kChordBorrow | app::kChordTurn; r.tp.queuedSlot = 2;
            r.ui->tick();
        }},
        {"project-midi", [](Rig& r) { 
             r.pj->sounds[6].out = {11, 0, app::PLAYS_OUT, 12}; r.pj->sounds[5].out.plays = app::PLAYS_HERE; r.pj->sounds[1].out.note = 39;
             r.shiftKey(Key::File); r.key(Key::Right); r.ui->layerDown(6); r.ui->layerUp(6);
             r.tp.heardNote = 1u << 16 | 7u << 8 | 40u; r.tp.notesHeard = 1;
             r.ui->tick();
         }},   // LANES: the bass plays another machine, and a key just came in for it
        {"taught", [](Rig& r) {
             r.pj->grounds[0].worlds[0].type = core::unit::Fireflies;
             const auto knob = [&](int cc, int ch, char kind, int at, int unit, int index) { r.sv.controllers += std::to_string(cc) + " " + std::to_string(ch) + " " + kind + " " + std::to_string(at) + " " + std::to_string(unit) + " " + std::to_string(index) + "\n"; };   // (as the card has them: docs/MIDI.md)
             knob(74, 1, 'V', 6, core::unit::Colour, engines::colour::FILTER); knob(71, 1, 'V', 6, core::unit::Prism, 2); knob(20, 1, 'V', 3, core::unit::Prism, 5); knob(16, 1, 'W', 0, 0, 1);
             knob(11, 1, 'T', 0, 0, 0); knob(7, 1, 'M', 0, 0, 0); knob(17, 2, 'N', 1, 0, 0); knob(18, 2, 'V', 0, core::unit::Modal, 3);
             r.ui->readControllers();
             r.shiftKey(Key::File); r.key(Key::Right); r.key(Key::Right);
             for (const auto& c : {std::pair<int, int>{74, 88}, {71, 30}, {16, 64}, {7, 100}, {74, 96}}) r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)c.first, (uint8_t)c.second});
             r.ui->midiKnobs(); r.ui->tick();
         }},   // TAUGHT: the controller that just moved came to its row
        {"taught_none", [](Rig& r) { r.shiftKey(Key::File); r.key(Key::Right); r.key(Key::Right); r.ui->tick(); }},   // ... with nothing taught
        {"home_out_only", [](Rig& r) { r.pj->sounds[6].out.plays = app::PLAYS_OUT; r.ui->layerDown(6); r.ui->layerUp(6); r.ui->tick(); }},   // the bass is another machine's: shutters, and its key says so
        {"save-new", [](Rig& r) {
             r.key(Key::PartK);
             int row = 0;
             for (int i = 0; i < r.ui->browseCount(); ++i) if (r.ui->browseItem(i) == 12) row = i;
             while (r.ui->browseIdx() < row) r.key(Key::Right);
             r.key(Key::Ok);
             setSend(*r.pj, r.ui->part(), 0, 40); r.pj->fx.amp[r.ui->part()][0] = 2;
             r.key(Key::Flt1);
             r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift);
             for (int i = 0; i < 6; ++i) r.key(Key::Right);
         }},
        {"mix_lock", [](Rig& r) {
             r.stepNext();
             r.ui->layerDown(2); r.key(Key::Mixer); r.ui->layerUp(2); r.mixPage(MixPages::SendA);   // (a step held has no whole mix: its lane's page first)
             r.ui->turn(2, 40); r.ui->turn(1, 12);
         }},
        {"picker-play", [](Rig& r) { r.card(); r.folder(4, 1); r.pick(4, 12); }},
        {"picker-folder", [](Rig& r) { r.card(); r.folder(4, 3); }},
        {"picker-moved", [](Rig& r) { r.card(); r.folder(4, 3); r.pick(4, 0); }},
        {"picker-end", [](Rig& r) { r.card(); r.folder(4, 2); r.pick(4, 500); }},
        {"picker-sound", [](Rig& r) { r.card(); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.folder(0, 1); r.pick(0, 12); }},
        {"picker-step", [](Rig& r) {
             r.card(); r.key(Key::Osc2); for (int i = 0; i < 3; ++i) r.shiftKey(Key::Right);
             setStepOn(r.st(7, 2), false);
             r.folder(0, 2); r.pick(0, 5);
         }},
        {"picker-lock", [](Rig& r) {
             r.card(); r.stepNext();
             r.ui->layerDown(2); r.soundPage(r.ui->isSamplerPart(r.ui->sel()) ? PG_SMP : PG_OSC1); r.ui->layerUp(2); r.folder(0, 1); r.pick(0, 4);
         }},
        {"picker-file", [](Rig& r) { r.card(); r.folder(4, 2); r.pick(4, 12); r.key(Key::PartK); }},
        // C07: BROWSE's ENGINE knob turned left past ALL lists KITS; the third one swapped in while stopped (on at once: its row says ON)
        // SOUNDS' field: a walk with BRIGHT and LENGTH, each sound heard, the lane's own left behind; and a sound found on ENGINE's short list
        {"browse-trial", [](Rig& r) {
             const auto go = [&r](int knob, int n) { for (int k = 0; k < (n < 0 ? -n : n); ++k) r.ui->turn(knob, n < 0 ? -1 : 1); r.sv.now += 400; r.ui->tick(); };
             for (const int lane : {5, 0}) { r.ui->layerDown(lane); r.ui->layerUp(lane); r.key(Key::PartK); go(1, -30); go(6, lane ? 12 : 5); go(7, lane ? 6 : -4); r.key(Key::Ok); }
             r.play(400); r.key(Key::PartK); go(1, -30);
             go(6, 6); go(7, 7); go(6, 5); go(7, -8); go(6, 5);
             r.sv.now += 90;   // (its ring is on the way out)
         }},
        {"browse-engine", [](Rig& r) { r.key(Key::PartK); r.ui->turn(1, -30); r.ui->turn(0, 3); r.key(Key::Right); }},
        {"browse-alts", [](Rig& r) { r.alternates("S01", 2, Role::Perc, {907, 908, 914, 915}); r.key(Key::Right); r.key(Key::Ok); }},
        {"project-name", [](Rig& r) { snprintf(r.pj->name, sizeof r.pj->name, "PORCH LIGHT"); r.key(Key::File); toRow(*r.ui, 2); r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift); r.ui->turn(0, 6); }},   // the loaded song's row: its name being typed
        {"browse-none", [](Rig& r) { r.key(Key::PartK); r.ui->turn(0, -1); }},   // a project with no kit has no ALTERNATES: the page says so
        {"browse-no-lead", [](Rig& r) {   // a sampler lane has no leads: the page says how to get a synth lane
             r.ui->layerDown(7); r.ui->layerUp(7); r.key(Key::PartK);
             Cell c[8];
             for (int i = 0; i < 30 && (r.ui->cells(c), strcmp(c[0].value.c_str(), "LEAD")); ++i) r.ui->turn(0, 1);
             r.key(Key::Ok);
         }},
        {"browse-kits", [](Rig& r) { r.key(Key::PartK); for (int i = 0; i < 30; ++i) r.ui->turn(0, -1); r.key(Key::Right); r.key(Key::Right); r.key(Key::Ok); }},
        {"toast", [](Rig& r) { r.key(Key::Mute); r.key(Key::Mute); r.ui->say(Toast::LaneMuted, 1); }},
        {"step_play", [](Rig& r) { r.stepNext(); r.tp.playing = 1; r.tp.shownStep = 5; r.ui->tick(); }},
        {"step_lanes", [](Rig& r) { makeDemo(*r.pj); setSource(r.lane(6), SRC_STEPS); r.ui->layerDown(6); r.ui->layerUp(6); r.key(Key::Sub); r.tp.playing = 1; r.tp.shownStep = 5; r.ui->tick(); }},   // its key pressed: the lane keys are the lanes, and the page says how they become steps
        {"harmony_keys", [](Rig& r) { makeDemo(*r.pj); r.shiftKey(Key::Info); r.ui->tick(); }},   // nine dots and I: they stay chords
        {"world_doors", [](Rig& r) { r.starter("S33", 0, 18 * 375); r.shiftKey(Key::Osc1); }},   // nine dots and the wave: they stay the yard's doors
        {"step_empty", [](Rig& r) { r.stepNext(); setSource(r.lane(0), SRC_STEPS); r.shiftKey(Key::Right); }},
        {"slice", setupSlice},
        {"slice_edit", [](Rig& r) { setupSlice(r); r.key(Key::Ok); r.ui->turn(0, 1); r.ui->turn(1, 1); }},   // OK on the SLICE face: the slices one by one, the second one chosen and moved
        {"project-factory", [](Rig& r) { r.key(Key::File); toRow(*r.ui, -1); }},   // MEMORY on a factory song: its tape out
        {"project-asks", [](Rig& r) {   // a save over another song asks: the question over the slot it is about
             r.sv.saveSlot(1, *r.pj); r.ui->refreshCard(); r.ui->tick(); r.pj->bpm = 99; r.key(Key::File);
             toRow(*r.ui, 1);
             r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift); }},
        {"project-unsaved", [](Rig& r) {   // edited since it was saved: the dot in the pill (every page), the tag on its tape here
             r.sv.saveSlot(1, *r.pj); r.ui->startedOn({1, false}); r.key(Key::File); r.pj->bpm = 99; r.sv.now += 1000; r.ui->tick(); }},
        {"project-export", [](Rig& r) { r.key(Key::File); toRow(*r.ui, kCardSlots); }},   // MEMORY's last row
        {"project-export-midi", [](Rig& r) { r.key(Key::File); toRow(*r.ui, kCardSlots); r.ui->turn(6, 1); r.ui->turn(6, 1); }},   // a punched sheet
        {"project-export-run", [](Rig& r) {   // the stems, 65% written
             r.key(Key::File); toRow(*r.ui, kCardSlots);
             r.ui->turn(6, 1); r.sv.exportPercent = 65; r.key(Key::Ok); r.ui->tick(); }},
        // U02 #157: the descriptor faces. COLOUR opens on the shared page (here a low pass with some resonance, a level trim and a reverb send);
        // an engine lane's EXCITE and BODY are its C3 row's pages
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
        // PRISM's pages, one set (gfx/PrismFace.cpp): each on a sound that uses it, stopped
        {"prism_osc", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::MODEL, px::kFold}, {px::TIMBRE, 520}, {px::SHAPE, 300}, {px::O2_LEVEL, 500}, {px::SUB, 400}}); }},
        {"prism_osc2", [](Rig& r) { r.prism(Key::Flt1, 1, {{px::MODEL, px::kPwm}, {px::O2_LEVEL, 600}, {px::O2_SHAPE, 500}, {px::O2_TUNE, 70}, {px::SUB, 300}}); }},
        {"prism_voice", [](Rig& r) { r.prism(Key::Flt1, 2, {{px::MODEL, px::kSupersaw}, {px::STACK, 4}, {px::SHAPE, 300}, {px::MORPH, 600}, {px::O2_LEVEL, 400}, {px::O2_TUNE, 190}, {px::SUB, 500}}); }},
        {"prism_filter", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 560}, {px::RESO, 600}, {px::FTYPE, px::kLadder}}); }},
        {"prism_amp", [](Rig& r) { r.prism(Key::Flt2, 1, {{px::ATTACK, 120}, {px::DECAY, 900}, {px::SUSTAIN, 450}, {px::RELEASE, 700}, {px::LOW_CUT, 120}, {px::HI_CUT, 9500}}); }},
        {"prism_filter2", [](Rig& r) { r.prism(Key::Flt2, 2, {{px::CUTOFF, 480}, {px::RESO, 500}, {px::F2_TYPE, 2}, {px::F2_CUT, 240}, {px::F2_RESO, 700}, {px::F2_ROUTE, 1}}); }},
        {"prism_soft_dull", [](Rig& r) { r.prism(Key::Flt1, 2, {{px::O2_LEVEL, 400}, {px::O2_TUNE, 190}, {px::SUB, 500}, {px::VEL_TIMB, 400}}); }},
        {"prism_env_bright", [](Rig& r) { r.prism(Key::Flt2, 2, {{px::CUTOFF, 480}, {px::RESO, 500}, {px::F2_TYPE, 2}, {px::F2_CUT, 240}, {px::F2_RESO, 700}, {px::F2_ROUTE, 1}, {px::ENV_TIMB, 800}}); }},
        {"prism_grit", [](Rig& r) { r.prism(Key::Grit, 1, {{px::BITS, 4}, {px::RATE, 60}, {px::COMPAND, 500}, {px::MODEL, px::kFold}, {px::TIMBRE, 200}}); }},
        // the same while its lane plays, a tenth of a second after a note; and a knob that waits for another, turned
        {"prism_osc_play", [](Rig& r) { r.prism(Key::Flt1, 0, {{px::O2_LEVEL, 500}, {px::DECAY, 400}, {px::SUSTAIN, 0}}); r.struckLane(3, 100); }},
        {"prism_filter_play", [](Rig& r) { r.prism(Key::Flt2, 0, {{px::CUTOFF, 400}, {px::RESO, 600}, {px::FENV, 500}}); r.struckLane(3, 100); }},
        {"prism_amp_play", [](Rig& r) { r.prism(Key::Flt2, 1, {{px::DECAY, 400}, {px::SUSTAIN, 0}}); r.struckLane(3, 100); }},
        {"prism_needs", [](Rig& r) { r.prism(Key::Flt1, 0, {}); r.ui->turn(4, 1); }},
        // the struck engines' pages (gfx/HitFace.cpp), each at its defaults; drum_excite and fm_body are above
        {"drum_body", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt2, 0); }},
        {"drum_more", [](Rig& r) { r.engine(core::unit::Drum, Key::Flt1, 1); }},
        {"metal_excite", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt1, 0); }},
        {"metal_body", [](Rig& r) { r.engine(core::unit::Metal, Key::Flt2, 0); }},
        {"modal_excite", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); }},
        {"modal_body", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt2, 0); }},
        {"modal_bounce", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::modal::BOUNCE] = p[engines::modal::SCATTER] = 700; p[engines::modal::NOISE] = 800; p[engines::modal::NOISE_TONE] = 1000; r.rests(); }},
        {"modal_rise", [](Rig& r) { r.engine(core::unit::Modal, Key::Flt1, 0); auto& p = r.sound(3).params; p[engines::modal::RISE] = 400; p[engines::modal::NOISE] = 800; p[engines::modal::NOISE_TONE] = -1000; r.rests(); }},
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
        // WORLD (U04): the demo set's Ground 1, Fireflies in slot A and Sandpile in B, played a few bars; the lane that taps each world selected
        {"world_fireflies", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(3); r.ui->layerUp(3); r.play(4 * 375); r.key(Key::Osc1); }},
        {"world_sandpile", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(4); r.ui->layerUp(4); r.play(6 * 375); r.key(Key::Osc1); }},
        {"world_empty", [](Rig& r) { r.key(Key::Osc1); }},
        // The five worlds after the demo's two (W03, W05-W08), each from the Starter that plays it, a few bars in, the lane on its first channel selected
        {"world_aftershock", [](Rig& r) { r.starter("S02", 1, 8 * 375); }},
        {"world_ringing", [](Rig& r) { r.starter("S03", 2, 8 * 375); }},
        {"world_loom", [](Rig& r) { r.starter("S05", 2, 8 * 375); }},
        {"world_constellation", [](Rig& r) { r.starter("S06", 3, 8 * 375); }},
        {"world_tombola", [](Rig& r) { r.starter("S07", 2, 8 * 375); }},
        {"world_traffic", [](Rig& r) { r.starter("S08", 1, 8 * 375); }},
        // choosing (B10): over the scene playing; a slot's first world on a lane of steps, which three bars will give it; one that hears a lane
        {"world_switchyard", [](Rig& r) { r.starter("S33", 0, 18 * 375); }},   // DEPOT CAT, its drums aboard: two trams have swapped doors
        {"world_owls", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.play(5 * 375); }},   // your two beats said, theirs begun
        {"world_owls_asleep", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.pj->grounds[0].worlds[0].knobs[worlds::owls::kAwake] = 0; r.ui->layerDown(7); r.ui->layerUp(7); r.play(5 * 375); }},   // LITTLE's lane: the title says what wakes it
        {"world_owls_cut", [](Rig& r) { owlsAt(r, worlds::owls::kFirstAnswer); r.pj->grounds[0].worlds[0].knobs[worlds::owls::kTurn] = 127; r.pj->grounds[0].worlds[0].cycle = 1; r.play(5 * 375); }},   // CYCLE ends before their turn
        {"world_choose", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(3); r.ui->layerUp(3); r.play(4 * 375); r.key(Key::Osc1); r.key(Key::Spare); }},
        {"world_choose_new", [](Rig& r) { r.key(Key::Osc1); for (int i = 0; i < 7; ++i) r.ui->turn(0, 1); r.rests(); r.ui->turn(1, 1); r.rests(); }},
        {"world_choose_hears", [](Rig& r) { r.ui->layerDown(2); r.ui->layerUp(2); r.key(Key::Osc1); r.ui->turn(0, 1); r.ui->turn(0, 1); r.rests(); }},
        // MOD (W100): four movers at work, all of them at rest, and the one turned last opened: a sweep slower than a bar, and a run from each hit
        {"movers", [](Rig& r) { fourMovers(r); r.key(Key::Amp); playMovers(r, 5 * 375 + 180); }},
        {"movers_rest", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Amp); }},
        {"movers_one", [](Rig& r) { fourMovers(r); r.sound(0).movers[0].rate = 768; r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        {"movers_each_note", [](Rig& r) { fourMovers(r); r.key(Key::Amp); r.ui->turn(1, 1); r.key(Key::Right); playMovers(r, 2 * 375); }},
        {"movers_lane_hits", [](Rig& r) { fourMovers(r); Mover& m = r.sound(0).movers[0]; m.source = MSRC_LANE + 1; m.target = MTGT_FILTER; m.rate = 96; m.fade = 0; setSource(r.lane(1), SRC_STEPS); r.lane(1).len = 16; for (const int at : {0, 4, 7, 12}) setStepOn(stepAt(r.pj->grounds[r.tp.pat], 1, at), true); r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},   // another lane's hits open this one's FILTER
        // the mix's own, nine dots and MOD
        {"movers_mix", [](Rig& r) { mixMovers(r); r.shiftKey(Key::Amp); playMovers(r, 5 * 375 + 180); }},
        {"movers_mix_one", [](Rig& r) { mixMovers(r); r.shiftKey(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        // movers on the lane's own effects (#1240), with the longest names there are
        {"movers_effects", [](Rig& r) { fourMovers(r); slotMovers(r); r.key(Key::Amp); playMovers(r, 5 * 375); }},
        {"movers_effects_one", [](Rig& r) { fourMovers(r); slotMovers(r); r.key(Key::Amp); r.ui->turn(0, 1); r.key(Key::Right); playMovers(r, 5 * 375); }},
        // what a mover does shows on the knob it turns: the demo's kick on its own pages, playing: TUNE A and B up the octave, BEND and the DECAYs where they sound now
        {"listen_knobs", [](Rig& r) { listenKick(r); r.key(viewOf(Place::Excite).key); r.play(2 * 375); }},
        {"listen_knobs_body", [](Rig& r) { listenKick(r); r.key(viewOf(Place::Body).key); r.play(2 * 375); }},
        // STEPS by its PATTERN (F03): the default lane (EUCLID); a lane on WINDUP BOX (a lead: notes) playing, its neighbours in the scroll above and below; one on TRAP ROLL (a hat: hits as tall as loud)
        {"steps_world", [](Rig& r) { makeDemo(*r.pj); r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Sub); }},
        {"notes_world", [](Rig& r) {   // a CHORD lane a world plays, RANGE 4, STRAY 30: its hits at their notes
            makeDemo(*r.pj);
            app::LaneHead& l = r.lane(2);
            r.pitchOf(2, app::Follow::Chord); l.range = 4; l.stray = 30;
            r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Osc2);
        }},
        {"steps_fill", [](Rig& r) {   // a Euclid lane on KEY that strays, FILL held: ACCENT's rims and ROLL's ticks lit
            r.key(Key::Sub);
            r.lane(0).pitch = (uint8_t)app::Follow::Key; r.lane(0).stray = 40; r.lane(0).energy = app::ER_BOTH;
            r.ui->keyDown(Key::Fill);
        }},
        {"notes_phrase", [](Rig& r) {   // NOTES on a pitched phrase, FILL held
            phraseLane(r, 18); r.lane(0).pitch = (uint8_t)app::Follow::Key; r.lane(0).energy = app::ER_BOTH;
            r.key(Key::Osc2); r.ui->keyDown(Key::Fill);
        }},
        {"steps_follow", [](Rig& r) { makeDemo(*r.pj); setSource(r.lane(1), SRC_FOLLOW); r.lane(1).follow = 0; r.ui->layerDown(1); r.ui->layerUp(1); r.play(6 * 375); r.key(Key::Sub); }},
        {"steps_euclid", [](Rig& r) { r.key(Key::Sub); }},
        {"steps_euclid_play", [](Rig& r) { r.lane(0).euK = 5; r.play(20 * 8); r.key(Key::Sub); }},   // five hits: a star of threads, the one under way lit
        {"steps_phrase", [](Rig& r) { phraseLane(r, 18); r.play(20 * 8); r.key(Key::Sub); }},
        {"steps_chords", [](Rig& r) { r.sv.bank = &HostServices::chordPhrase(); r.pj->key = 9; r.pj->scale = kScaleMinor; r.ui->takePhrase(0, r.sv.bank->at(0)); setSource(r.lane(0), SRC_PHRASE); r.key(Key::Sub); }},
        // RATE on a lane's own steps (#1486), in the second bar of a one-bar Ground: the ring's light at step 12 with the bar half done, and on HOME
        // each lane's where that lane is: 1 at half time, 2 at double, 3 as written
        {"steps_half", [](Rig& r) { twoRates(r); r.key(Key::Sub); }},
        {"home_rates", [](Rig& r) { twoRates(r); }},
        // LEAN: a lane's hits off their lines, on STEPS and in HOME's rows (over a step's own NUDGE)
        {"lean_ring", [](Rig& r) { r.lane(0).euK = 5; r.lane(0).lean = 9; r.play(20 * 8); r.key(Key::Sub); }},
        {"lean_phrase", [](Rig& r) { phraseLane(r, 18); r.lane(0).lean = -7; r.play(20 * 8); r.key(Key::Sub); }},
        {"lean_world", [](Rig& r) { makeDemo(*r.pj); r.lane(2).lean = 12; r.ui->layerDown(2); r.ui->layerUp(2); r.play(6 * 375); r.key(Key::Sub); }},
        {"lean_home", [](Rig& r) { makeDemo(*r.pj); for (int l = 0; l < app::kLanes; ++l) r.lane(l).lean = (int8_t)(12 - l % 3 * 12); r.play(6 * 375); }},
        {"lean_step", [](Rig& r) { r.lane(0).lean = 8; app::stepAt(r.pj->grounds[0], 0, 4).micro = -12; r.stepNext(); }},
        // LILT: a lane's hits as tall as they sound, in threes on STEPS and in HOME's rows, on the beats in a phrase
        {"lilt_ring", [](Rig& r) { r.lane(0).euK = 11; r.lane(0).accent = 80; r.play(20 * 8); r.key(Key::Sub); }},
        {"lilt_phrase", [](Rig& r) { phraseLane(r, 49); r.lane(0).accent = -90; r.key(Key::Sub); }},
        {"lilt_home", [](Rig& r) { makeDemo(*r.pj); for (int l = 0; l < app::kLanes; ++l) r.lane(l).accent = (int8_t)(l % 2 ? 90 : -90); r.play(6 * 375); }},
        // SHIFT held alone (C2): the panel map, on HOME and on STEP (their own SHIFT rows); the knob key and a turn: no map, big steps
        {"shift_map", [](Rig& r) { r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        {"shift_map_step", [](Rig& r) { r.stepNext(); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},
        {"shift_map_list", [](Rig& r) { r.key(viewOf(Place::Memory).key); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},   // + and − are the rows
        {"shift_map_sound", [](Rig& r) { r.key(Key::Flt1); r.ui->keyDown(Key::Shift); shiftMapUp(r); }},   // three bars reads SAVE
        {"shift_turn", [](Rig& r) { r.soundPage(PG_FLT1); r.ui->keyDown(Key::Spare); r.ui->turn(0, 1); r.sv.now += 400; r.ui->tick(); }},
        // HAND held (P05, design L15): the table and the hand over the page; then two cards down (stopped: they land at once) and HAND held again
        {"hand", [](Rig& r) { handDeal(r); r.ui->keyDown(Key::Glob); }},
        {"deck-table", [](Rig& r) {   // DECK's TABLE face (design 13.2): the hand dealt, one card down, the third slot picked
             handDeal(r);
             r.key(Key::Glob);
             r.ui->keyDown(Key::Glob); r.ui->layerDown(1); r.ui->layerUp(1); r.ui->keyUp(Key::Glob);
             r.key(Key::Down); r.key(Key::Down);
         }},
        {"deck-table-mint", [](Rig& r) {   // a card just minted (design 13.3): TEMP held on FILTER, the third slot emptied, the three bars pressed
             handDeal(r);
             r.pj->hand[2] = 0;
             r.ui->keyDown(Key::StepK);   // (the rig starts on HOME: its sixth knob is FILTER)
             for (int i = 0; i < 9; ++i) r.ui->turn(5, -3);
             r.key(Key::Glob);
             r.key(Key::Down); r.key(Key::Down);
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
        // What was asked for and waits for the bar line, playing: the one amber mark on HOME, MIX, the hand and the capsule beside the lanes
        {"wait_mutes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({1, 3, 6}); }},
        // the footer's NEXT: a Ground bars away; that and lanes, with the row's end free; every kind at once beside cards and embers, counted; a Round
        {"next_ground", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Right); }},
        {"next_both", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({1, 3, 6}); r.key(Key::Right); r.key(viewOf(Place::Excite).key); }},
        {"next_all", [](Rig& r) {
             makeDemo(*r.pj); handDeal(r);
             r.play(3 * 375);
             r.muteKeys({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
             r.ui->keyDown(Key::Glob); r.ui->layerDown(1); r.ui->layerUp(1); r.ui->keyUp(Key::Glob);
             r.key(Key::Right);
         }},
        {"next_two_times", [](Rig& r) {   // a chord for the bar line and a Ground bars away, each over its own time
             makeDemo(*r.pj); r.play(3 * 375);
             r.ui->keyDown(Key::Info); r.ui->layerDown(3); r.ui->layerUp(3); r.ui->keyUp(Key::Info);
             r.key(Key::Right);
             r.sv.now += 1500; r.ui->tick();
         }},
        // REC on, a mark beside the place: where a lane key writes, where it does not, and with a key held
        {"rec_writes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.sv.now += 1500; r.ui->tick(); }},
        {"rec_not_here", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.key(Key::File); r.sv.now += 1500; r.ui->tick(); }},
        {"rec_held_key", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.key(Key::Rec); r.sv.now += 1500; r.ui->tick(); r.ui->keyDown(Key::Mute); r.sv.now += 300; r.ui->tick(); }},
        {"next_lanes", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.muteKeys({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}); }},
        {"card_home", [](Rig& r) {   // Far Away on the table: LEVEL and REVERB are not where the song has them, and each shows where that is
             makeDemo(*r.pj);
             r.tp.cards.land(*r.pj, cardId("D10"), CardCtx{0, 0, nullptr});
             r.key(viewOf(Place::Mix).key);
         }},
        {"card_mutes", [](Rig& r) {   // lane 2 muted by hand, then a card that leaves one lane sounding
             makeDemo(*r.pj);
             r.pj->sounds[1].mute = 1;
             for (const CardDef& d : kDeck)
                 for (int i = 0; i < d.nFx; ++i) if (d.fx(i).what == CardDo::Mute && d.fx(i).target == CardTarget::AllButHighest) r.pj->hand[0] = d.id;
             r.play(8);
             r.ui->keyDown(Key::Glob); r.ui->keyDown(Key::Shift);
             r.ui->layerDown(0); r.ui->layerUp(0);
             r.ui->keyUp(Key::Shift); r.ui->keyUp(Key::Glob);
             r.play(375);
         }},
        {"wait_mix", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); r.play(3 * 375 + 60); r.muteKeys({1, 3, 9}); }},
        {"wait_cards", [](Rig& r) {   // one card down, one coming, then the first lifting
             handDeal(r);
             r.ui->keyDown(Key::Glob);
             r.ui->layerDown(1); r.ui->layerUp(1);
             r.play(3 * 375);
             r.ui->layerDown(2); r.ui->layerUp(2);
             r.ui->layerDown(1); r.ui->layerUp(1);
         }},
        // a hold and what it changes: FILL's Energy on its knob; TEMP's FILTER turned, with a mark where it goes home to
        // after they land, on a page that is none of theirs: two cards, one of them part burnt down, lane 2 thrown into A and lane 5 into B, FILL held
        {"strip_live", [](Rig& r) {
             makeDemo(*r.pj); handDeal(r);
             r.ui->keyDown(Key::Glob);
             for (int l : {1, 2}) { r.ui->layerDown(l); r.ui->layerUp(l); }
             r.ui->keyUp(Key::Glob);
             r.ui->keyDown(Key::ModK);
             for (int k = 0; k < 2; ++k) { r.ui->layerDown(1); r.ui->layerUp(1); }   // twice: it stays
             r.ui->keyDown(Key::Shift);
             for (int k = 0; k < 2; ++k) { r.ui->layerDown(4); r.ui->layerUp(4); }
             r.ui->keyUp(Key::Shift);
             r.ui->keyUp(Key::ModK);
             r.play(200);
             r.stepNext();
             r.ui->keyDown(Key::Fill);
             r.play(1100);
         }},
        {"fill_held", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.ui->keyDown(Key::Fill); r.play(330); }},
        {"temp_held", [](Rig& r) { makeDemo(*r.pj); r.play(3 * 375); r.ui->keyDown(Key::StepK); r.sv.now += 400; r.ui->tick(); for (int i = 0; i < 12; ++i) r.ui->turn(5, -3); }},
        // power-on, until the first frame (gfx::drawSplash, drawn by renderScreen): no stone lit yet; all lit, a waning gibbous; a new moon
        {"mark", [](Rig&) {}},
        {"mark_ready", [](Rig&) {}},
        {"mark_new_moon", [](Rig&) {}},
        {"mark_nocard", [](Rig&) {}},
        {"mix_everything", [](Rig& r) { makeDemo(*r.pj); r.key(Key::Mixer); r.ui->keyDown(Key::Spare); r.sv.now += 300; r.ui->tick(); }},   // KNOBS held: gold, the eight knobs are for everything (Last: the cats remember where they looked, and the pages after MIX were drawn without this one)
        };
        // every engine that has a scene, 80 ms into a hit
        for (int i = 0; i < engines::count(); ++i) {
            const core::UnitId id = engines::at(i)->id;
            int n = 0;
            const engines::PageDef* pages = enginePages(id, &n);
            for (int p = 0; p < n; ++p)
                if (pages[p].group == engines::Group::Body && gfx::hasScene(id, pages[p])) {
                    all.push_back({lowered(engines::at(i)->name) + "_body_play", [id](Rig& r) { r.engine(id, Key::Flt2, 0); r.struckLane(3, 80); }});
                    break;   // the first of them: PRISM's AMP has its own state
                }
        }
        // the sampler's two, a snare 80 ms in
        all.push_back({"sampler_sample_play", [](Rig& r) { r.ui->layerDown(8); r.ui->layerUp(8); r.soundPage(PG_SMP); r.struckLane(8, 80); }});
        all.push_back({"sampler_loop_in", [](Rig& r) {   // what comes before LOOP IN plays once
                           r.ui->layerDown(8); r.ui->layerUp(8); r.page(8, lanePageIndex(PG_SMP))[3] = 2;
                           r.page(8, lanePageIndex(PG_LOOP))[LP_XFADE] = 18; r.page(8, lanePageIndex(PG_LOOP))[LP_IN] = 50;
                           r.soundPage(PG_LOOP); r.struckLane(8, 80);
                       }});
        all.push_back({"sampler_filter_play", [](Rig& r) {
                           r.ui->layerDown(8); r.ui->layerUp(8); r.soundPage(PG_SFLT);
                           r.page(8, lanePageIndex(PG_SFLT))[1] = 70; r.page(8, lanePageIndex(PG_SFLT))[4] = 60;
                           r.struckLane(8, 60); }});
        // SLIDE: a line whose notes reach one another bends from each into the next; the short one (3) lets go, so 5 is struck. Then on CHORD, and an arpeggio
        all.push_back({"step_slide", [](Rig& r) { slideLine(r); r.stepNext(); }});
        all.push_back({"notes_slide", [](Rig& r) { slideLine(r); r.key(Key::Osc2); r.key(Key::Right); }});
        all.push_back({"notes_arp", [](Rig& r) { slideLine(r); Arp& a = r.lane(0).arp; a.mode = 3; a.rate = 3; a.oct = 2; a.gate = 100; r.key(Key::Osc2); }});
        all.push_back({"step_chord_lane", [](Rig& r) {   // chord tones, at the distance they sound in the Ground's first chord
             slideLine(r);
             r.lane(0).pitch = (uint8_t)Follow::Chord;
             const int tone[] = {0, 4, 7, 0, 3, 0, 2, 2};
             for (int i = 0; i < 8; ++i) r.setNotch(0, i, tone[i]);   // count-ok: the page's steps
             r.stepNext();
         }});
        // the last one, because it leaves a preset on the list: a sound saved, then saved over (asked twice)
        all.push_back({"save-replace", [](Rig& r) {
             if (presetExists(kPresetFirstUser)) {   // (from this state, drawn before)
                 char file[kPresetFileMax + 1];
                 presetFileNameFor(kPresetFirstUser, presetName(kPresetFirstUser), file);
                 shippedPresets().removeFile(file);
                 presetsOpen(shippedPresets());
             }
             r.key(Key::PartK);
             int row = 0;
             for (int i = 0; i < r.ui->browseCount(); ++i) if (r.ui->browseItem(i) == 12) row = i;
             while (r.ui->browseIdx() < row) r.key(Key::Right);
             r.key(Key::Ok);
             const auto save = [&r] { r.ui->keyDown(Key::Shift); r.key(Key::Ok); r.ui->keyUp(Key::Shift); };
             r.key(Key::Flt1);
             save();
             r.sv.now += 400;   // (sooner, it is the press that opened the page)
             r.key(Key::Ok);
             save();
             r.ui->turn(3, 1);
             r.key(Key::Ok);
         }});
        return all;
    }();
    return states;
}

// One state drawn through the strip rasteriser the board uses, as RGB565 (gfx::kWidth x gfx::kHeight). Returns the display list's size in bytes
// (SIZE_MAX if it overflowed). shippedPresets() must have run: the library as the card would give it. `cuts`, when given, gets how many texts
// were cut with an ellipsis (a label or value that doesn't fit its place).
inline size_t renderScreen(const std::string& name, const ScreenSetup& setup, std::vector<uint16_t>& fb, int* cuts = nullptr) {
    static uint8_t arena[192 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    fb.assign((size_t)gfx::kWidth * gfx::kHeight, 0);
    Rig r;
    setup(r);
    if (name.rfind("picker", 0) != 0 && name != "play_lit" && name != "colour_hit" && name != "mix_duck" && name != "browse-trial" && name != "mix_delay_echo" && name.rfind("prism", 0) != 0 && name.rfind("_body_play") == std::string::npos) r.sv.now += 1500;   // past the toasts the setup raised (the "toast" state raises its own last; HOME lit reads its hits' ages; the picker's are part of the picture, PRISM's and the struck engines' faces read a note's age)
    if (name == "toast") r.ui->say(Toast::LaneMuted, 1);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    if (name.rfind("mark", 0) == 0) gfx::setSplashScenery(name == "mark_nocard" ? nullptr : splashScenery());   // before the card, or none
    const HeapSealed sealed;   // (the board gives no memory after start-up: what a page needs, the Canvas has taken)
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
