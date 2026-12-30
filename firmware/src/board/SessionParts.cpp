#include "board/SessionParts.h"

#include <stdio.h>
#include <string.h>

#include "app/FactoryKits.h"
#include "app/FxParams.h"
#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"
#include "app/SongKnobs.h"
#include "core/capacity/Hand.h"
#include "engines/Amp.h"
#include "engines/Bow.h"
#include "engines/ColourParams.h"
#include "engines/Fm.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "board/CardTimes.h"
#include "board/Cards.h"
#include "board/LoadScenes.h"
#include "board/SessionViews.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "fx/FxReverb.h"
#include "worlds/Registry.h"
#include "worlds/Switchyard.h"

namespace board {
namespace {

struct Panel {
    app::Ui& ui;
    app::Project& pj;
    app::Transport& tp;
};

void tap(app::Ui& ui, app::Key k) {
    ui.keyDown(k);
    ui.keyUp(k);
}
void shiftTap(app::Ui& ui, app::Key k) {
    ui.keyDown(app::Key::Shift);
    tap(ui, k);
    ui.keyUp(app::Key::Shift);
}
void laneTap(app::Ui& ui, int lane) {
    ui.layerDown(lane);
    ui.layerUp(lane);
}
void play(Panel& p) {
    if (!p.tp.playing) tap(p.ui, app::Key::Play);
}
void stop(Panel& p) {
    if (p.tp.playing) tap(p.ui, app::Key::Stop);
}
void everyLane(Panel& p) {
    for (app::Sound& s : p.pj.sounds) s.mute = 0;
}
// from HOME, its first face
void page(Panel& p, app::Key k) {
    tap(p.ui, app::Key::Lane);
    p.ui.debugFirstPages();
    tap(p.ui, k);
}

void toRow(Panel& p, int row) {
    page(p, app::Key::File);
    for (int n = 0; n < app::kFactoryProjects + app::kCardSlots && p.ui.slot() != row; ++n)
        p.ui.turn(4, p.ui.slot() < row ? 1 : -1);
}

// Loads PROJECTS' row `row`: OK, and OK again where it asks first.
void load(Panel& p, int row) {
    toRow(p, row);
    tap(p.ui, app::Key::Ok);
    if (p.ui.asking()) tap(p.ui, app::Key::Ok);
}

// ---- songs
int starterRow(const char* name) {
    for (int i = 0; i < app::kFactoryProjects; ++i)
        if (strcmp(app::factoryProjectName(i), name) == 0) return app::kDemoRow + i;
    return app::kDemoRow;
}
// stopped first, or the song would land at the next bar, over what the part sets up now
void song(Panel& p, const char* name) {
    stop(p);
    load(p, starterRow(name));
    everyLane(p);
    play(p);
}
constexpr int kSongSecs = 30;
void fillHalf(Panel& p, int n) {   // every second
    if (n == kSongSecs / 2) p.ui.keyDown(app::Key::Fill);
    if (n == kSongSecs - 2) p.ui.keyUp(app::Key::Fill);
}

// ---- moves, on the full mix
constexpr int kSweep = 60;   // detents one way
void sweep(Panel& p, int knob, int n) { p.ui.turn(knob, (n / kSweep) % 2 ? -1 : 1); }
template <int Model>
void reverbSize(Panel& p) {
    app::setFxModel(p.pj.fx, app::FX_REVERB, Model);
    tap(p.ui, app::Key::Lane);
    p.ui.debugFirstPages();
    shiftTap(p.ui, app::Key::ModK);
    tap(p.ui, app::Key::Right);
    play(p);
}
void sweepFirst(Panel& p, int n) { sweep(p, 0, n); }
void tape(Panel& p) {
    p.pj.fx.punch[app::kPunchModel] = 2;   // TAPE
    page(p, app::Key::Mixer);
    play(p);
}
void tapePunch(Panel& p, int n) {
    constexpr int kPunchKnob = 6, kPeriod = 40, kTurned = 30;
    const int at = n % kPeriod;
    if (at == 0) p.ui.keyDown(app::Key::StepK);
    if (at > 0 && at < kTurned) p.ui.turn(kPunchKnob, (n / kPeriod) % 2 ? 3 : -3);
    if (at == kTurned) p.ui.keyUp(app::Key::StepK);
}
void table(Panel& p) {
    for (int k = 0; k < kDearCards; ++k) p.pj.hand[k] = kDearCard[k];
    page(p, app::Key::Glob);
    play(p);
}
void land(Panel& p, int n) {
    p.ui.keyDown(app::Key::Glob);
    laneTap(p.ui, n % kDearCards);
    p.ui.keyUp(app::Key::Glob);
}

// ---- ... and on the demo
void sounds(Panel& p) {
    page(p, app::Key::PartK);
    play(p);
}
void presetsAll(Panel& p) {
    stop(p);
    load(p, app::kDemoRow);
    laneTap(p.ui, 6);   // BASS
    sounds(p);
    for (int i = 0; i < (int)app::Role::Count; ++i) p.ui.turn(1, -1);   // ROLE to ALL
}
void scroll(Panel& p, int) { p.ui.turn(4, 1); }
void kits(Panel& p) {
    sounds(p);
    for (int i = 0; i < 40 && !p.ui.browseKits(); ++i) p.ui.turn(0, -1);   // past every engine
}
void nextKit(Panel& p, int n) {
    if (n) p.ui.turn(4, 1);
    tap(p.ui, app::Key::Ok);
}
void demoAgain(Panel& p) {
    load(p, app::kDemoRow);
    play(p);
}
constexpr int kLoadSecs = 58;
// a load, which waits for the bar; two later UNDO; then its second press, if it asks
void loadAndUndo(Panel& p, int n) {
    constexpr int kPeriod = 5;
    // the last load must not wait into the next part: STOP brings it at once
    if (n == kLoadSecs - 2) {
        stop(p);
        return;
    }
    const int at = n == kLoadSecs - 1 ? kPeriod : n % kPeriod;
    if (at == 0) load(p, app::kNewRow + 1 + n / kPeriod % (cap::kStarters - 1));
    if (at == 2 || (at == 3 && p.ui.asking())) tap(p.ui, app::Key::SongK);
    if (at == 0 || at == 3 || at == kPeriod) play(p);
}
void songPage(Panel& p) {
    tap(p.ui, app::Key::Lane);
    p.ui.debugFirstPages();
    shiftTap(p.ui, app::Key::Lane);
}
void round(Panel& p) {
    stop(p);
    load(p, app::kDemoRow);
    songPage(p);
    p.ui.turn(7, 3);
    tap(p.ui, app::Key::Ok);
    tap(p.ui, app::Key::Play);
}
void record(Panel& p) {
    stop(p);
    songPage(p);
    p.ui.keyDown(app::Key::Rec);
    tap(p.ui, app::Key::Play);
    p.ui.keyUp(app::Key::Rec);
    tap(p.ui, app::Key::Grit);
}
void sixKnobs(Panel& p, int n) {
    for (int k = 0; k < 6; ++k) sweep(p, k, n);
}
void playBack(Panel& p) {
    stop(p);
    songPage(p);
    tap(p.ui, app::Key::Play);
}

// ---- all at once
void songKnobs(Panel& p) {
    stop(p);
    playBack(p);
}
void throwKnobs(Panel& p) {
    constexpr int kSynths = 6, kAway = 12;
    page(p, app::Key::Flt2);
    p.ui.keyDown(app::Key::StepK);
    for (int k = 0; k < cap::kPageKnobs; ++k)
        for (int l = 0; l < kSynths && p.tp.temp.n < cap::kTempEdits; ++l) {
            laneTap(p.ui, l);
            for (int n = 0; n < kAway; ++n) p.ui.turn(k, k % 2 ? 1 : -1);
        }
}
void withPedal(Panel& p) {
    throwKnobs(p);
    p.ui.keyUp(app::Key::StepK);
}
// never all the way home, which would let the hold go
void pedalSweep(Panel& p, int n) {
    constexpr int kFrom = 4, kTo = 127, kBy = 3, kWay = (kTo - kFrom) / kBy;
    const int at = n % (2 * kWay);
    p.ui.pedalTo(kFrom + kBy * (at < kWay ? at : 2 * kWay - at));
}

// open: at the part's start; step: every `everyMs`, n from 0; toEnd: the part ends with the song; mostHoldUs: the
// longest the panel may hold the sound in it (0: no limit)
struct Part {
    const char* name;
    uint16_t secs;
    void (*open)(Panel&);
    void (*step)(Panel&, int n) = nullptr;
    uint16_t everyMs = 0;
    bool toEnd = false;
    uint16_t mostHoldUs = 0;
};
constexpr Part kSongs[] = {
    {"DEMO", kSongSecs, [](Panel& p) { song(p, "DEMO"); }, fillHalf, 1000},
    {"NIGHT MAP", kSongSecs, [](Panel& p) { song(p, "NIGHT MAP"); }, fillHalf, 1000},
    {"TWO WEATHERS", kSongSecs, [](Panel& p) { song(p, "TWO WEATHERS"); }, fillHalf, 1000},
    {"RUSH HOUR", kSongSecs, [](Panel& p) { song(p, "RUSH HOUR"); }, fillHalf, 1000},
    {"FAULT LINE", kSongSecs, [](Panel& p) { song(p, "FAULT LINE"); }, fillHalf, 1000},
    {"SUNDAY RADIO", kSongSecs, [](Panel& p) { song(p, "SUNDAY RADIO"); }, fillHalf, 1000},
    // may take more than others: tools/board_cost.py STARTER_MORE
    {"KITE SEASON", kSongSecs, [](Panel& p) { song(p, "KITE SEASON"); }, fillHalf, 1000},
    {"LEMON SODA", kSongSecs, [](Panel& p) { song(p, "LEMON SODA"); }, fillHalf, 1000},
};
// With all of live input: beside the same songs in kSongs, and FULL MIX, PLAIN
void withLive(Panel& p) {
    stop(p);
    makeLiveLanes(p.pj);
    app::refreshIdle(p.pj);
    play(p);
}
void fullMix(Panel& p) {
    stop(p);
    app::makeStressProject(p.pj);
    fullMixFx(p.pj);
    app::refreshIdle(p.pj);
    play(p);
}
void live(Panel& p, const char* name) {
    song(p, name);
    withLive(p);
}
constexpr Part kLive[] = {
    {"KITE SEASON, LIVE", kSongSecs, [](Panel& p) { live(p, "KITE SEASON"); }, fillHalf, 1000},
    {"LEMON SODA, LIVE", kSongSecs, [](Panel& p) { live(p, "LEMON SODA"); }, fillHalf, 1000},
    {"RUSH HOUR, LIVE", kSongSecs, [](Panel& p) { live(p, "RUSH HOUR"); }, fillHalf, 1000},
    {"FULL MIX, PLAIN", kSongSecs, fullMix, fillHalf, 1000},
    {"FULL MIX, LIVE", kSongSecs,
     [](Panel& p) {
         fullMix(p);
         withLive(p);
     },
     fillHalf, 1000},
};
constexpr Part kMoves[] = {
    {"PLATE SIZE", 20, reverbSize<1>, sweepFirst, 80},
    {"HALL SIZE", 20, reverbSize<0>, sweepFirst, 80},
    {"PUNCH TAPE", 24, tape, tapePunch, 50},
    {"CARDS", 60, table, land, 2000},
    {"PRESETS SCROLLED", 40, presetsAll, scroll, 400},
    {"KITS", 60, kits, nextKit, 5000},
    {"SONGS LOADED AND UNDONE", kLoadSecs, demoAgain, loadAndUndo, 1000},
    {"ROUND", 400, round, nullptr, 0, true},
    {"SIX KNOBS RECORDED", 20, record, sixKnobs, 60},
    {"SIX KNOBS PLAYED BACK", 20, playBack},
};
constexpr Part kAtOnce[] = {
    {"SONG KNOBS", 40, songKnobs},
    {"SONG KNOBS AND PEDAL", 60, withPedal, pedalSweep, 8},
};
constexpr Part kVending[] = {{"VENDING MACHINE", 20, [](Panel& p) { song(p, "VENDING MACHINE"); }}};
constexpr Part kMirror[] = {{"MIRROR BALL", 20, [](Panel& p) { song(p, "MIRROR BALL"); }}};
// WET at a half; its `last` last knobs at their far end.
void put(fx::lane::Record& r, core::UnitId id, int model, int last = 0) {
    const fx::lane::EffectDesc* d = fx::lane::find(id);
    if (!d) return;
    r.effect = d->id;
    fx::lane::defaults(*d, r.v);
    r.v[fx::lane::MODEL] = (int16_t)(model < d->nModels ? model : 0);
    r.v[fx::lane::WET] = 500;
    for (int k = d->nParams - last; k < d->nParams; ++k)
        r.v[k] = 2 * r.v[k] > d->params[k].lo + d->params[k].hi ? d->params[k].lo : d->params[k].hi;
}
// On the first `lanes` lanes.
struct SlotLoad {
    const char* name;
    uint8_t lanes;
    uint8_t model;
    core::UnitId fx[cap::kLaneFx];
    uint8_t last = 0;
};
constexpr SlotLoad kSlotLoads[] = {
    {"NO SLOTS", 0, 0, {}},
    {"CRUSH", 1, 0, {core::unit::LaneCrush}},
    {"DELAY DIGITAL", 1, 0, {core::unit::LaneDelay}},
    {"DELAY TAPE", 1, 1, {core::unit::LaneDelay}},
    {"DELAY LORES", 1, 2, {core::unit::LaneDelay}},
    {"CHORUS", 1, 0, {core::unit::LaneChorus}},
    {"ROOM", 1, 0, {core::unit::LaneRoom}},
    {"PHASER", 1, 0, {core::unit::LanePhaser}},
    {"STUTTER", 1, 0, {core::unit::LaneStutter}},
    {"RESONATOR", 1, 0, {core::unit::LaneResonator}},
    {"BAD LINE", 1, 0, {core::unit::LaneBadLine}},
    {"ICE", 1, 0, {core::unit::LaneIce}},
    {"LAMP", 1, 0, {core::unit::LaneLamp}},
    {"SINGER", 1, 0, {core::unit::LaneSinger}},
    {"CREASE", 1, 0, {core::unit::LaneCrease}},
    {"SHORTWAVE", 1, 0, {core::unit::LaneShortwave}},
    {"SHORTWAVE, 3 LANES", 3, 0, {core::unit::LaneShortwave}},
    {"VOICE TUNE", 1, 0, {core::unit::LaneVoiceTune}},
    {"VOICE TUNE, 3 LANES", 3, 0, {core::unit::LaneVoiceTune}},
    {"LAMP CREASE SINGER", 1, 0, {core::unit::LaneLamp, core::unit::LaneCrease, core::unit::LaneSinger}},
    {"CHORUS COMB", 1, 2, {core::unit::LaneChorus}},
    {"CRUSH, COMPAND", 1, 0, {core::unit::LaneCrush}, 1},
    {"DELAY, SPREAD AND SMEAR", 1, 0, {core::unit::LaneDelay}, 2},
    {"ICE, TONE", 1, 0, {core::unit::LaneIce}, 1},
    {"PHASER, STAGES", 1, 0, {core::unit::LanePhaser}, 1},
    {"RESONATOR, DETUNE", 1, 0, {core::unit::LaneResonator}, 1},
    {"ROOM, DIFFUSION", 1, 0, {core::unit::LaneRoom}, 1},
    {"STUTTER, LUCK", 1, 0, {core::unit::LaneStutter}, 1},
    {"BAD LINE, LUCK", 1, 0, {core::unit::LaneBadLine}, 1},
    {"CRUSH DELAY ROOM", 1, 0, {core::unit::LaneCrush, core::unit::LaneDelay, core::unit::LaneRoom}},
    {"CRUSH DELAY ROOM, 2 LANES", 2, 0, {core::unit::LaneCrush, core::unit::LaneDelay, core::unit::LaneRoom}},
    {"CRUSH DELAY ROOM, 3 LANES", 3, 0, {core::unit::LaneCrush, core::unit::LaneDelay, core::unit::LaneRoom}},
    {"DELAY, 5 LANES", 5, 0, {core::unit::LaneDelay}},
    {"DELAY, 10 LANES", cap::kLanes, 0, {core::unit::LaneDelay}},
    {"ROOM, 5 LANES", 5, 0, {core::unit::LaneRoom}},
    {"NO SLOTS AGAIN", 0, 0, {}},   // clears the delay lines the parts before left full, 2 KB a block
};
constexpr int kSlotParts = (int)(sizeof(kSlotLoads) / sizeof(kSlotLoads[0])), kSlotSecs = 12;
struct SlotPartList {
    Part part[kSlotParts];
};
constexpr SlotPartList slotPartList() {
    SlotPartList l{};
    for (int i = 0; i < kSlotParts; ++i) {
        l.part[i].name = kSlotLoads[i].name;
        l.part[i].secs = kSlotSecs;
        l.part[i].open = [](Panel& p) { play(p); };
    }
    return l;
}
constexpr SlotPartList kSlotList = slotPartList();
constexpr int kTwelveLanes = cap::kLaneFxRunning / cap::kLaneFx;
void twelve(Panel& p, const char* name) {
    constexpr core::UnitId kFx[cap::kLaneFx] = {core::unit::LaneAmp, core::unit::LaneRoom, core::unit::LaneRoom};
    song(p, name);
    // the song's own effects would take the places of the twelve
    for (app::Sound& s : p.pj.sounds) s.slots = {};
    for (int l = 0; l < kTwelveLanes; ++l) {
        fx::lane::Settings s = {};
        for (int k = 0; k < cap::kLaneFx; ++k) put(s.rec[k], kFx[k], 0);
        p.pj.sounds[l].slots = s;
    }
}
constexpr Part kTwelve[] = {
    {"VENDING MACHINE", 30, [](Panel& p) { twelve(p, "VENDING MACHINE"); }},
    {"MIRROR BALL", 30, [](Panel& p) { twelve(p, "MIRROR BALL"); }},
    {"KITE SEASON", 30, [](Panel& p) { twelve(p, "KITE SEASON"); }},
};
void turnTwo(Panel& p, int n) {
    for (int k = 0; k < 2; ++k) p.ui.turn(k, (n / kSweep) % 2 ? -3 : 3);
}
// On the first lane. A build without the effect leaves the slot free.
template <int Model>
void placeOf(Panel& p, core::UnitId id) {
    song(p, "VENDING MACHINE");
    laneTap(p.ui, 0);
    fx::lane::Settings s = {};
    put(s.rec[0], id, Model);
    p.pj.sounds[0].slots = s;
    page(p, app::Key::ModK);
}
void turnPage(Panel& p, int n) { p.ui.turn((n / kSweep) % cap::kPageKnobs, (n / kSweep) % 2 ? -1 : 1); }
#define DBOY_PLACE(name, id, model) \
    {name "'S PLACE", 15, [](Panel& p) { placeOf<model>(p, core::unit::id); }, turnPage, 30}
constexpr Part kNewFx[] = {DBOY_PLACE("CRUSH", LaneCrush, 0),
                           DBOY_PLACE("DELAY", LaneDelay, 0),
                           DBOY_PLACE("CHORUS", LaneChorus, 0),
                           DBOY_PLACE("COMB", LaneChorus, 2),
                           DBOY_PLACE("ROOM", LaneRoom, 0),
                           DBOY_PLACE("AMP", LaneAmp, 0),
                           DBOY_PLACE("PHASER", LanePhaser, 0),
                           DBOY_PLACE("STUTTER", LaneStutter, 0),
                           DBOY_PLACE("RESONATOR", LaneResonator, 0),
                           DBOY_PLACE("BAD LINE", LaneBadLine, 0),
                           DBOY_PLACE("ICE", LaneIce, 0),
                           DBOY_PLACE("LAMP", LaneLamp, 0),
                           DBOY_PLACE("CREASE", LaneCrease, 0),
                           DBOY_PLACE("SINGER", LaneSinger, 0),
                           DBOY_PLACE("SHORTWAVE", LaneShortwave, 0),
                           DBOY_PLACE("VOICE TUNE", LaneVoiceTune, 0)};
constexpr int kWorldRow = 4;   // a World's own knobs are the row under the screen
void turnDepot(Panel& p, int n) {
    p.ui.turn(kWorldRow + (n / kSweep) % cap::kWorldKnobs, (n / (cap::kWorldKnobs * kSweep)) % 2 ? -4 : 4);
}
// The depot in a slot no lane plays, every lane with steps riding it, its page open. A build without RIDE plays the
// song as it is.
void depot(Panel& p, const char* name) {
    song(p, name);
    int slot = 0;
    for (const app::Ground& g : p.pj.grounds)
        for (const app::LaneHead& h : g.lanes)
            if (app::heardFrom(h) == app::SRC_WORLD && h.world == 0) slot = 1;
    for (app::Ground& g : p.pj.grounds) {
        app::WorldSetup& w = g.worlds[slot];
        w = app::WorldSetup{};
        w.type = core::unit::Switchyard;
        w.hear = app::kHearNone;
        for (int k = 0; k < cap::kWorldKnobs; ++k)
            w.knobs[k] = worlds::switchyard::kPreset[worlds::switchyard::kShiftChange].knobs[k];
        for (app::LaneHead& h : g.lanes)
            if (app::heardFrom(h) == app::SRC_STEPS || app::heardFrom(h) == app::SRC_PHRASE) app::setRide(h, slot + 1);
    }
    page(p, app::Key::Osc1);
    if (p.ui.worldPage().slot() != slot) tap(p.ui, app::Key::Right);
}
// The most lines a World can ask for.
constexpr int kDoorSecs = 30, kDoorA = 0, kDoorB = 1, kDoorC = 4, kCutKnob = kWorldRow + 2;
void doorsDown(Panel& p) {
    play(p);
    shiftTap(p.ui, app::Key::Osc1);   // the lane keys are its doors
    for (int i = 0; i < kSweep; ++i) p.ui.turn(kCutKnob, 1);
    p.ui.layerDown(kDoorA);
    p.ui.layerDown(kDoorB);
}
void doors(Panel& p, int n) {   // every second
    if (n < kDoorSecs - 2) {
        if (n % 2) p.ui.layerDown(kDoorC);
        else p.ui.layerUp(kDoorC);
    }
    if (n == kDoorSecs * 2 / 3) p.ui.keyDown(app::Key::Fill);
    if (n != kDoorSecs - 2) return;
    p.ui.keyUp(app::Key::Fill);
    for (const int door : {kDoorA, kDoorB, kDoorC}) p.ui.layerUp(door);
}
#define DBOY_DEPOT(name) \
    {name ", DEPOT", 24, [](Panel& p) { depot(p, name); }}, {name ", DEPOT TURNED", 24, play, turnDepot, 50}, { \
        name ", DOORS HELD", kDoorSecs, doorsDown, doors, 1000 \
    }
constexpr Part kNewWorld[] = {DBOY_DEPOT("VENDING MACHINE"), DBOY_DEPOT("RUSH HOUR"), DBOY_DEPOT("DEPOT CAT")};
// A build without the engine changes nothing.
void allOn(Panel& p, core::UnitId id, const char* preset) {
    if (const engines::EngineDesc* d = engines::find(id)) {
        const int16_t* v = engines::presetValues(*d, preset);
        for (app::Sound& s : p.pj.sounds) {
            if (s.engine == core::unit::Sampler) continue;
            app::makeSound(s, id, engines::paramsOf);
            if (v)
                for (int k = 0; k < d->nParams; ++k) s.params[k] = v[k];
        }
        app::refreshIdle(p.pj);
    }
    play(p);
}
#define DBOY_ALL_ON(name, id) {"SYNTHS ON " name, 15, [](Panel& p) { allOn(p, id, name); }}
void excitePage(Panel& p) {
    laneTap(p.ui, 4);
    page(p, app::Key::Flt1);
    play(p);
}
// PRESS and PLACE
void drive(Panel& p, int n) {
    for (int k = 1; k <= 2; ++k) p.ui.turn(k, (n / kSweep) % 2 ? -3 : 3);
}
// every note starts from silence, a BOW note's costliest block
void fromSilence(Panel& p) {
    allOn(p, core::unit::Bow, "CELLO");
    for (app::Sound& s : p.pj.sounds)
        if (s.engine == core::unit::Bow) s.params[engines::bow::RELEASE] = 5;
}
void cardBasses(Panel& p) {
    constexpr int kFirst = 32009, kBasses = 6;   // ids-ok: content/engines, Arco Night to Reed Buzz Bass
    allOn(p, core::unit::Bow, "CELLO");
    int n = 0;
    for (app::Sound& s : p.pj.sounds) {
        const int id = kFirst + n % kBasses;
        if (s.engine != core::unit::Bow || !app::presetLoad(id) ||
            !app::applyPresetSound(s.engine, s.params, s.colour, id, &s.trim))
            continue;
        app::applyPresetMovers(s.movers, id);
        ++n;
    }
    app::refreshIdle(p.pj);
}
constexpr int kTypeKnob = 3, kTypeSecs = 24, kTypeMs = 500;
void typeHeld(Panel& p) {
    song(p, "KITE SEASON");
    laneTap(p.ui, 4);
    page(p, app::Key::PartK);
    p.ui.keyDown(app::Key::Spare);
}
void everyType(Panel& p, int n) {
    const int stops = app::presetEngineCount();
    if (n == kTypeSecs * 1000 / kTypeMs - 1) p.ui.keyUp(app::Key::Spare);
    else p.ui.turn(kTypeKnob, n / stops % 2 ? 1 : -1);
}
constexpr Part kNewEngine[] = {DBOY_ALL_ON("PIPE", core::unit::String),
                               DBOY_ALL_ON("CELLO", core::unit::Bow),
                               {"CELLO, PRESS AND PLACE", 15, excitePage, drive, 20},
                               DBOY_ALL_ON("REED", core::unit::Bow),
                               DBOY_ALL_ON("FLUTE", core::unit::Bow),
                               {"CELLO FROM SILENCE", 15, fromSilence},
                               {"FERRY REEL", kSongSecs, [](Panel& p) { song(p, "FERRY REEL"); }, fillHalf, 1000},
                               {"THE CARD'S BOWED BASSES", 15, cardBasses},
                               {"TYPE, EVERY ENGINE", kTypeSecs, typeHeld, everyType, kTypeMs}};
constexpr int kKeysLane = 4, kHeld = 5;   // one hand
void keysOn(Panel& p) {
    song(p, "KITE SEASON");
    laneTap(p.ui, kKeysLane);
    page(p, app::Key::Flt1);
    shiftTap(p.ui, app::Key::Osc2);
}
void holdNotes(Panel& p, int n) {
    if (n % 2) {
        turnTwo(p, n);
        return;
    }
    const int at = n / 2;
    if (at >= kHeld) p.ui.layerUp((at - kHeld) % app::PlayKeys::kNotes);
    p.ui.layerDown(at % app::PlayKeys::kNotes);
}
void letNotesGo(Panel& p) {
    for (int k = 0; k < app::PlayKeys::kNotes; ++k) p.ui.layerUp(k);
}
void lightAll(Panel& p) {
    letNotesGo(p);
    tap(p.ui, app::Key::Add);
    for (int k = 0; k < app::PlayKeys::kNotes; ++k) laneTap(p.ui, k);
}
void takeNotes(Panel& p) {
    tap(p.ui, app::Key::Add);   // the lights out
    tap(p.ui, app::Key::Rec);
}
void playNotes(Panel& p, int n) { laneTap(p.ui, n * 3 % app::PlayKeys::kNotes); }
constexpr Part kKeys[] = {
    {"KEYS, FIVE NOTES HELD", 30, keysOn, holdNotes, 100},
    {"KEYS, EIGHT LIT", 30, lightAll, turnTwo, 20},
    {"KEYS, RECORDED", 24, takeNotes, playNotes, 170},
};
// FILL over the full mix, whose scene locks every other step. The bar's last step gets the locks of the one before it
void everyFill(Panel& p, int key, int scale) {
    stop(p);
    app::Ground& g = p.pj.grounds[0];
    for (int i = 0; i < g.nLocks; ++i) {   // adding one may move the rest up
        const app::StepLock l = g.locks[i];
        if (l.pos % cap::kMaxSteps == cap::kStepsPerBar - 2) app::setLock(g, l.pos + 1, l.key, l.value);
    }
    p.pj.key = (uint8_t)key;
    p.pj.scale = (uint8_t)scale;
    play(p);
    p.ui.keyDown(app::Key::Fill);
}
constexpr int kFillSecs = 20;
void fillUp(Panel& p, int n) {
    if (n == kFillSecs - 1) p.ui.keyUp(app::Key::Fill);
}
// Each note written under one chord and played under another: the costliest note to read.
void everyFillAway(Panel& p) {
    stop(p);
    p.pj.key = 4;   // E
    p.pj.scale = app::kScaleMinor;
    app::Ground& g = p.pj.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) {
        g.lanes[l].pitch = (uint8_t)app::Follow::Chord;
        app::homeLane(p.pj, g, l);
        for (int i = 0; i < g.lanes[l].len; ++i)
            if (app::stepOn(app::stepAt(g, l, i))) app::setStepNotch(p.pj, g, l, i, i % cap::kLanes);
    }
    for (app::ChordSlot& c : g.prog.slots) c.degree = (uint8_t)((c.degree + 3) % 7);   // a fourth up
    everyFill(p, p.pj.key, p.pj.scale);
}
constexpr Part kFills[] = {
    {"EVERY FILL, NO SCALE", kFillSecs, [](Panel& p) { everyFill(p, 0, 0); }, fillUp, 1000},
    {"EVERY FILL, E MINOR", kFillSecs, [](Panel& p) { everyFill(p, 4, app::kScaleMinor); }, fillUp, 1000},   // E
    {"EVERY FILL, CHORDS AWAY", kFillSecs, everyFillAway, fillUp, 1000},
};
// In the slot the lanes play: the knob that picks a World would put its list over the page.
void eachWorld(Panel& p, int n) {
    const worlds::WorldDesc* d = worlds::atPlace(1 + n % worlds::places());
    app::WorldSetup& w = p.pj.grounds[p.tp.pat].worlds[p.ui.face()];
    // a knob's middle
    for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->presets ? d->preset[0].knobs[k] : 64;
    w.type = d->id;
}
// The two costliest Worlds, twice, at the fastest tempo; each hears the one before it, so under TEMP one turn gives all
// of them a home copy.
void fourWorlds(Panel& p) {
    song(p, "RUSH HOUR");
    app::Ground& g = p.pj.grounds[p.tp.pat];
    g.bpm = app::lim::kBpm.hi;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        const worlds::WorldDesc* d = worlds::find(s % 2 ? core::unit::Tombola : core::unit::Fireflies);
        app::WorldSetup& w = g.worlds[s];
        w = app::WorldSetup{};
        w.type = d->id;
        w.seed = 77u + (uint32_t)s;
        w.hear = s ? (uint8_t)(s - 1) : app::kHearNone;
        for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->preset[0].knobs[k];
    }
    for (int l = 0; l < 2 * cap::kWorldSlots && l < cap::kLanes; ++l)
        app::intoWorld(g.lanes[l], l % cap::kWorldSlots, l / cap::kWorldSlots, app::COMB_BOTH);
    page(p, app::Key::Osc1);
    play(p);
}
void tempOverFour(Panel& p, int n) {
    if (n % 32 == 0) p.ui.keyDown(app::Key::StepK);
    if (n % 32 < 28) p.ui.turn(kWorldRow, n % 8 < 4 ? 3 : -3);
    if (n % 32 == 28) p.ui.keyUp(app::Key::StepK);
}
constexpr Part kWorlds[] = {
    {"WORLD, EACH IN TURN", 60,
     [](Panel& p) {
         song(p, "TWO WEATHERS");
         page(p, app::Key::Osc1);
     },
     eachWorld, 4000},
    {"FOUR WORLDS", 32, fourWorlds},
    {"FOUR WORLDS, TEMP", 32, fourWorlds, tempOverFour, 250},
};
void sampleSounds(Panel& p, const char* name) {
    song(p, name);
    int lane = 0;
    while (lane < cap::kLanes && p.pj.sounds[lane].engine != core::unit::Sampler) ++lane;
    // without the card's kit no lane may play a sample
    if (lane == cap::kLanes) app::makeSound(p.pj.sounds[lane = 0], core::unit::Sampler, engines::paramsOf);
    laneTap(p.ui, lane);
    page(p, app::Key::PartK);
}
constexpr int kBankKnob = 0, kCategoryKnob = 1, kScrollKnob = 4;
void scrollList(Panel& p, int n) { sweep(p, kScrollKnob, n); }
void turnCategory(Panel& p, int n) { sweep(p, kCategoryKnob, n); }
void oneRole(Panel& p) {
    sampleSounds(p, "RUSH HOUR");
    for (int i = 0; i < kSweep; ++i) p.ui.turn(kCategoryKnob, -1);
    p.ui.turn(kBankKnob, 1);
}
void roles(Panel& p, int n) {
    if (n % kSweep == kSweep - 1) p.ui.turn(kBankKnob, 1);
    else scrollList(p, n);
}
void rushSounds(Panel& p) { sampleSounds(p, "RUSH HOUR"); }
// a row at a time, each long enough to play in the beat, and now and then the next category
constexpr int kTryMs = 800;
void tryRows(Panel& p, int n) { p.ui.turn(n % 12 == 11 ? kCategoryKnob : kScrollKnob, 1); }
constexpr Part kSampleLists[] = {
    {"SOUNDS, ONE CATEGORY", 30, rushSounds, scrollList, 100},
    {"SOUNDS, CATEGORIES", 36, rushSounds, turnCategory, 300},
    {"SOUNDS, ONE ROLE", 36, oneRole, roles, 100},
};
// The sockets cabled into each other. The settings last this run only: it writes no CABLES.TXT.
void pulsesOut(Panel& p, uint8_t rate) {   // a place in wires::kRate
    p.tp.wires.set(app::Wire::RateIn, rate);
    p.tp.wires.set(app::Wire::RateOut, rate);
}
void tenLanes(Panel& p) {
    stop(p);
    load(p, app::kEmptyRow);
    everyLane(p);
    app::Ground& g = p.pj.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) {
        p.pj.sounds[l].midiCh = (uint8_t)(l + 1);
        for (int i = 0; i < g.lanes[l].len; ++i)
            app::setStepOn(app::stepAt(g, l, i), i % cap::kStepsPerBeat == l % cap::kStepsPerBeat);
    }
    app::refreshIdle(p.pj);
    p.tp.wires.reset();
    pulsesOut(p, 1);
    play(p);
}
constexpr Part kCables[] = {
    {"CABLES, 2 A BEAT", 60, tenLanes},
    {"CABLES, 24 A BEAT", 30, [](Panel& p) { pulsesOut(p, 4); }},
    {"CABLES, ITS PAGE", 30,
     [](Panel& p) {
         p.ui.debugFirstPages();
         shiftTap(p.ui, app::Key::File);
     }},
};
constexpr Part kUnplugged[] = {
    // 1: FOLLOW
    {"SYNC IN, EMPTY", 60,
     [](Panel& p) {
         stop(p);
         p.tp.wires.reset();
         p.tp.wires.set(app::Wire::PulsesIn, 1);
         play(p);
     }},
};
constexpr int kNewSecs = 15;
void strips(Panel& p, bool cutOnly) {
    for (app::Sound& s : p.pj.sounds) {
        s.colour[engines::colour::LOW_CUT] = 120;   // Hz; below: tenths of a dB, percent
        if (cutOnly) continue;
        s.colour[engines::colour::TILT] = 20;
        s.colour[engines::colour::WIDTH] = 150;
    }
}
void mixOwn(Panel& p) {
    int16_t(&v)[app::kPunchValues] = p.pj.fx.punch;
    v[app::kPunchModel] = 0;   // FILTER
    // 64 is their middle
    for (const int k : {app::kPunchAmount, app::kPunchLow, app::kPunchMid, app::kPunchHigh, app::kPunchTilt}) v[k] = 84;
    // of 127
    for (const int k : {app::kPunchLowCut, app::kPunchMonoLow, app::kPunchKeepLow, app::kPunchDrive, app::kPunchBits,
                        app::kPunchRate, app::kPunchGritMix, app::kPunchInto})
        v[k] = 50;
    constexpr int kActive = 0, kMix = 6, kLowCut = 7;   // COMP's places in app/FxParams.cpp
    p.pj.fx.comp[kActive] = 1;
    p.pj.fx.comp[kMix] = p.pj.fx.comp[kLowCut] = 80;
    p.pj.fx.comp[app::kFxDuckTails] = p.pj.fx.comp[app::kFxDuckDepth] = 127;
}
void goldMovers(Panel& p) {
    constexpr uint8_t kTo[cap::kMovers] = {app::MIX_FILTER, app::MIX_WIDTH, app::MIX_LOW, app::MIX_INTO};
    for (int i = 0; i < cap::kMovers; ++i) {
        app::Mover& m = p.pj.mixMovers[i];
        m = app::Mover{};
        m.source = (uint8_t)(app::MSRC_WAVE + i);
        m.target = kTo[i];
        m.depth = app::kMoverDepth / 2;
        m.rate = -300;   // 3 Hz
    }
}
void kite(Panel& p) { song(p, "KITE SEASON"); }
void loopIn(Panel& p) {   // the built-in samples, so the card's kit doesn't matter
    stop(p);
    for (int l = 0; l < cap::kLanes; ++l) {
        app::Sound& s = p.pj.sounds[l];
        app::makeSound(s, core::unit::Sampler, engines::paramsOf);
        app::defaultSampler(s.params);
        int16_t* const sample = s.params + app::lanePageIndex(app::PG_SMP) * app::kParamsPerPage;
        sample[0] = (int16_t)l;
        sample[3] = 2;   // PLAY at LOOP
        s.params[app::lanePageIndex(app::PG_LOOP) * app::kParamsPerPage + app::LP_IN] = 64;
    }
    app::refreshIdle(p.pj);
    play(p);
}
void struck(Panel& p, core::UnitId id, int from) {
    stop(p);
    const engines::EngineDesc* d = engines::find(id);
    for (app::Sound& s : p.pj.sounds) {
        if (!d || s.engine == core::unit::Sampler) continue;
        app::makeSound(s, id, engines::paramsOf);
        // (not ENVELOPE: the part stays comparable with earlier cards)
        const bool shaped = d->params[d->nParams - 1].show == core::Display::MsRings;
        for (int k = from; k < d->nParams - (shaped ? engines::amp::kKnobs : 0); ++k)
            s.params[k] = (int16_t)(d->params[k].hi * 3 / 4);
    }
    app::refreshIdle(p.pj);
    play(p);
}
constexpr Part kNewKnobs[] = {
    {"AS IT IS", kNewSecs, kite},
    {"LANES' LOW CUT", kNewSecs, [](Panel& p) { strips(p, true); }},
    {"LANES' LOW CUT, TILT, WIDTH", kNewSecs, [](Panel& p) { strips(p, false); }},
    {"THE MIX'S OWN", kNewSecs,
     [](Panel& p) {
         kite(p);
         mixOwn(p);
     }},
    {"FOUR GOLD MOVERS", kNewSecs,
     [](Panel& p) {
         kite(p);
         goldMovers(p);
     }},
    {"ALL OF THESE", kNewSecs,
     [](Panel& p) {
         strips(p, false);
         mixOwn(p);
     }},   // the movers are still on
    {"LOOP IN, EVERY LANE", kNewSecs,
     [](Panel& p) {
         kite(p);
         loopIn(p);
     }},
    {"MODAL, STRUCK AGAIN", kNewSecs,
     [](Panel& p) {
         kite(p);
         struck(p, core::unit::Modal, engines::modal::BOUNCE);
     }},
    {"STRING, STRUCK AGAIN, BOXED", kNewSecs, [](Panel& p) { struck(p, core::unit::String, engines::string::BOUNCE); }},
    {"FM, HELD AND BENT", kNewSecs, [](Panel& p) { struck(p, core::unit::Fm, engines::fm::IDX_HOLD); }},
    {"DRIVE, EVERY LANE", kNewSecs,
     [](Panel& p) {
         kite(p);
         for (app::Sound& s : p.pj.sounds) s.colour[engines::colour::DRIVE] = 500;
     }},
    {"FILTER, EVERY LANE", kNewSecs,
     [](Panel& p) {
         kite(p);
         for (app::Sound& s : p.pj.sounds) s.colour[engines::colour::FILTER] = -300;
     }},
    {"LOOP IN, CUTOFF AT 60", kNewSecs,   // beside LOOP IN, EVERY LANE
     [](Panel& p) {
         kite(p);
         loopIn(p);
         for (app::Sound& s : p.pj.sounds) s.params[app::lanePageIndex(app::PG_SFLT) * app::kParamsPerPage + 1] = 60;
     }},
};
// Songs saved and loaded while one plays. A press has a pass to itself: the row is found in an earlier step
constexpr int kSaveEvery = 6;
// in step `at`, and again in the next if the panel asks: sooner counts as a bounce
void press(Panel& p, int n, int at, bool save) {
    if (n % kSaveEvery != at && !(n % kSaveEvery == at + 1 && p.ui.asking())) return;
    if (save) shiftTap(p.ui, app::Key::Ok);
    else tap(p.ui, app::Key::Ok);
    play(p);
}
// never past the first empty slot: EXPORT is after it
void saveInto(Panel& p, int n, int slot) {
    if (n % kSaveEvery == 0) toRow(p, slot);
    press(p, n, kSaveEvery / 2, true);
}
void loadTwo(Panel& p, int n, int a, int b) {
    if (n % kSaveEvery == 0) toRow(p, n / kSaveEvery % 2 ? b : a);
    press(p, n, kSaveEvery / 2, false);
}
void leaveChanged(Panel& p, int n) {
    if (n % kSaveEvery == 0) {
        page(p, app::Key::Flt1);
        p.ui.turn(0, n / kSaveEvery % 4 < 2 ? 3 : -3);
    }
    if (n % kSaveEvery == 1) toRow(p, n / kSaveEvery % 2);
    press(p, n, kSaveEvery - 2, false);
}
// The Starter takes the first free slot.
void leaveWritten(Panel& p, int n) {
    const int at = n % (2 * kSaveEvery);
    if (at < kSaveEvery) loadTwo(p, at, starterRow("KITE SEASON"), 0);
    if (at == kSaveEvery - 1) {
        page(p, app::Key::Sub);
        shiftTap(p.ui, app::Key::Sub);
        laneTap(p.ui, 2);
    }
    if (at >= kSaveEvery) loadTwo(p, at - kSaveEvery, 1, 1);
}
void openOnce(Panel& p, int n) {
    if (n == kSaveEvery / 2) page(p, app::Key::File);
}
constexpr Part kSaves[] = {
    {"KEPT WHILE IT PLAYS", 40, play,
     [](Panel& p, int n) {
         if (n == 1) page(p, app::Key::Flt1);
         if (n < 10) p.ui.turn(0, 1);
     },
     1000},
    {"PROJECTS AFTER A KEEP", 12, play, openOnce, 1000},
    {"SAVE KITE SEASON", 30, [](Panel& p) { song(p, "KITE SEASON"); }, [](Panel& p, int n) { saveInto(p, n, 0); },
     1000},
    {"SAVE VENDING MACHINE", 30, [](Panel& p) { song(p, "VENDING MACHINE"); },
     [](Panel& p, int n) { saveInto(p, n, 1); }, 1000},
    {"LOAD SAVED SONGS", 60, play, [](Panel& p, int n) { loadTwo(p, n, 0, 1); }, 1000},
    {"LOAD STARTERS", 60, play,
     [](Panel& p, int n) { loadTwo(p, n, starterRow("KITE SEASON"), starterRow("VENDING MACHINE")); }, 1000},
    {"SONGS LEFT WITH CHANGES", 56, play, leaveChanged, 1000},
    {"NEW NOTES, LEFT", 48, play, leaveWritten, 1000},
};
constexpr Part kOpens[] = {
    {"PROJECTS FIRST", 12, play, openOnce, 1000},
    {"THEN A SAVE", 30, play, [](Panel& p, int n) { saveInto(p, n, 0); }, 1000},
};
// What 1.1 adds, over songs that are full without it. The two LIVE lanes are the last two (LoadScenes.h).
constexpr int kLiveLane = app::kSounds - 2, kWhenKnob = 1, kMakesKnob = 2, kBarsKnob = 7, kVaryKnob = 7;
void movedSong(Panel& p) {
    song(p, "LAYAWAY");
    constexpr int8_t kMoves[] = {0, 3, -2, 7, -7, 4};
    p.pj.rowLen = 0;
    for (const int8_t m : kMoves) {
        p.pj.row[p.pj.rowLen] = app::RowSlot{(uint8_t)(p.pj.rowLen % 2), 1, m, 0};
        ++p.pj.rowLen;
    }
    p.pj.rowLoop = true;
    playBack(p);
}
void varyOpen(Panel& p) {
    song(p, "LAYAWAY");
    laneTap(p.ui, 6);
    page(p, app::Key::PartK);
    p.ui.keyDown(app::Key::Spare);
}
constexpr int kVarySecs = 20, kVaryMs = 100;
void vary(Panel& p, int n) {
    if (n == kVarySecs * 1000 / kVaryMs - 5) p.ui.keyUp(app::Key::Spare);
    else if (n < kVarySecs * 1000 / kVaryMs - 5) sweep(p, kVaryKnob, n);
}
void choked(Panel& p) {
    song(p, "KITE SEASON");
    for (int l = 0; l < cap::kLanes; ++l) app::chokeOf(p.pj.sounds[l]) = (int16_t)(1 + l % 2);
    app::refreshIdle(p.pj);
}
// each of its four counters fed by a lane of its own
void fourCounters(Panel& p) {
    live(p, "LEMON SODA");
    for (app::Ground& g : p.pj.grounds)
        for (int c = 1; c < 4; ++c) app::intoWorld(g.lanes[c], cap::kWorldSlots - 1, c, app::COMB_BOTH);
}
void waveOn(Panel& p, int lanes) {
    song(p, "VENDING MACHINE");
    for (app::Sound& s : p.pj.sounds) s.slots = {};
    for (int l = 0; l < lanes; ++l) put(p.pj.sounds[l].slots.rec[0], core::unit::LaneShortwave, 0);
}
// a singer into the line input, twice
void tuneLive(Panel& p) {
    live(p, "LEMON SODA");
    for (int l = kLiveLane; l < kLiveLane + 2; ++l) put(p.pj.sounds[l].slots.rec[0], core::unit::LaneVoiceTune, 0);
}
// all of every lane's movers follow how loud the next lane is
void loudMovers(Panel& p) {
    song(p, "LEMON SODA");
    for (int l = 0; l < cap::kLanes; ++l)
        for (app::Mover& m : p.pj.sounds[l].movers) {
            m = app::Mover{};
            m.source = (uint8_t)(app::MSRC_LOUD + (l + 1) % cap::kLanes);
            m.target = app::MTGT_FILTER;
            m.depth = app::kMoverDepth / 4;
            m.rate = core::kTicksPerBeat;
        }
}
// UNDO of a turn of the player's own sound while the song plays on a slot's kit, a card down that adds to all ten lanes
constexpr int kUndoSecs = 30;
constexpr uint16_t kFarAway = 22;   // its id in content/deck/cards.json
void kitOverSong(Panel& p) {
    song(p, "RUSH HOUR");
    stop(p);
    p.pj.row[0] = app::RowSlot{p.tp.pat, 1, 0, 2};
    p.pj.rowLen = 1;
    p.pj.rowLoop = true;
    p.pj.hand[0] = kFarAway;
    p.ui.undoing().start();   // its first step must not take the slot away too
    playBack(p);
    land(p, 0);
}
void undoUnderKit(Panel& p, int n) {
    constexpr int kPeriod = 6;
    if (n % kPeriod == 2) {
        stop(p);   // under the slot's kit a turn is not kept
        page(p, app::Key::Flt1);
        p.ui.turn(4, 3);
    }
    if (n % kPeriod == 3) playBack(p);
    if (n % kPeriod == 5) tap(p.ui, app::Key::SongK);
}
void hearFirstLane(Panel& p) {
    live(p, "LEMON SODA");
    p.pj.hears = 1;
    p.pj.sounds[kLiveLane].params[engines::live::WHEN] = engines::live::HIT1;
}
void livePage(Panel& p) {
    hearFirstLane(p);
    laneTap(p.ui, kLiveLane);
    page(p, app::Key::Flt1);
}
void recPage(Panel& p) {
    hearFirstLane(p);
    tap(p.ui, app::Key::Lane);
    shiftTap(p.ui, app::Key::Rec);
    p.ui.turn(kBarsKnob, -8);
    p.ui.turn(kBarsKnob, 2);
}
void allKnobs(Panel& p, int n) { p.ui.turn(4 + (n / kSweep) % 4, (n / kSweep) % 8 < 4 ? 1 : -1); }
void recKnobs(Panel& p, int n) { p.ui.turn(kMakesKnob, n % 2 ? -1 : 1); }
// a take kept while the song plays: four bars go to three lanes, the most a lane has steps for; eight stay on one
constexpr int kTakeSecs = 38, kTaken = 24;
constexpr uint16_t kHoldUs = 200;   // docs/BOARD_TESTING.md, the limits of K30
template <int Bars>
void recTake(Panel& p) {
    hearFirstLane(p);
    if (Bars == 3) p.pj.hears = 7;   // a lane with several sounds: a kick alone stays on one lane
    laneTap(p.ui, 3);
    tap(p.ui, app::Key::Lane);
    shiftTap(p.ui, app::Key::Rec);
    p.ui.turn(kMakesKnob, 1);
    p.ui.turn(kBarsKnob, -8);
    p.ui.turn(kBarsKnob, Bars);
}
void keepTake(Panel& p, int n) {
    if (p.ui.mode() != app::Mode::Record) return;   // a build with no recorder
    if (n == 1) tap(p.ui, app::Key::Rec);
    if (n == kTaken) tap(p.ui, app::Key::Ok);
}
// ENVELOPE on the four struck engines in turn, never at rest: ATTACK, DECAY, SUSTAIN, RELEASE.
void envelope(app::Sound& s, int nth, int attack) {
    constexpr struct {
        core::UnitId id;
        const char* preset;
    } kStruck[] = {{core::unit::Drum, "TOM"},
                   {core::unit::Metal, "CYMBAL"},
                   {core::unit::Modal, "BELL"},
                   {core::unit::String, "PLUCK"}};
    const auto& of = kStruck[nth % 4];
    const engines::EngineDesc* const d = engines::find(of.id);
    const int16_t* const v = d ? engines::presetValues(*d, of.preset) : nullptr;
    if (!v) return;
    app::makeSound(s, of.id, engines::paramsOf);
    memcpy(s.params, v, sizeof(int16_t) * d->nParams);
    const int16_t moving[engines::amp::kKnobs] = {(int16_t)attack, 2000, 500, 1500};
    memcpy(s.params + d->nParams - engines::amp::kKnobs, moving, sizeof(moving));
}
// Step i of lane l where `hits` says so, `gate` 32nds of a step long.
template <typename Hits>
void hitsOn(Panel& p, int l, int gate, Hits hits) {
    app::Ground& g = p.pj.grounds[0];
    for (int i = 0; i < g.lanes[l].len; ++i) {
        app::StepCore& s = app::stepAt(g, l, i);
        app::setStepOn(s, hits(i));
        s.gate = app::gateOf(gate);
    }
}
void emptySong(Panel& p) {
    stop(p);
    load(p, app::kEmptyRow);
    everyLane(p);
}
void tenEnvelopes(Panel& p) {
    emptySong(p);
    for (int l = 0; l < cap::kLanes; ++l) {
        envelope(p.pj.sounds[l], l, 40);
        hitsOn(p, l, app::kNewGate, [](int) { return true; });
    }
    app::refreshIdle(p.pj);
    play(p);
}
// Four lanes hold five notes each of the 24 there are. The other six share four, so a note of theirs takes another's
// voice, two or three steps old, in an attack that lasts eight.
void takenRising(Panel& p) {
    constexpr int kHolding = 4, kNotes = app::lim::voicesMax(false), kStruck = cap::kLanes - kHolding;
    emptySong(p);
    for (int l = 0; l < cap::kLanes; ++l) {
        app::Sound& s = p.pj.sounds[l];
        if (l < kStruck) {
            envelope(s, l, 1000);
            hitsOn(p, l, app::kNewGate, [l](int i) { return i % 4 == l % 4; });
            continue;
        }
        app::makeSound(s, core::unit::Fm, engines::paramsOf);
        if (engines::find(core::unit::Fm)) s.params[engines::fm::SUSTAIN] = 500;
        s.voices = kNotes;
        hitsOn(p, l, 2 * kNotes * app::kGatePerStep, [](int i) { return i % 2 == 0; });
    }
    app::refreshIdle(p.pj);
    play(p);
}
constexpr Part kNewest[] = {
    {"LAYAWAY", kSongSecs, [](Panel& p) { song(p, "LAYAWAY"); }, fillHalf, 1000},
    {"RUSH HOUR", kSongSecs, [](Panel& p) { song(p, "RUSH HOUR"); }, fillHalf, 1000},
    {"SUNDAY RADIO", kSongSecs, [](Panel& p) { song(p, "SUNDAY RADIO"); }, fillHalf, 1000},
    {"LEMON SODA, LIVE", kSongSecs, [](Panel& p) { live(p, "LEMON SODA"); }, fillHalf, 1000},
    {"LEMON SODA, LIVE, FOUR COUNTERS", kSongSecs, fourCounters, fillHalf, 1000},
    {"LEMON SODA, LIVE, VOICE TUNE", kSongSecs, tuneLive, fillHalf, 1000},
    {"LEMON SODA, LOUD", kSongSecs, loudMovers, fillHalf, 1000},
    {"KIT, UNDONE UNDER IT", kUndoSecs, kitOverSong, undoUnderKit, 1000},
    {"LIVE'S PAGE", 15, livePage},
    {"LIVE'S PAGE, KNOBS", 20, play, allKnobs, 30},
    {"REC, 2 BARS", 15, recPage},
    {"REC, KNOB", 15, play, recKnobs, 500},
    {"REC, 4 BARS TO 3 LANES", kTakeSecs, recTake<3>, keepTake, 1000, false, kHoldUs},   // app::kRecBars
    {"REC, 8 BARS", kTakeSecs, recTake<4>, keepTake, 1000},
    {"MOVE, A SONG", 40, movedSong},
    {"VARY", kVarySecs, varyOpen, vary, kVaryMs},
    {"CHOKE, TWO GROUPS", 15, choked},
    {"SAMPLES TRIED IN THE BEAT", 36, [](Panel& p) { sampleSounds(p, "KITE SEASON"); }, tryRows, kTryMs, false,
     kHoldUs},
    {"ENVELOPES, TEN LANES", 15, tenEnvelopes, nullptr, 0, false, kHoldUs},
    {"ENVELOPES, TAKEN AS THEY RISE", 15, takenRising, nullptr, 0, false, kHoldUs},
    {"NO SLOTS", 12, [](Panel& p) { waveOn(p, 0); }},
    {"SHORTWAVE", 12, [](Panel& p) { waveOn(p, 1); }},
    {"SHORTWAVE, 3 LANES", 12, [](Panel& p) { waveOn(p, 3); }},
};
// Beside CardTimes.h, which times the card's work and ends the parts that are only that
constexpr int kFilesSecs = 600;
void overSong(Panel& p) { song(p, "LEMON SODA"); }
// before the check, which takes seconds, is through. Its second press has to be past Ui's kForgetBounceMs
template <int Slot>
void saveSoon(Panel& p, int n) {
    if (n == 0) toRow(p, Slot);
    if (n == 1 || (n == 3 && p.ui.asking())) shiftTap(p.ui, app::Key::Ok);
}
void ownSong(Panel& p) {
    stop(p);
    load(p, 0);
    play(p);
}
void turnSound(Panel& p) {
    laneTap(p.ui, 1);
    page(p, app::Key::Flt1);
    p.ui.turn(0, 3);
}
// saved, changed, saved and changed; then the save before is opened
void savedTwice(Panel& p, int n) {
    constexpr int kVersion = 2;
    if (n == 2 || n == 10 || n == 18) turnSound(p);
    if (n == 4 || n == 12) toRow(p, 0);
    if (n == 6 || n == 14) shiftTap(p.ui, app::Key::Ok);
    if (n == 20) {
        toRow(p, 0);
        p.ui.turn(kVersion, -1);
    }
    if (n == 23 || (n == 24 && p.ui.asking())) tap(p.ui, app::Key::Ok);
}
// a take of the first lane, two bars of it, kept
constexpr int kShortTakeSecs = 26, kShortTaken = 18;
template <int Lane>
void shortTake(Panel& p) {
    if (Lane == 3) song(p, "DEMO");   // a song with no name of its own
    p.pj.hears = 1;
    tap(p.ui, app::Key::Lane);
    laneTap(p.ui, Lane);
    shiftTap(p.ui, app::Key::Rec);
    p.ui.turn(kMakesKnob, -1);
    p.ui.turn(kBarsKnob, -8);
    p.ui.turn(kBarsKnob, 2);
}
void keepShort(Panel& p, int n) {
    if (p.ui.mode() != app::Mode::Record) return;
    if (n == 1) tap(p.ui, app::Key::Rec);
    if (n == kShortTaken) tap(p.ui, app::Key::Ok);
}
// the filled dot is held a while before three bars
void keeps(Panel& p, int n, int at) {
    if (n == at) p.ui.keyDown(app::Key::Add);
    if (n != at + 1) return;
    tap(p.ui, app::Key::Ok);
    p.ui.keyUp(app::Key::Add);
}
void soundAndKit(Panel& p, int n) {
    if (n == 1) {
        laneTap(p.ui, 1);
        page(p, app::Key::Flt1);
    }
    keeps(p, n, 2);
    // SAVE stays open while it asks
    if (((n == 5 || n == 6) && p.ui.mode() == app::Mode::Save) || n == 11) tap(p.ui, app::Key::Ok);
    if (n == 7) kits(p);
    keeps(p, n, 8);
    if (n == 13) toRow(p, 2);
    if (n == 15 || (n == 16 && p.ui.asking())) shiftTap(p.ui, app::Key::Ok);
}
constexpr int kTenSongs = 10, kTenSecs = kTenSongs * 2 * kSaveEvery;
void tenSongs(Panel& p, int n) {
    const int i = n / (2 * kSaveEvery), at = n % (2 * kSaveEvery);
    if (at < kSaveEvery) loadTwo(p, at, app::kNewRow + 1 + i, 0);
    else saveInto(p, at - kSaveEvery, 3 + i);
}
void projects(Panel& p) {
    ownSong(p);
    page(p, app::Key::File);
}
void nameTurned(Panel& p, int n) {
    constexpr int kName = 3;
    p.ui.turn(kName, n / kSweep % 2 ? -1 : 1);
}
// each saved song's details, a row that rests at a time, over the song that NAME TURNED left
void tellAll(Panel& p) {
    page(p, app::Key::File);
    p.ui.cardSlots().samplesChanged();   // they are told once, and the parts before have been here
    play(p);
}
void nextRow(Panel& p, int n) {
    if (n && p.ui.slot() < app::kCardSlots) p.ui.turn(4, 1);
}
void toFiles(Panel& p) {
    sounds(p);
    for (int i = 0; i < 60; ++i) p.ui.turn(0, -1);   // FILES is the last stop
}
void filesPage(Panel& p) {
    overSong(p);
    toFiles(p);
}
void marked(app::Ui& ui, app::Key k) {   // the key held, and three bars
    ui.keyDown(k);
    tap(ui, app::Key::Ok);
    ui.keyUp(k);
}
// FILES to a row of a folder, by the panel: one door a step, as each folder is read behind its door
constexpr int kDoorKnob = 1, kRowKnob = 4, kDoorMs = 300, kDoors = 15;
void toFile(Panel& p, const char* folder, const char* name) {
    const app::Dig& d = p.ui.browse().dig();
    if (d.state() != app::Dig::State::Ready) return;
    const char* const at = d.folder();
    const size_t n = strlen(at);
    char door[24] = "";
    if (strcmp(at, folder)) {
        if (n && (strncmp(at, folder, n) || folder[n] != '/')) {
            p.ui.turn(kDoorKnob, -1);
            return;
        }
        const char* const next = folder + (n ? n + 1 : 0);
        for (size_t i = 0; i + 1 < sizeof(door) && next[i] && next[i] != '/'; ++i) door[i] = next[i];
        name = door;
    }
    int row = 0;
    while (row < d.count() && strcmp(d.name(row), name)) ++row;
    if (row == d.count()) return;
    while (d.row() != row) p.ui.turn(kRowKnob, d.row() < row ? 1 : -1);
    if (door[0]) p.ui.turn(kDoorKnob, 1);
}
void moveLarge(Panel& p, int n) {
    if (n < kDoors) toFile(p, CardTimes::kFolder, CardTimes::kLarge);
    if (n == kDoors) marked(p.ui, app::Key::Copy);
    if (n > kDoors && n < 2 * kDoors) toFile(p, CardTimes::kTo, "..");
    if (n == 2 * kDoors) marked(p.ui, app::Key::Paste);
    if (n == 2 * kDoors + 2) tap(p.ui, app::Key::Ok);   // the name it had
}
// WAVs from the card on lanes, then EXPORT, TO SHARE
void packOwn(Panel& p, int n) {
    constexpr int kKind = 6, kKinds = 4;
    const int own = n / (kDoors + 1), at = n % (kDoors + 1);
    if (own < CardTimes::kOwn) {
        if (at == 0) {
            laneTap(p.ui, own);
            toFiles(p);
        } else if (at < kDoors) toFile(p, CardTimes::kFolder, CardTimes::kOwnWav[own]);
        else tap(p.ui, app::Key::Ok);
    } else if (own == CardTimes::kOwn && at == 2) {
        snprintf(p.pj.name, sizeof(p.pj.name), "%s", CardTimes::kFolder);
        toRow(p, app::kCardSlots);
        for (int i = 0; i < kKinds; ++i) p.ui.turn(kKind, 1);
        tap(p.ui, app::Key::Ok);
    }
}
void openPack(Panel& p, int n) {
    if (n < kDoors) toFile(p, CardTimes::kPack, strrchr(CardTimes::kPacked, '/') + 1);
    if (n == kDoors) tap(p.ui, app::Key::Ok);
}
// into a folder, along its rows, and out to the next
void walkFiles(Panel& p, int n) {
    constexpr int kFolder = 1, kScroll = 4, kFast = 5, kPeriod = 80;
    const int at = n % kPeriod;
    if (at == 0) p.ui.turn(kFolder, 1);
    else if (at > 8 && at < 40) p.ui.turn(kScroll, 1);
    else if (at >= 40 && at < 60) p.ui.turn(kFast, 1);
    else if (at == 64) p.ui.turn(kFolder, -1);
    else if (at == 74) p.ui.turn(kScroll, 1);
}
constexpr Part kFiles[] = {
    {"SAVE UNDER THE CHECK", kFilesSecs, overSong, saveSoon<0>, 250},
    {"300 FOLDERS MADE", kFilesSecs, stop},
    {"SAVE UNDER IT, 300 FOLDERS MORE", kFilesSecs, overSong, saveSoon<1>, 250},
    {"FOLDERS TAKEN AWAY", kFilesSecs, stop},
    {"SAVED TWICE, THEN LAST SAVE", 34, ownSong, savedTwice, 1000},
    {"TAKE 1 OF A NEW SONG", kShortTakeSecs, shortTake<3>, keepShort, 1000},
    {"TAKE 2", kShortTakeSecs, shortTake<4>, keepShort, 1000},
    {"A SOUND AND A KIT KEPT", 18, play, soundAndKit, 1000},
    {"TEN SONGS SAVED", kTenSecs, play, tenSongs, 1000},
    {"NAME TURNED", 12, projects, nameTurned, 100},
    {"SONGS' DETAILS, PLAYING", 21, tellAll, nextRow, 600},
    {"ROWS' SAMPLES, PLAYING", kFilesSecs, overSong},
    {"WHO PLAYS IT, PLAYING", kFilesSecs, overSong},
    {"LARGE FILES MADE", kFilesSecs, stop},
    {"A LARGE FILE MOVED, PLAYING", kFilesSecs, filesPage, moveLarge, kDoorMs},
    {"A SONG PACKED, PLAYING", kFilesSecs, overSong, packOwn, kDoorMs},
    {"THE PACK OPENED, PLAYING", kFilesSecs,
     [](Panel& p) {
         song(p, "KITE SEASON");
         toFiles(p);
     },
     openPack, kDoorMs},
    {"FILES AND PACK TAKEN AWAY", kFilesSecs, stop},
    {"1000 NAMES MADE", kFilesSecs, stop},
    {"1000 NAMES READ, PLAYING", kFilesSecs, overSong},
    {"NAMES TAKEN AWAY", kFilesSecs, stop},
    {"FILES, OVER A SONG", 40, filesPage, walkFiles, 60},
};
static_assert(sizeof(kFiles) / sizeof(kFiles[0]) == CardTimes::kTimings, "a part a job");
struct List {
    const Part* part;
    int n;
};
template <SessionParts P, int N>
constexpr List listOf(const Part (&t)[N]) {
    return kPlayed<P> ? List{t, N} : List{nullptr, 0};
}
// by PartTour::Kind
constexpr List kLists[] = {
    listOf<SessionParts::Songs>(kSongs),       listOf<SessionParts::Moves>(kMoves),
    listOf<SessionParts::AtOnce>(kAtOnce),     listOf<SessionParts::Vending>(kVending),
    listOf<SessionParts::Mirror>(kMirror),     listOf<SessionParts::Slots>(kSlotList.part),
    listOf<SessionParts::Twelve>(kTwelve),     listOf<SessionParts::NewFx>(kNewFx),
    listOf<SessionParts::NewWorld>(kNewWorld), listOf<SessionParts::NewEngine>(kNewEngine),
    listOf<SessionParts::Keys>(kKeys),         listOf<SessionParts::Fills>(kFills),
    listOf<SessionParts::Worlds>(kWorlds),     listOf<SessionParts::Lists>(kSampleLists),
    listOf<SessionParts::Cables>(kCables),     listOf<SessionParts::Unplugged>(kUnplugged),
    listOf<SessionParts::NewKnobs>(kNewKnobs), listOf<SessionParts::Saves>(kSaves),
    listOf<SessionParts::Opens>(kOpens),       listOf<SessionParts::Live>(kLive),
    listOf<SessionParts::Newest>(kNewest),     listOf<SessionParts::Files>(kFiles),
};

}   // namespace

