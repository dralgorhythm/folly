#include "board/SessionViews.h"

#include <string.h>

#include "app/FxKinds.h"
#include "app/Model.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace board {
namespace {

// faces: RIGHT that often; rows: kChorus or none; ok: then three bars. knob: the encoder that turns, a detent every
// `everyMs`, `sweep` detents one way and then back. whole: nine dots with the key, everything's half; held: KNOBS down
// for as long as it is looked at
struct View {
    const char* name;
    int8_t lane;
    app::Key key;
    uint8_t faces, rows;
    bool ok;
    uint8_t knob;
    uint16_t everyMs;
    uint8_t sweep;
    bool whole = false, held = false;
};
constexpr View kViews[] = {
    {"HOME", 0, app::Key::Lane, 0, 0, false, 5, 50, 40},
    {"PRISM FILTER", 6, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"DRUM EXCITE", 0, app::Key::Flt1, 0, 0, false, 0, 50, 40},
    {"STRING BODY", 5, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"MIX PUMP", 6, app::Key::Mixer, 3, 0, false, 3, 50, 40, true},
    {"SCOPE", 6, app::Key::Mixer, 1, 0, false, 0, 50, 40},
    {"WORLD CHOOSER", 2, app::Key::Osc1, 0, 0, true, 0, 400, 6},
};
constexpr uint8_t kChorus = 1;   // the shared effects, `rows`: send slot A is made the chorus first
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
    {"MOD", 0, app::Key::Amp, 0, 0, false, 0, 50, 40},
    {"SEND A", 6, app::Key::ModK, 0, 0, false, 2, 50, 40, true},
    {"SEND B", 6, app::Key::ModK, 1, 0, false, 1, 50, 40, true},
    {"CHORUS", 6, app::Key::ModK, 0, kChorus, false, 1, 50, 40, true},
    {"NOTES", 6, app::Key::Osc2, 0, 0, false, 2, 100, 8},
    {"STEPS", 6, app::Key::Sub, 0, 0, false, 6, 50, 40},
    {"MIX", 6, app::Key::Mixer, 0, 0, false, 0, 50, 40},
    {"HAND", 6, app::Key::Glob, 0, 0, false, 4, 200, 4},
    {"PRISM OSC 2", 6, app::Key::Flt1, 1, 0, false, 0, 50, 40},   // the pages under the first ones
    {"PRISM GRIT", 6, app::Key::Grit, 1, 0, false, 4, 50, 40},
    {"DRUM MORE", 0, app::Key::Flt1, 1, 0, false, 1, 50, 40},
    {"SAMPLER SLICE", 7, app::Key::Flt1, 1, 0, false, 1, 100, 8},
    // a sound it stops on plays in the song: the turns are quicker than that
    {"SOUNDS BRIGHT", 6, app::Key::PartK, 0, 0, false, 6, 200, 12},
    {"KNOBS HELD", 3, app::Key::Flt2, 0, 0, false, 2, 50, 40, false, true},   // the pages of the eighth knobs
    {"SAMPLER LOOP", 7, app::Key::Flt1, 2, 0, false, 7, 50, 40},
    {"MIX EQ", 6, app::Key::Mixer, 2, 0, false, 0, 50, 40},
    {"ONE MOVER", 0, app::Key::Amp, 1, 0, false, 2, 50, 40},
    {"MIX'S FILTER", 6, app::Key::Grit, 0, 0, false, 0, 50, 40, true},
    {"MIX'S EQ", 6, app::Key::Mixer, 1, 0, false, 0, 50, 40, true},
    {"MIX'S COMP", 6, app::Key::Mixer, 2, 0, false, 1, 50, 40, true},
    {"MIX'S MOVERS", 6, app::Key::Amp, 0, 0, false, 0, 50, 40, true},
    {"MIX'S ONE MOVER", 6, app::Key::Amp, 1, 0, false, 2, 50, 40, true},
    {"CABLES", 6, app::Key::File, 0, 0, false, 0, 400, 2, true},
    {"CABLES, LANES", 6, app::Key::File, 1, 0, false, 0, 200, 4, true},
    {"CABLES, TAUGHT", 6, app::Key::File, 2, 0, false, 0, 200, 4, true},
};
constexpr int kPrismLane = 4, kStringLane = 5;
constexpr View kLive[] = {
    {"LIVE HOME", 0, app::Key::Lane, 0, 0, false, 5, 50, 40},
    {"LIVE SCOPE", kStringLane, app::Key::Mixer, 1, 0, false, 0, 50, 40},
    {"LIVE MIX", kStringLane, app::Key::Mixer, 0, 0, false, 0, 50, 40},
    {"LIVE MIX'S FILTER", kStringLane, app::Key::Grit, 0, 0, false, 0, 50, 40, true},
    {"LIVE FX, EMPTY", kStringLane, app::Key::ModK, 0, 0, false, 2, 50, 40},   // a knob with no name there
    {"LIVE COLOUR", kStringLane, app::Key::Grit, 0, 0, false, 0, 50, 40},
    {"LIVE PRISM FILTER", kPrismLane, app::Key::Flt2, 0, 0, false, 0, 50, 40},
    {"LIVE STRING BODY", kStringLane, app::Key::Flt2, 0, 0, false, 0, 50, 40},
};
struct List {
    const View* view;
    int n;
};
#define DBOY_VIEWS(t) {t, (int)(sizeof(t) / sizeof(t[0]))}
// by ViewTour::Kind
constexpr List kLists[] = {DBOY_VIEWS(kViews), DBOY_VIEWS(kEngines), DBOY_VIEWS(kLive)};

