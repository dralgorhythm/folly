#include "board/SessionParts.h"

#include <stdio.h>

#include "app/FactoryKits.h"
#include "app/FxParams.h"
#include "app/Model.h"
#include "app/Spelling.h"
#include "app/Theory.h"
#include "app/SongKnobs.h"
#include "core/capacity/Hand.h"
#include "engines/Bow.h"
#include "engines/ColourParams.h"
#include "engines/Fm.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "board/SessionViews.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "fx/FxReverb.h"
#include "worlds/Registry.h"
#include "worlds/Switchyard.h"

namespace board {
namespace {

struct Panel { app::Ui& ui; app::Project& pj; app::Transport& tp; };

void tap(app::Ui& ui, app::Key k) { ui.keyDown(k); ui.keyUp(k); }
void shiftTap(app::Ui& ui, app::Key k) { ui.keyDown(app::Key::Shift); tap(ui, k); ui.keyUp(app::Key::Shift); }
void laneTap(app::Ui& ui, int lane) { ui.layerDown(lane); ui.layerUp(lane); }
void play(Panel& p) { if (!p.tp.playing) tap(p.ui, app::Key::Play); }
void stop(Panel& p) { if (p.tp.playing) tap(p.ui, app::Key::Stop); }
void everyLane(Panel& p) { for (app::Sound& s : p.pj.sounds) s.mute = 0; }
void page(Panel& p, app::Key k) { tap(p.ui, app::Key::Lane); p.ui.debugFirstPages(); tap(p.ui, k); }   // from HOME, its first face

// PROJECTS, ROW to one of the firmware's own songs, the three bars, and again where that would lose an edit
void load(Panel& p, int row) {
    page(p, app::Key::File);
    for (int n = 0; n < app::kFactoryProjects + app::kCardSlots && p.ui.slot() != row; ++n) p.ui.turn(4, p.ui.slot() < row ? 1 : -1);
    tap(p.ui, app::Key::Ok);
    if (p.ui.asking()) tap(p.ui, app::Key::Ok);
}

// ---- songs
int starterRow(const char* name) {
    for (int i = 0; i < app::kFactoryProjects; ++i) if (strcmp(app::factoryProjectName(i), name) == 0) return app::kDemoRow + i;
    return app::kDemoRow;
}
void song(Panel& p, const char* name) {   // stopped first: over a song that plays it would come at the next bar, on top of what the part sets up now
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
constexpr int kSweep = 60;   // detents one way, then back
void sweep(Panel& p, int knob, int n) { p.ui.turn(knob, (n / kSweep) % 2 ? -1 : 1); }
template <int Model> void reverbSize(Panel& p) {   // EFFECT B's page: SIZE is its first knob
    app::setFxModel(p.pj.fx, app::FX_REVERB, Model);
    tap(p.ui, app::Key::Lane);
    p.ui.debugFirstPages();
    shiftTap(p.ui, app::Key::ModK);
    tap(p.ui, app::Key::Right);
    play(p);
}
void sweepFirst(Panel& p, int n) { sweep(p, 0, n); }
void tape(Panel& p) {
    p.pj.fx.punch[app::kPunchModel] = 2;   // count-ok: TAPE, by its place in the list
    page(p, app::Key::Mixer);
    play(p);
}
void tapePunch(Panel& p, int n) {   // TEMP held, PUNCH far one way, let go; then the other way
    constexpr int kPunchKnob = 6, kPeriod = 40, kTurned = 30;
    const int at = n % kPeriod;
    if (at == 0) p.ui.keyDown(app::Key::StepK);
    if (at > 0 && at < kTurned) p.ui.turn(kPunchKnob, (n / kPeriod) % 2 ? 3 : -3);
    if (at == kTurned) p.ui.keyUp(app::Key::StepK);
}
void table(Panel& p) {   // the cards that cost the most on their bar: every filter closed, every lane replayed
    for (int k = 0; k < kDearCards; ++k) p.pj.hand[k] = kDearCard[k];
    page(p, app::Key::Glob);
    if (p.ui.onSong()) tap(p.ui, app::Key::Left);
    play(p);
}
void land(Panel& p, int n) { p.ui.keyDown(app::Key::Glob); laneTap(p.ui, n % kDearCards); p.ui.keyUp(app::Key::Glob); }   // each down, and up again the next time round

// ---- ... and on the demo
void sounds(Panel& p) {
    page(p, app::Key::PartK);
    play(p);
}
void presetsAll(Panel& p) {
    stop(p);
    load(p, app::kDemoRow);
    laneTap(p.ui, 6);   // count-ok: BASS, a synth lane
    sounds(p);
    for (int i = 0; i < (int)app::Role::Count; ++i) p.ui.turn(1, -1);   // ROLE to ALL
}
void scroll(Panel& p, int) { p.ui.turn(4, 1); }
void kits(Panel& p) {
    sounds(p);
    for (int i = 0; i < 40 && !p.ui.browseKits(); ++i) p.ui.turn(0, -1);   // count-ok: more than the engines there are
}
void nextKit(Panel& p, int n) {
    if (n) p.ui.turn(4, 1);
    tap(p.ui, app::Key::Ok);
}
void demoAgain(Panel& p) { load(p, app::kDemoRow); play(p); }
constexpr int kLoadSecs = 58;
void loadAndUndo(Panel& p, int n) {   // each second: a load, which waits for the bar; two later UNDO, which asks; then its second press
    constexpr int kPeriod = 5;
    if (n == kLoadSecs - 2) { stop(p); return; }   // nothing may still wait when the next part sets its song up: STOP brings it at once
    const int at = n == kLoadSecs - 1 ? kPeriod : n % kPeriod;
    if (at == 0) load(p, app::kNewRow + 1 + n / kPeriod % (cap::kStarters - 1));
    if (at == 2 || (at == 3 && p.ui.asking())) tap(p.ui, app::Key::SongK);
    if (at == 0 || at == 3 || at == kPeriod) play(p);
}
void songPage(Panel& p) {
    page(p, app::Key::Glob);
    if (!p.ui.onSong()) tap(p.ui, app::Key::Right);
}
void round(Panel& p) {
    stop(p);
    load(p, app::kDemoRow);
    songPage(p);
    p.ui.turn(7, 3);
    shiftTap(p.ui, app::Key::Add);
    tap(p.ui, app::Key::Play);
}
void record(Panel& p) {   // the dealt Round is a song: six of COLOUR's knobs go into it
    stop(p);
    songPage(p);
    p.ui.keyDown(app::Key::Rec);
    tap(p.ui, app::Key::Play);
    p.ui.keyUp(app::Key::Rec);
    tap(p.ui, app::Key::Grit);
}
void sixKnobs(Panel& p, int n) { for (int k = 0; k < 6; ++k) sweep(p, k, n); }   // count-ok: six at once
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
void throwKnobs(Panel& p) {   // TEMP down, and as many knobs turned as it can hold, spread over the synth lanes
    constexpr int kSynths = 6, kAway = 12;   // count-ok: the stress scene's synth lanes
    page(p, app::Key::Flt2);
    p.ui.keyDown(app::Key::StepK);
    for (int k = 0; k < cap::kPageKnobs; ++k)
        for (int l = 0; l < kSynths && p.tp.temp.n < cap::kTempEdits; ++l) {
            laneTap(p.ui, l);
            for (int n = 0; n < kAway; ++n) p.ui.turn(k, k % 2 ? 1 : -1);
        }
}
void withPedal(Panel& p) {   // the pedal has them from then on
    throwKnobs(p);
    p.ui.keyUp(app::Key::StepK);
}
void pedalSweep(Panel& p, int n) {   // down in a third of a second, and up again; never all the way home, which would let the hold go
    constexpr int kFrom = 4, kTo = 127, kBy = 3, kWay = (kTo - kFrom) / kBy;
    const int at = n % (2 * kWay);
    p.ui.pedalTo(kFrom + kBy * (at < kWay ? at : 2 * kWay - at));
}

// open: at the part's start; step: every `everyMs` of it, n = 0 the first time
struct Part { const char* name; uint16_t secs; void (*open)(Panel&); void (*step)(Panel&, int n) = nullptr; uint16_t everyMs = 0; bool toEnd = false; };   // toEnd: over when the song is
constexpr Part kSongs[] = {
    {"DEMO", kSongSecs, [](Panel& p) { song(p, "DEMO"); }, fillHalf, 1000},
    {"NIGHT MAP", kSongSecs, [](Panel& p) { song(p, "NIGHT MAP"); }, fillHalf, 1000},
    {"TWO WEATHERS", kSongSecs, [](Panel& p) { song(p, "TWO WEATHERS"); }, fillHalf, 1000},
    {"RUSH HOUR", kSongSecs, [](Panel& p) { song(p, "RUSH HOUR"); }, fillHalf, 1000},
    {"FAULT LINE", kSongSecs, [](Panel& p) { song(p, "FAULT LINE"); }, fillHalf, 1000},
    {"SUNDAY RADIO", kSongSecs, [](Panel& p) { song(p, "SUNDAY RADIO"); }, fillHalf, 1000},
    {"KITE SEASON", kSongSecs, [](Panel& p) { song(p, "KITE SEASON"); }, fillHalf, 1000},   // (the two that may take more than others: tools/board_cost.py STARTER_MORE)
    {"LEMON SODA", kSongSecs, [](Panel& p) { song(p, "LEMON SODA"); }, fillHalf, 1000},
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
// One effect in a slot, its knobs as they come and WET at a half; `last`: that many of its last ones as far from there as they go
void put(fx::lane::Record& r, core::UnitId id, int model, int last = 0) {
    const fx::lane::EffectDesc* d = fx::lane::find(id);
    if (!d) return;
    r.effect = d->id;
    fx::lane::defaults(*d, r.v);
    r.v[fx::lane::MODEL] = (int16_t)(model < d->nModels ? model : 0);
    r.v[fx::lane::WET] = 500;   // count-ok: a half
    for (int k = d->nParams - last; k < d->nParams; ++k) r.v[k] = 2 * r.v[k] > d->params[k].lo + d->params[k].hi ? d->params[k].lo : d->params[k].hi;
}
// #1239: what each effect of a lane costs the board, alone, together, and on how many lanes. The lanes from the first on
struct SlotLoad { const char* name; uint8_t lanes; uint8_t model; core::UnitId fx[cap::kLaneFx]; uint8_t last = 0; };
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
    {"LAMP CREASE SINGER", 1, 0, {core::unit::LaneLamp, core::unit::LaneCrease, core::unit::LaneSinger}},
    {"CHORUS COMB", 1, 2, {core::unit::LaneChorus}},
    {"CRUSH, COMPAND", 1, 0, {core::unit::LaneCrush}, 1},   // #2099: the ninth knob, at its far end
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
    {"NO SLOTS AGAIN", 0, 0, {}},   // the lines the parts before it left full are cleared, 2 KB a block
};
constexpr int kSlotParts = (int)(sizeof(kSlotLoads) / sizeof(kSlotLoads[0])), kSlotSecs = 12;
struct SlotPartList { Part part[kSlotParts]; };
constexpr SlotPartList slotPartList() {
    SlotPartList l{};
    for (int i = 0; i < kSlotParts; ++i) { l.part[i].name = kSlotLoads[i].name; l.part[i].secs = kSlotSecs; l.part[i].open = [](Panel& p) { play(p); }; }
    return l;
}
constexpr SlotPartList kSlotList = slotPartList();
// #1427: twelve effects on a song as dense as any
constexpr int kTwelveLanes = cap::kLaneFxRunning / cap::kLaneFx;
void twelve(Panel& p, const char* name) {
    constexpr core::UnitId kFx[cap::kLaneFx] = {core::unit::LaneAmp, core::unit::LaneRoom, core::unit::LaneRoom};
    song(p, name);
    for (app::Sound& s : p.pj.sounds) s.slots = {};   // (its own would keep their places, and as many of the twelve would never start)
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
// #1603: every knob of every synth lane in one block, on the engine that is dearest to work out again: tests/qemu/kernels.cpp, stress.retune
void allModal(Panel& p) {
    for (app::Sound& s : p.pj.sounds) if (s.engine != core::unit::Sampler) app::makeSound(s, core::unit::Modal, engines::paramsOf);
    app::refreshIdle(p.pj);
    play(p);
}
void turnAll(Panel& p, int n) {
    uint32_t dice = (uint32_t)n * 2654435761u + 1u;
    for (app::Sound& s : p.pj.sounds) {
        if (s.engine != core::unit::Modal) continue;
        for (int k = 0; k < engines::modal::kDesc.nParams; ++k) {
            const core::ParamDef& d = engines::modal::kDesc.params[k];
            dice = dice * 1664525u + 1013904223u;
            s.params[k] = (int16_t)(d.lo + (int)((dice >> 8) % (uint32_t)(d.hi - d.lo + 1)));
        }
    }
}
constexpr Part kRetune[] = {
    {"SYNTHS ON MODAL", 15, allModal},
    {"EVERY KNOB AT ONCE", 30, play, turnAll, 27},   // (37 blocks apart, as the kernel)
};
// A player's hands on the densest Starters: two knobs turned fast, then TEMP held, its knobs thrown, and let go, so they all go home together
void twoKnobs(Panel& p) {
    laneTap(p.ui, 4);   // count-ok: a synth lane in each of these songs
    page(p, app::Key::Flt2);
}
void turnTwo(Panel& p, int n) { for (int k = 0; k < 2; ++k) p.ui.turn(k, (n / kSweep) % 2 ? -3 : 3); }   // count-ok: two hands
void throwAndLetGo(Panel& p, int n) { if (n % 2 == 0) throwKnobs(p); else p.ui.keyUp(app::Key::StepK); }
#define DBOY_HANDS(name) {name, 12, [](Panel& p) { song(p, name); twoKnobs(p); }, turnTwo, 20}, {name " TEMP", 15, play, throwAndLetGo, 2000}
constexpr Part kHands[] = {DBOY_HANDS("TWO WEATHERS"), DBOY_HANDS("VENDING MACHINE"), DBOY_HANDS("SUNDAY RADIO"), DBOY_HANDS("MIRROR BALL")};
// K17: each lane effect's place on the FX page, on the first lane of the heaviest Starter, its knobs turned one after another while the song plays (#1798). (A build
// without the effect leaves the slot free)
template <int Model> void placeOf(Panel& p, core::UnitId id) {
    song(p, "VENDING MACHINE");
    laneTap(p.ui, 0);
    fx::lane::Settings s = {};
    put(s.rec[0], id, Model);
    p.pj.sounds[0].slots = s;
    page(p, app::Key::ModK);
}
void turnPage(Panel& p, int n) { p.ui.turn((n / kSweep) % cap::kPageKnobs, (n / kSweep) % 2 ? -1 : 1); }
#define DBOY_PLACE(name, id, model) {name "'S PLACE", 15, [](Panel& p) { placeOf<model>(p, core::unit::id); }, turnPage, 30}
constexpr Part kNewFx[] = {DBOY_PLACE("CRUSH", LaneCrush, 0), DBOY_PLACE("DELAY", LaneDelay, 0), DBOY_PLACE("CHORUS", LaneChorus, 0), DBOY_PLACE("COMB", LaneChorus, 2), DBOY_PLACE("ROOM", LaneRoom, 0),
                           DBOY_PLACE("AMP", LaneAmp, 0), DBOY_PLACE("PHASER", LanePhaser, 0), DBOY_PLACE("STUTTER", LaneStutter, 0), DBOY_PLACE("RESONATOR", LaneResonator, 0),
                           DBOY_PLACE("BAD LINE", LaneBadLine, 0), DBOY_PLACE("ICE", LaneIce, 0), DBOY_PLACE("LAMP", LaneLamp, 0), DBOY_PLACE("CREASE", LaneCrease, 0), DBOY_PLACE("SINGER", LaneSinger, 0)};
// ... the knock's page and FINDS: INFO's second and third face; and STEP. (A build without them stays on the face it has)
void face(Panel& p, int right) {
    page(p, app::Key::Info);
    p.ui.keyDown(app::Key::Shift);   // (nine dots: on HARMONY the arrows alone walk its jetty)
    for (int i = 0; i < right && p.ui.face() < p.ui.faces() - 1; ++i) tap(p.ui, app::Key::Right);
    p.ui.keyUp(app::Key::Shift);
}
void knockPage(Panel& p) { face(p, 1); play(p); }
void findsPage(Panel& p) { face(p, 2); play(p); }
void hitLanes(Panel& p, int n) { laneTap(p.ui, n % cap::kLanes); }
void stepPage(Panel& p) { song(p, "RUSH HOUR"); page(p, app::Key::Sub); }   // the fastest Starter; every lane is looked at in turn
void nextLane(Panel& p, int) { tap(p.ui, app::Key::Down); }
void turnFinds(Panel& p, int n) {   // FIND through the place, and every so often PLACE to the next picture
    constexpr int kFind = 1, kPlace = 0, kStay = 12;
    p.ui.turn(n % kStay ? kFind : kPlace, (n / (4 * kStay)) % 2 ? -1 : 1);   // count-ok: the four places, there and back
}
constexpr Part kNewPages[] = {
    {"KNOCK", 20, [](Panel& p) { song(p, "VENDING MACHINE"); knockPage(p); }, hitLanes, 300},
    {"FINDS", 24, findsPage, turnFinds, 250},
    {"FINDS, PLAYED", 12, findsPage, hitLanes, 300},
    {"STEP, LANE BY LANE", 30, stepPage, nextLane, 1500},
    {"STEP, TURNED", 24, play, turnPage, 30},
};
constexpr int kWorldRow = 4;   // count-ok: a World's own knobs are the row under the screen
// ... SWITCHYARD in a Starter: the depot in the slot no lane plays, every lane that has steps riding it, its page open. (A build without RIDE plays the song as it is)
void turnDepot(Panel& p, int n) { p.ui.turn(kWorldRow + (n / kSweep) % cap::kWorldKnobs, (n / (cap::kWorldKnobs * kSweep)) % 2 ? -4 : 4); }   // each knob through its travel, and back the next time round
void depot(Panel& p, const char* name) {
    song(p, name);
    int slot = 0;
    for (const app::Ground& g : p.pj.grounds) for (const app::LaneHead& h : g.lanes) if (app::heardFrom(h) == app::SRC_WORLD && h.world == 0) slot = 1;
    for (app::Ground& g : p.pj.grounds) {
        app::WorldSetup& w = g.worlds[slot];
        w = app::WorldSetup{};
        w.type = core::unit::Switchyard;
        w.hear = app::kHearNone;
        for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = worlds::switchyard::kPreset[worlds::switchyard::kShiftChange].knobs[k];
        for (app::LaneHead& h : g.lanes) if (app::heardFrom(h) == app::SRC_STEPS || app::heardFrom(h) == app::SRC_PHRASE) app::setRide(h, slot + 1);
    }
    page(p, app::Key::Osc1);
    if (p.ui.worldPage().slot() != slot) tap(p.ui, app::Key::Right);   // (it opens on the World the lane is in, where it is in one)
}
// ... and a player's hands on it: CUT at 1/32, two doors held and a third in and out, FILL over the last third: the most lines a World can ask for
constexpr int kDoorSecs = 30, kDoorA = 0, kDoorB = 1, kDoorC = 4, kCutKnob = kWorldRow + 2;   // count-ok: doors, and CUT's place on the page
void doorsDown(Panel& p) {
    play(p);
    shiftTap(p.ui, app::Key::Osc1);   // the lane keys, its doors
    for (int i = 0; i < kSweep; ++i) p.ui.turn(kCutKnob, 1);
    p.ui.layerDown(kDoorA);
    p.ui.layerDown(kDoorB);
}
void doors(Panel& p, int n) {   // every second
    if (n < kDoorSecs - 2) { if (n % 2) p.ui.layerDown(kDoorC); else p.ui.layerUp(kDoorC); }
    if (n == kDoorSecs * 2 / 3) p.ui.keyDown(app::Key::Fill);
    if (n != kDoorSecs - 2) return;
    p.ui.keyUp(app::Key::Fill);
    for (const int door : {kDoorA, kDoorB, kDoorC}) p.ui.layerUp(door);
}
#define DBOY_DEPOT(name) {name ", DEPOT", 24, [](Panel& p) { depot(p, name); }}, {name ", DEPOT TURNED", 24, play, turnDepot, 50}, {name ", DOORS HELD", kDoorSecs, doorsDown, doors, 1000}
constexpr Part kNewWorld[] = {DBOY_DEPOT("VENDING MACHINE"), DBOY_DEPOT("RUSH HOUR"), DBOY_DEPOT("DEPOT CAT")};   // the last with a whole break aboard (a build without it plays the demo)
// ... and BOW beside STRING's PIPE, the dearest engine of its kind: every synth lane of the full mix on one preset. (A build without BOW leaves them on STRING)
void allOn(Panel& p, core::UnitId id, const char* preset) {
    if (const engines::EngineDesc* d = engines::find(id)) {
        const int16_t* v = engines::presetValues(*d, preset);
        for (app::Sound& s : p.pj.sounds) {
            if (s.engine == core::unit::Sampler) continue;
            app::makeSound(s, id, engines::paramsOf);
            if (v) for (int k = 0; k < d->nParams; ++k) s.params[k] = v[k];
        }
        app::refreshIdle(p.pj);
    }
    play(p);
}
#define DBOY_ALL_ON(name, id) {"SYNTHS ON " name, 15, [](Panel& p) { allOn(p, id, name); }}
void excitePage(Panel& p) { laneTap(p.ui, 4); page(p, app::Key::Flt1); play(p); }   // count-ok: a synth lane, on its engine's first page
void drive(Panel& p, int n) { for (int k = 1; k <= 2; ++k) p.ui.turn(k, (n / kSweep) % 2 ? -3 : 3); }   // count-ok: PRESS and PLACE, HAND's neighbours
void fromSilence(Panel& p) {   // CELLO let go at once, so every note starts from silence: a BOW note's dearest block, on seven lanes together (#1612)
    allOn(p, core::unit::Bow, "CELLO");
    for (app::Sound& s : p.pj.sounds) if (s.engine == core::unit::Bow) s.params[engines::bow::RELEASE] = 5;
}
// The bowed basses of the card's library (a build or a card without them leaves CELLO there)
void cardBasses(Panel& p) {
    constexpr int kFirst = 32009, kBasses = 6;   // ids-ok: content/engines, Arco Night to Reed Buzz Bass
    allOn(p, core::unit::Bow, "CELLO");
    int n = 0;
    for (app::Sound& s : p.pj.sounds) {
        const int id = kFirst + n % kBasses;
        if (s.engine != core::unit::Bow || !app::presetLoad(id) || !app::applyPresetSound(s.engine, s.params, s.colour, id, &s.trim)) continue;
        app::applyPresetMovers(s.movers, id);
        ++n;
    }
    app::refreshIdle(p.pj);
}
// SOUNDS, KNOBS held and TYPE turned: a lane through every engine there is and back, each long enough to start, while the song plays (#1900)
constexpr int kTypeKnob = 3, kTypeSecs = 24, kTypeMs = 500;   // count-ok: SOUNDS' TYPE
void typeHeld(Panel& p) { song(p, "KITE SEASON"); laneTap(p.ui, 4); page(p, app::Key::PartK); p.ui.keyDown(app::Key::Spare); }   // count-ok: a synth lane
void everyType(Panel& p, int n) {
    const int stops = app::presetEngineCount();
    if (n == kTypeSecs * 1000 / kTypeMs - 1) p.ui.keyUp(app::Key::Spare);
    else p.ui.turn(kTypeKnob, n / stops % 2 ? 1 : -1);
}
constexpr Part kNewEngine[] = {DBOY_ALL_ON("PIPE", core::unit::String), DBOY_ALL_ON("CELLO", core::unit::Bow), {"CELLO, PRESS AND PLACE", 15, excitePage, drive, 20},
                               DBOY_ALL_ON("REED", core::unit::Bow), DBOY_ALL_ON("FLUTE", core::unit::Bow), {"CELLO FROM SILENCE", 15, fromSilence},
                               {"FERRY REEL", kSongSecs, [](Panel& p) { song(p, "FERRY REEL"); }, fillHalf, 1000},   // its Starter, every lane on (a build without it plays the demo)
                               {"THE CARD'S BOWED BASSES", 15, cardBasses}, {"TYPE, EVERY ENGINE", kTypeSecs, typeHeld, everyType, kTypeMs}};
// ---- KEYS (#1929): a synth lane of the dearest Starter played from the lane keys, on its engine's first page
constexpr int kKeysLane = 4, kHeld = 5;   // count-ok: a synth lane, and one hand
void keysOn(Panel& p) {
    song(p, "KITE SEASON");
    laneTap(p.ui, kKeysLane);
    page(p, app::Key::Flt1);
    shiftTap(p.ui, app::Key::Osc2);
}
void holdNotes(Panel& p, int n) {   // one down, and the oldest up: kHeld stay down
    if (n % 2) { turnTwo(p, n); return; }
    const int at = n / 2;
    if (at >= kHeld) p.ui.layerUp((at - kHeld) % app::PlayKeys::kNotes);
    p.ui.layerDown(at % app::PlayKeys::kNotes);
}
void letNotesGo(Panel& p) { for (int k = 0; k < app::PlayKeys::kNotes; ++k) p.ui.layerUp(k); }
void lightAll(Panel& p) {
    letNotesGo(p);
    tap(p.ui, app::Key::Add);
    for (int k = 0; k < app::PlayKeys::kNotes; ++k) laneTap(p.ui, k);
}
void takeNotes(Panel& p) {
    tap(p.ui, app::Key::Add);   // the lights out
    tap(p.ui, app::Key::Rec);
}
void playNotes(Panel& p, int n) { laneTap(p.ui, n * 3 % app::PlayKeys::kNotes); }   // count-ok: a third up each time
constexpr Part kKeys[] = {
    {"KEYS, FIVE NOTES HELD", 30, keysOn, holdNotes, 100},
    {"KEYS, EIGHT LIT", 30, lightAll, turnTwo, 20},
    {"KEYS, RECORDED", 24, takeNotes, playNotes, 170},
};
// ---- FILL over the full mix, for as long as the part is. The scene locks every other step; the bar's last step gets the locks of the one before it, as a player can
void everyFill(Panel& p, int key, int scale) {
    stop(p);
    app::Ground& g = p.pj.grounds[0];
    for (int i = 0; i < g.nLocks; ++i) {   // (those it adds may move the rest up)
        const app::StepLock l = g.locks[i];
        if (l.pos % cap::kMaxSteps == cap::kStepsPerBar - 2) app::setLock(g, l.pos + 1, l.key, l.value);
    }
    p.pj.key = (uint8_t)key;
    p.pj.scale = (uint8_t)scale;
    play(p);
    p.ui.keyDown(app::Key::Fill);
}
constexpr int kFillSecs = 20;
void fillUp(Panel& p, int n) { if (n == kFillSecs - 1) p.ui.keyUp(app::Key::Fill); }
// ... and with every lane on FOLLOWS CHORD, each note written under one chord and played under another: the dearest a note is to read (#1935; tests/qemu/kernels.cpp, seq.step.fill.chord)
void everyFillAway(Panel& p) {
    stop(p);
    p.pj.key = 4;   // count-ok: E
    p.pj.scale = app::kScaleMinor;
    app::Ground& g = p.pj.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) {
        g.lanes[l].pitch = (uint8_t)app::Follow::Chord;
        app::homeLane(p.pj, g, l);
        for (int i = 0; i < g.lanes[l].len; ++i)
            if (app::stepOn(app::stepAt(g, l, i))) app::setStepNotch(p.pj, g, l, i, i % cap::kLanes);
    }
    for (app::ChordSlot& c : g.prog.slots) c.degree = (uint8_t)((c.degree + 3) % 7);   // count-ok: a fourth up, of the scale's seven
    everyFill(p, p.pj.key, p.pj.scale);
}
constexpr Part kFills[] = {
    {"EVERY FILL, NO SCALE", kFillSecs, [](Panel& p) { everyFill(p, 0, 0); }, fillUp, 1000},
    {"EVERY FILL, E MINOR", kFillSecs, [](Panel& p) { everyFill(p, 4, app::kScaleMinor); }, fillUp, 1000},   // count-ok: E
    {"EVERY FILL, CHORDS AWAY", kFillSecs, everyFillAway, fillUp, 1000},
};
// Each World's own page for a few seconds, on its first preset, in the slot that lanes play already (the knob that picks one would put its list over the page)
void eachWorld(Panel& p, int n) {
    const worlds::WorldDesc* d = worlds::atPlace(1 + n % worlds::places());
    app::WorldSetup& w = p.pj.grounds[p.tp.pat].worlds[p.ui.face()];
    for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->presets ? d->preset[0].knobs[k] : 64;   // count-ok: a knob's middle
    w.type = d->id;
}
// A Ground full of the two dearest, two lanes each over the song's own steps, at the fastest tempo; each hears the one before it, so under TEMP
// one turn gives all of them a home copy
void fourWorlds(Panel& p) {
    song(p, "RUSH HOUR");
    app::Ground& g = p.pj.grounds[p.tp.pat];
    g.bpm = app::lim::kBpm.hi;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        const worlds::WorldDesc* d = worlds::find(s % 2 ? core::unit::Tombola : core::unit::Fireflies);   // count-ok: the two by turns
        app::WorldSetup& w = g.worlds[s];
        w = app::WorldSetup{};
        w.type = d->id;
        w.seed = 77u + (uint32_t)s;
        w.hear = s ? (uint8_t)(s - 1) : app::kHearNone;
        for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->preset[0].knobs[k];
    }
    for (int l = 0; l < 2 * cap::kWorldSlots && l < cap::kLanes; ++l) app::intoWorld(g.lanes[l], l % cap::kWorldSlots, l / cap::kWorldSlots, app::COMB_BOTH);   // count-ok: two lanes each
    page(p, app::Key::Osc1);
    play(p);
}
void tempOverFour(Panel& p, int n) {   // held for seven seconds of eight, a knob of A turning
    if (n % 32 == 0) p.ui.keyDown(app::Key::StepK);
    if (n % 32 < 28) p.ui.turn(kWorldRow, n % 8 < 4 ? 3 : -3);
    if (n % 32 == 28) p.ui.keyUp(app::Key::StepK);
}
constexpr Part kWorlds[] = {
    {"WORLD, EACH IN TURN", 60, [](Panel& p) { song(p, "TWO WEATHERS"); page(p, app::Key::Osc1); }, eachWorld, 4000},
    {"FOUR WORLDS", 32, fourWorlds},
    {"FOUR WORLDS, TEMP", 32, fourWorlds, tempOverFour, 250},
};
// SOUNDS on a lane that plays a sample, over the fastest Starter: its rows are the card's whole library, some thousands (#1873)
void sampleSounds(Panel& p) {
    song(p, "RUSH HOUR");
    int lane = 0;
    while (lane < cap::kLanes && p.pj.sounds[lane].engine != core::unit::Sampler) ++lane;
    if (lane == cap::kLanes) app::makeSound(p.pj.sounds[lane = 0], core::unit::Sampler, engines::paramsOf);   // (without the card's kit no lane may play one)
    laneTap(p.ui, lane);
    page(p, app::Key::PartK);
}
constexpr int kBankKnob = 0, kCategoryKnob = 1, kScrollKnob = 4;   // count-ok: SOUNDS' knobs
void scrollList(Panel& p, int n) { sweep(p, kScrollKnob, n); }
void turnCategory(Panel& p, int n) { sweep(p, kCategoryKnob, n); }   // from one end of the folders to the other, and back
void oneRole(Panel& p) { sampleSounds(p); for (int i = 0; i < kSweep; ++i) p.ui.turn(kCategoryKnob, -1); p.ui.turn(kBankKnob, 1); }   // CATEGORY at ALL, so every sample is asked for its role
void roles(Panel& p, int n) { if (n % kSweep == kSweep - 1) p.ui.turn(kBankKnob, 1); else scrollList(p, n); }
constexpr Part kSampleLists[] = {
    {"SOUNDS, ONE CATEGORY", 30, sampleSounds, scrollList, 100},
    {"SOUNDS, CATEGORIES", 36, sampleSounds, turnCategory, 300},
    {"SOUNDS, ONE ROLE", 36, oneRole, roles, 100},
};
// ---- the sockets cabled into each other. The settings are this run's alone: a timed run writes no CABLES.TXT, and the board restarts after it
void pulsesOut(Panel& p, uint8_t rate) {   // a place in wires::kRate
    p.tp.wires.set(app::Wire::RateIn, rate);
    p.tp.wires.set(app::Wire::RateOut, rate);
}
void tenLanes(Panel& p) {   // a hit a beat each, one after another, on a channel of its own
    stop(p);
    load(p, app::kEmptyRow);
    everyLane(p);
    app::Ground& g = p.pj.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) {
        p.pj.sounds[l].midiCh = (uint8_t)(l + 1);
        for (int i = 0; i < g.lanes[l].len; ++i) app::setStepOn(app::stepAt(g, l, i), i % cap::kStepsPerBeat == l % cap::kStepsPerBeat);
    }
    app::refreshIdle(p.pj);
    p.tp.wires.reset();
    pulsesOut(p, 1);
    play(p);
}
constexpr Part kCables[] = {
    {"CABLES, 2 A BEAT", 60, tenLanes},
    {"CABLES, 24 A BEAT", 30, [](Panel& p) { pulsesOut(p, 4); }},
    {"CABLES, ITS PAGE", 30, [](Panel& p) { p.ui.debugFirstPages(); shiftTap(p.ui, app::Key::File); }},
};
constexpr Part kUnplugged[] = {
    {"SYNC IN, EMPTY", 60, [](Panel& p) { stop(p); p.tp.wires.reset(); p.tp.wires.set(app::Wire::PulsesIn, 1); play(p); }},   // 1: FOLLOW
};
// ---- the knobs that made every page eight, each kind over the dearest Starter, then together
constexpr int kNewSecs = 15;
void strips(Panel& p, bool cutOnly) {
    for (app::Sound& s : p.pj.sounds) {
        s.colour[engines::colour::LOW_CUT] = 120;   // count-ok: Hz, then tenths of a dB and percent
        if (cutOnly) continue;
        s.colour[engines::colour::TILT] = 20;
        s.colour[engines::colour::WIDTH] = 150;
    }
}
void mixOwn(Panel& p) {   // EQ, FILTER, COMP and PUMP: a stage each
    int16_t (&v)[app::kPunchValues] = p.pj.fx.punch;
    v[app::kPunchModel] = 0;   // FILTER
    for (const int k : {app::kPunchAmount, app::kPunchLow, app::kPunchMid, app::kPunchHigh, app::kPunchTilt}) v[k] = 84;   // count-ok: 64 is their middle
    for (const int k : {app::kPunchLowCut, app::kPunchMonoLow, app::kPunchKeepLow, app::kPunchDrive, app::kPunchBits, app::kPunchRate, app::kPunchGritMix, app::kPunchInto}) v[k] = 50;   // count-ok: of 127
    constexpr int kActive = 0, kMix = 6, kLowCut = 7;   // count-ok: COMP's, by their places in app/FxParams.cpp
    p.pj.fx.comp[kActive] = 1;
    p.pj.fx.comp[kMix] = p.pj.fx.comp[kLowCut] = 80;   // count-ok: of 127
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
        m.rate = -300;   // count-ok: 3 Hz
    }
}
void kite(Panel& p) { song(p, "KITE SEASON"); }
void loopIn(Panel& p) {   // the samples every firmware has, on every lane: which kit is on the card doesn't matter
    stop(p);
    for (int l = 0; l < cap::kLanes; ++l) {
        app::Sound& s = p.pj.sounds[l];
        app::makeSound(s, core::unit::Sampler, engines::paramsOf);
        app::defaultSampler(s.params);
        int16_t* const sample = s.params + app::lanePageIndex(app::PG_SMP) * app::kParamsPerPage;
        sample[0] = (int16_t)l;
        sample[3] = 2;   // count-ok: PLAY at LOOP
        s.params[app::lanePageIndex(app::PG_LOOP) * app::kParamsPerPage + app::LP_IN] = 64;   // count-ok: half way
    }
    app::refreshIdle(p.pj);
    play(p);
}
void struck(Panel& p, core::UnitId id, int from) {   // every synth lane on the engine, its knobs from `from` on at three quarters
    stop(p);
    const engines::EngineDesc* d = engines::find(id);
    for (app::Sound& s : p.pj.sounds) {
        if (!d || s.engine == core::unit::Sampler) continue;
        app::makeSound(s, id, engines::paramsOf);
        for (int k = from; k < d->nParams; ++k) s.params[k] = (int16_t)(d->params[k].hi * 3 / 4);
    }
    app::refreshIdle(p.pj);
    play(p);
}
constexpr Part kNewKnobs[] = {
    {"AS IT IS", kNewSecs, kite},
    {"LANES' LOW CUT", kNewSecs, [](Panel& p) { strips(p, true); }},
    {"LANES' LOW CUT, TILT, WIDTH", kNewSecs, [](Panel& p) { strips(p, false); }},
    {"THE MIX'S OWN", kNewSecs, [](Panel& p) { kite(p); mixOwn(p); }},
    {"FOUR GOLD MOVERS", kNewSecs, [](Panel& p) { kite(p); goldMovers(p); }},
    {"ALL OF THESE", kNewSecs, [](Panel& p) { strips(p, false); mixOwn(p); }},   // (the movers are on)
    {"LOOP IN, EVERY LANE", kNewSecs, [](Panel& p) { kite(p); loopIn(p); }},
    {"MODAL, STRUCK AGAIN", kNewSecs, [](Panel& p) { kite(p); struck(p, core::unit::Modal, engines::modal::BOUNCE); }},
    {"STRING, STRUCK AGAIN, BOXED", kNewSecs, [](Panel& p) { struck(p, core::unit::String, engines::string::BOUNCE); }},
    {"FM, HELD AND BENT", kNewSecs, [](Panel& p) { struck(p, core::unit::Fm, engines::fm::IDX_HOLD); }},
};
// ---- songs saved and loaded while one plays. A press has its pass to itself: the row is found in the steps before it
constexpr int kRowKnob = 4;   // count-ok: PROJECTS'
constexpr int kSaveEvery = 6;   // steps of a second: the page and the row in the first, the press in the fourth
void toRow(Panel& p, int row) {
    page(p, app::Key::File);
    for (int n = 0; n < app::kFactoryProjects + app::kCardSlots && p.ui.slot() != row; ++n) p.ui.turn(kRowKnob, p.ui.slot() < row ? 1 : -1);
}
void press(Panel& p, int n, int at, bool save) {   // in step `at`, and once more in the next where the panel asks (it would replace a song): at once is a bounce to it
    if (n % kSaveEvery != at && !(n % kSaveEvery == at + 1 && p.ui.asking())) return;
    if (save) shiftTap(p.ui, app::Key::Ok);
    else tap(p.ui, app::Key::Ok);
    play(p);
}
void saveInto(Panel& p, int n, int slot) {   // (the list ends at the first empty slot, and EXPORT is after it: never past that one)
    if (n % kSaveEvery == 0) toRow(p, slot);
    press(p, n, kSaveEvery / 2, true);
}
void loadTwo(Panel& p, int n, int a, int b) {
    if (n % kSaveEvery == 0) toRow(p, n / kSaveEvery % 2 ? b : a);
    press(p, n, kSaveEvery / 2, false);
}
// The song in memory gets a knob turned, then the other one is loaded: its changes go on a tape of its own beside its slot, and come back with it (#1864)
void leaveChanged(Panel& p, int n) {
    if (n % kSaveEvery == 0) { page(p, app::Key::Flt1); p.ui.turn(0, n / kSaveEvery % 4 < 2 ? 3 : -3); }
    if (n % kSaveEvery == 1) toRow(p, n / kSaveEvery % 2);
    press(p, n, kSaveEvery - 2, false);
}
// A Starter gets a note of the player's on STEP, then a song of a slot is loaded: the Starter takes the first free slot (#1864)
void leaveWritten(Panel& p, int n) {
    const int at = n % (2 * kSaveEvery);
    if (at < kSaveEvery) loadTwo(p, at, starterRow("KITE SEASON"), 0);
    if (at == kSaveEvery - 1) { page(p, app::Key::Sub); shiftTap(p.ui, app::Key::Sub); laneTap(p.ui, 2); }   // count-ok: a step
    if (at >= kSaveEvery) loadTwo(p, at - kSaveEvery, 1, 1);
}
void openOnce(Panel& p, int n) { if (n == kSaveEvery / 2) page(p, app::Key::File); }
constexpr Part kSaves[] = {
    {"KEPT WHILE IT PLAYS", 40, play, [](Panel& p, int n) { if (n == 1) page(p, app::Key::Flt1); if (n < 10) p.ui.turn(0, 1); }, 1000},
    {"PROJECTS AFTER A KEEP", 12, play, openOnce, 1000},
    {"SAVE KITE SEASON", 30, [](Panel& p) { song(p, "KITE SEASON"); }, [](Panel& p, int n) { saveInto(p, n, 0); }, 1000},
    {"SAVE VENDING MACHINE", 30, [](Panel& p) { song(p, "VENDING MACHINE"); }, [](Panel& p, int n) { saveInto(p, n, 1); }, 1000},
    {"LOAD SAVED SONGS", 60, play, [](Panel& p, int n) { loadTwo(p, n, 0, 1); }, 1000},
    {"LOAD STARTERS", 60, play, [](Panel& p, int n) { loadTwo(p, n, starterRow("KITE SEASON"), starterRow("VENDING MACHINE")); }, 1000},
    {"SONGS LEFT WITH CHANGES", 56, play, leaveChanged, 1000},
    {"NEW NOTES, LEFT", 48, play, leaveWritten, 1000},
};
constexpr Part kOpens[] = {
    {"PROJECTS FIRST", 12, play, openOnce, 1000},
    {"THEN A SAVE", 30, play, [](Panel& p, int n) { saveInto(p, n, 0); }, 1000},
};
struct List { const Part* part; int n; };
#define DBOY_PARTS(t) {t, (int)(sizeof(t) / sizeof(t[0]))}
constexpr List kLists[] = {DBOY_PARTS(kSongs), DBOY_PARTS(kMoves), DBOY_PARTS(kAtOnce), DBOY_PARTS(kVending), DBOY_PARTS(kMirror), {kSlotList.part, kSlotParts}, DBOY_PARTS(kTwelve), DBOY_PARTS(kRetune), DBOY_PARTS(kHands), DBOY_PARTS(kNewFx), DBOY_PARTS(kNewPages), DBOY_PARTS(kNewWorld), DBOY_PARTS(kNewEngine), DBOY_PARTS(kKeys), DBOY_PARTS(kFills), DBOY_PARTS(kWorlds), DBOY_PARTS(kSampleLists), DBOY_PARTS(kCables), DBOY_PARTS(kUnplugged), DBOY_PARTS(kNewKnobs), DBOY_PARTS(kSaves), DBOY_PARTS(kOpens)};   // by PartTour::Kind

}  // namespace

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
    for (int l = 0; l < cap::kLanes; ++l) glides({core::unit::Colour, app::MoveKind::Colour, engines::colour::FILTER, (uint8_t)l});
    for (int i = 0; n < cap::kSongKnobs && i < cap::kSoundParams; ++i)
        for (int l = 0; l < cap::kLanes; ++l) glides({pj.sounds[l].engine, app::MoveKind::Sound, (uint8_t)i, (uint8_t)l});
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
const char* PartTour::name() const { return at_ < 0 || done() ? "" : kind_ == Random ? name_ : kLists[kind_].part[at_].name; }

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
    if (now - from_ >= (uint32_t)steps_ * RandomHands::kEveryMs) { ++steps_; hands_.step(ui, tp); }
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
        return false;
    }
    const Part& part = kLists[kind_].part[at_];
    if (part.step && now - from_ >= (uint32_t)steps_ * part.everyMs) part.step(p, steps_++);
    ended_ = now - from_ >= part.secs * 1000u || (part.toEnd && !tp.playing);
    return ended_;
}

}  // namespace board