void makeAtOnceScene(app::Project& pj) {
    app::makeStressProject(pj);
    pj.rowLoop = true;
    app::rowSlotInsert(pj, 0, 0);
    const uint32_t end = (uint32_t)app::rowSlotSteps(pj, 0) - 1;
    int n = 0;
    const auto glides = [&](const app::SongKnob& k) {
        const app::KnobRange r = app::knobRange(k, engines::paramsOf);
        if (n == cap::kSongKnobs || !r.known || r.jumps || !app::knobSpot(pj, k, 0).at) return;
        app::moveSet(pj.moves, app::moveOf(0, 0, k, r.lo));
        app::moveSet(pj.moves, app::moveOf(0, end, k, r.hi));
        ++n;
    };
    for (int l = 0; l < cap::kLanes; ++l)
        glides({core::unit::Colour, app::MoveKind::Colour, engines::colour::FILTER, (uint8_t)l});
    for (int i = 0; n < cap::kSongKnobs && i < cap::kSoundParams; ++i)
        for (int l = 0; l < cap::kLanes; ++l)
            glides({pj.sounds[l].engine, app::MoveKind::Sound, (uint8_t)i, (uint8_t)l});
    app::refreshIdle(pj);
}

fx::lane::Settings slotLoad(int part, int lane) {
    fx::lane::Settings s = {};
    if (part < 0 || part >= kSlotParts || lane >= kSlotLoads[part].lanes) return s;
    const SlotLoad& load = kSlotLoads[part];
    for (int k = 0; k < cap::kLaneFx; ++k) put(s.rec[k], load.fx[k], load.model, load.last);
    return s;
}

