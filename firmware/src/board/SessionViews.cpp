#include "board/SessionViews.h"

#include "app/FxParams.h"
#include "app/Model.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace board {
namespace {

// faces, rows: RIGHT and DOWN that often; ok: then three bars. knob: the encoder that turns, a detent every `everyMs`, `sweep` detents one way and then back
struct View { const char* name; int8_t lane; app::Key key; uint8_t faces, rows; bool ok; uint8_t knob; uint16_t everyMs; uint8_t sweep; };
constexpr View kViews[] = {
    {"HOME", 0, app::Key::Lane, 0, 0, false, 7, 50, 40},
    {"PRISM FILTER", 6, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"DRUM EXCITE", 0, app::Key::Flt1, 0, 0, false, 0, 50, 40},
    {"STRING BODY", 5, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"FX SLOTS DUCK", 6, app::Key::ModK, 1, 3, false, 2, 50, 40},
    {"WORLD CHOOSER", 2, app::Key::Osc1, 0, 0, true, 0, 400, 6},
};
constexpr int8_t kOnWorldLane = 8;
constexpr uint8_t kChorus = 1;   // FX, `faces`: slot A is made the chorus first
constexpr View kEngines[] = {
    {"DRUM EXCITE", 0, app::Key::Flt1, 0, 0, false, 2, 50, 40},
    {"DRUM BODY", 0, app::Key::Flt2, 0, 0, false, 2, 50, 40},
    {"METAL EXCITE", 1, app::Key::Flt1, 0, 0, false, 0, 50, 40},
    {"METAL BODY", 1, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"MODAL EXCITE", 2, app::Key::Flt1, 0, 0, false, 0, 50, 40},
    {"MODAL BODY", 2, app::Key::Flt2, 0, 0, false, 3, 50, 40},
    {"FM EXCITE", 3, app::Key::Flt1, 0, 0, false, 2, 50, 40},
    {"FM BODY", 3, app::Key::Flt2, 0, 0, false, 2, 50, 40},
    {"GRAIN CLOUD", 4, app::Key::Flt1, 0, 0, false, 1, 50, 40},
    {"GRAIN BODY", 4, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"STRING EXCITE", 5, app::Key::Flt1, 0, 0, false, 0, 50, 40},
    {"PRISM OSC", 6, app::Key::Flt1, 0, 0, false, 2, 50, 40},
    {"PRISM FILTER 2", 6, app::Key::Flt2, 2, 0, false, 1, 50, 40},
    {"SAMPLER SAMPLE", 7, app::Key::Flt1, 0, 0, false, 1, 50, 40},
    {"SAMPLER FILTER", 7, app::Key::Flt2, 0, 0, false, 1, 50, 40},
    {"COLOUR", 6, app::Key::Grit, 0, 0, false, 0, 50, 40},
    {"LISTEN", 0, app::Key::Amp, 0, 0, false, 0, 50, 40},
    {"SEND A", 6, app::Key::ModK, 0, SlotsSendA, false, 2, 50, 40},   // (FX: `rows` is the SLOTS row)
    {"SEND B", 6, app::Key::ModK, 0, SlotsSendB, false, 1, 50, 40},
    {"CHORUS", 6, app::Key::ModK, kChorus, SlotsSendA, false, 1, 50, 40},
    {"SOURCE", 6, app::Key::Osc2, 0, 0, false, 1, 100, 8},
    {"NOTES", 6, app::Key::Osc2, 1, 0, false, 2, 100, 8},
    {"STEPS", 6, app::Key::Sub, 0, 0, false, 5, 50, 40},
    {"MIX", 6, app::Key::Mixer, 0, 0, false, 0, 50, 40},
    {"DECK TABLE", 6, app::Key::Glob, 0, 0, false, 0, 200, 4},
    {"PRISM OSC 2", 6, app::Key::Flt1, 1, 0, false, 0, 50, 40},   // the pages under the first ones (K11)
    {"PRISM MOD", 6, app::Key::Grit, 1, 0, false, 1, 50, 40},
    {"PRISM GRIT", 6, app::Key::Grit, 2, 0, false, 4, 50, 40},
    {"DRUM MORE", 0, app::Key::Flt1, 1, 0, false, 1, 50, 40},
    {"SAMPLER SLICE", 7, app::Key::Flt1, 1, 0, false, 1, 100, 8},
    {"SOURCE OF A WORLD", kOnWorldLane, app::Key::Osc2, 0, 0, false, 2, 100, 8},
    {"SOUNDS BRIGHT", 6, app::Key::PartK, 0, 0, false, 6, 200, 12},   // (a sound it stops on plays in the song: the turns are quicker than that)
};
struct List { const View* view; int n; };
constexpr List listOf(ViewTour::Kind k) {   // (the worlds are a registry, not a list)
    return k == ViewTour::Engines ? List{kEngines, (int)(sizeof(kEngines) / sizeof(kEngines[0]))} : List{kViews, (int)(sizeof(kViews) / sizeof(kViews[0]))};
}

constexpr int kStringLane = 5, kWorldsLane = 9;

void tap(app::Ui& ui, app::Key k) { ui.keyDown(k); ui.keyUp(k); }
void select(app::Ui& ui, int lane) {   // SHIFT + the lane key: no note of it plays
    ui.keyDown(app::Key::Shift);
    ui.layerDown(lane);
    ui.layerUp(lane);
    ui.keyUp(app::Key::Shift);
}

}  // namespace