void tap(app::Ui& ui, app::Key k) {
    ui.keyDown(k);
    ui.keyUp(k);
}
void select(app::Ui& ui, int lane) {   // SHIFT + the lane key: no note of it plays
    ui.keyDown(app::Key::Shift);
    ui.layerDown(lane);
    ui.layerUp(lane);
    ui.keyUp(app::Key::Shift);
}

}   // namespace

void makeViewsScene(app::Project& pj) {
    app::makeDemo(pj);
    for (app::Sound& s : pj.sounds) s.mute = 0;
    app::makeSound(pj.sounds[kStringLane], core::unit::String, engines::paramsOf);
}

void makeEnginesScene(app::Project& pj) {
    app::makeStressProject(pj);
    const app::Sound sampler = pj.sounds[cap::kLanes - 1];   // one that has a sample
    app::makeDemo(pj);
    for (app::Sound& s : pj.sounds) s.mute = 0;
    constexpr core::UnitId kOnLane[] = {core::unit::Drum,  core::unit::Metal,  core::unit::Modal, core::unit::Fm,
                                        core::unit::Grain, core::unit::String, core::unit::Prism};
    int l = 0;
    for (core::UnitId e : kOnLane) app::makeSound(pj.sounds[l++], e, engines::paramsOf);
    pj.sounds[l] = sampler;
    pj.sounds[l].mute = 0;
    app::refreshIdle(pj);
}

void makeLiveScene(app::Project& pj) {
    int i = 0;
    while (i < app::kFactoryProjects - 1 && strcmp(app::factoryProjectName(i), "LEMON SODA") != 0) ++i;
    app::makeFactoryProject(i, pj);
    for (app::Sound& s : pj.sounds) s.mute = 0;
    app::makeSound(pj.sounds[kPrismLane], core::unit::Prism, engines::paramsOf);
    app::refreshIdle(pj);
}

int ViewTour::count(Kind k) { return kLists[k].n; }

const char* ViewTour::name() const {
    if (at_ < 0 || done()) return "";
    return kLists[kind_].view[at_].name;
}

void ViewTour::open(app::Ui& ui) {
    const View& v = kLists[kind_].view[at_];
    if (kind_ != Views) tap(ui, app::Key::Lane);   // from HOME, so every page opens on its first face
    select(ui, v.lane);
    ui.debugFirstPages();
    if (v.whole) ui.keyDown(app::Key::Shift);
    tap(ui, v.key);
    if (v.whole) ui.keyUp(app::Key::Shift);
    // HARMONY's arrows walk its jetty: nine dots with them go on
    const bool walks = v.key == app::Key::Info && v.faces;
    if (walks) ui.keyDown(app::Key::Shift);
    for (int i = 0; i < v.faces; ++i) tap(ui, app::Key::Right);
    if (walks) ui.keyUp(app::Key::Shift);
    if (v.whole && v.rows == kChorus) {   // the last of its MODELs
        tap(ui, app::Key::Spare);
        for (int i = app::fxKinds(ui.project().fx, 0); i > 0; --i) ui.turn(0, 1);
        tap(ui, app::Key::Spare);
        return;
    }
    if (v.held) ui.keyDown(app::Key::Spare);
    if (v.ok) tap(ui, app::Key::Spare);
}

bool ViewTour::step(app::Ui& ui, uint32_t now) {
    if (done()) return false;
    if (at_ < 0 || ended_) {
        const bool next = at_ < 0 || turning_;
        ended_ = false;
        turning_ = !next;
        if (next) {
            if (at_ >= 0 && kLists[kind_].view[at_].held) ui.keyUp(app::Key::Spare);
            ++at_;
            if (done()) return false;
            open(ui);
        }
        from_ = turnedAt_ = now;
        turns_ = 0;
        return false;
    }
    if (turning_) {
        const View& v = kLists[kind_].view[at_];
        if (now - turnedAt_ >= v.everyMs) {
            turnedAt_ = now;
            ui.turn(v.knob, (turns_++ / v.sweep) % 2 ? 1 : -1);
        }
    }
    ended_ = now - from_ >= kPartMs;
    return ended_;
}

}   // namespace board