int PartTour::count(Kind k) { return k == Random ? kRandomParts : kLists[k].n; }
uint32_t PartTour::mostHoldUs() const {
    return kind_ == Random || at_ < 0 || done() ? 0 : kLists[kind_].part[at_].mostHoldUs;
}
const char* PartTour::name() const {
    return at_ < 0 || done() ? "" : kind_ == Random ? name_ : kLists[kind_].part[at_].name;
}

bool PartTour::random(app::Ui& ui, app::Transport& tp, uint32_t now) {
    if (ended_) {
        ended_ = false;
        if (++at_ >= kRandomParts) return false;
        snprintf(name_, sizeof(name_), "HANDS %d", first_ + at_);
        hands_.begin((uint32_t)(first_ + at_));
        started_ = true;
        from_ = now;
        steps_ = 0;
        return false;
    }
    if (now - from_ >= (uint32_t)steps_ * RandomHands::kEveryMs) {
        ++steps_;
        hands_.step(ui, tp);
    }
    ended_ = now - from_ >= kRandomSecs * 1000u;
    if (ended_) hands_.letGo(ui);
    return ended_;
}

bool PartTour::step(app::Ui& ui, app::Project& pj, app::Transport& tp, uint32_t now) {
    started_ = false;
    if (done()) return false;
    if (kind_ == Random) return random(ui, tp, now);
    Panel p{ui, pj, tp};
    if (ended_) {
        ended_ = false;
        ++at_;
        if (done()) return false;
        kLists[kind_].part[at_].open(p);
        started_ = true;
        from_ = now;
        steps_ = 0;
        cut_ = false;
        return false;
    }
    const Part& part = kLists[kind_].part[at_];
    if (part.step && now - from_ >= (uint32_t)steps_ * part.everyMs) part.step(p, steps_++);
    ended_ = cut_ || now - from_ >= part.secs * 1000u || (part.toEnd && !tp.playing);
    return ended_;
}

void playLiveSong(app::Ui& ui, app::Project& pj, app::Transport& tp) {
    Panel p{ui, pj, tp};
    song(p, "LEMON SODA");
    app::makeSound(pj.sounds[kLivePrismLane], core::unit::Prism, engines::paramsOf);
    app::refreshIdle(pj);
}

}   // namespace board