void makeViewsScene(app::Project& pj) {
    app::makeDemo(pj);
    for (app::Sound& s : pj.sounds) s.mute = 0;
    app::makeSound(pj.sounds[kStringLane], core::unit::String, engines::paramsOf);
}

void makeWorldsScene(app::Project& pj) {
    app::makeStressProject(pj);
    const worlds::WorldDesc* d = worlds::atPlace(1);
    app::WorldSetup& w = pj.grounds[0].worlds[0];
    w.type = d->id;
    for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) w.knobs[k] = d->knob[k].def;
    w.hear = 0;
    app::LaneHead& l = pj.grounds[0].lanes[kWorldsLane];
    l.source = app::SRC_WORLD;
    l.world = 0;
    l.channel = d->first;
}

void makeEnginesScene(app::Project& pj) {
    app::makeStressProject(pj);
    const app::Sound sampler = pj.sounds[cap::kLanes - 1];   // (one that has a sample)
    app::makeDemo(pj);
    for (app::Sound& s : pj.sounds) s.mute = 0;
    constexpr core::UnitId kOnLane[] = {core::unit::Drum, core::unit::Metal, core::unit::Modal, core::unit::Fm, core::unit::Grain, core::unit::String, core::unit::Prism};
    int l = 0;
    for (core::UnitId e : kOnLane) app::makeSound(pj.sounds[l++], e, engines::paramsOf);
    pj.sounds[l] = sampler;
    pj.sounds[l].mute = 0;
    app::LaneHead& h = pj.grounds[0].lanes[kOnWorldLane];
    h.source = app::SRC_WORLD;
    h.world = 0;
    h.channel = 0;
    app::refreshIdle(pj);
}

void openSlots(app::Ui& ui, SlotsRow row) {
    constexpr int kSlotsFace = 1;
    tap(ui, app::Key::ModK);
    if (ui.face() != kSlotsFace) tap(ui, app::Key::Right);
    for (int n = 0; n < 8 && ui.fxRow() != row; ++n) tap(ui, ui.fxRow() < row ? app::Key::Down : app::Key::Up);   // count-ok: more rows than there are
}

int ViewTour::count(Kind k) { return k == Worlds ? worlds::places() : listOf(k).n; }

const char* ViewTour::name() const {
    if (at_ < 0 || done()) return "";
    return kind_ == Worlds ? worlds::atPlace(at_ + 1)->name : listOf(kind_).view[at_].name;
}

void ViewTour::open(app::Ui& ui) {
    if (kind_ != Worlds) {
        const View& v = listOf(kind_).view[at_];
        if (kind_ == Engines) tap(ui, app::Key::Lane);   // from HOME, so every page opens on its first face
        select(ui, v.lane);
        if (kind_ == Engines && v.key == app::Key::ModK) {
            openSlots(ui, v.faces == kChorus ? SlotsSetup : (SlotsRow)v.rows);
            if (v.faces == kChorus) {   // SLOT A goes one along a turn, whatever the turn; then its row, SEND A
                for (int i = 0; i < app::SLOT_CHORUS; ++i) ui.turn(0, 1);
                tap(ui, app::Key::Down);
            }
            return;
        }
        tap(ui, v.key);
        for (int i = 0; i < v.faces; ++i) tap(ui, app::Key::Right);
        for (int i = 0; i < v.rows; ++i) tap(ui, app::Key::Down);
        if (v.ok) tap(ui, app::Key::Ok);
    } else if (at_ == 0) {
        select(ui, kWorldsLane);
        tap(ui, app::Key::Osc1);
    } else {   // the next world: three bars, one along, three bars
        tap(ui, app::Key::Ok);
        ui.turn(0, 1);
        tap(ui, app::Key::Ok);
    }
}

bool ViewTour::step(app::Ui& ui, uint32_t now) {
    if (done()) return false;
    if (at_ < 0 || ended_) {
        const bool next = at_ < 0 || turning_;
        ended_ = false;
        turning_ = !next;
        if (next) {
            ++at_;
            if (done()) return false;
            open(ui);
        }
        from_ = turnedAt_ = now;
        turns_ = 0;
        return false;
    }
    if (turning_) {
        const View* v = kind_ == Worlds ? nullptr : &listOf(kind_).view[at_];
        const uint32_t every = v ? v->everyMs : 50u;
        const int sweep = v ? v->sweep : 40, knob = v ? v->knob : 0;
        if (now - turnedAt_ >= every) {
            turnedAt_ = now;
            ui.turn(knob, (turns_++ / sweep) % 2 ? 1 : -1);
        }
    }
    ended_ = now - from_ >= kPartMs;
    return ended_;
}

}  // namespace board
