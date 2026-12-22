#include "board/SessionViews.h"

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
constexpr int kViewCount = (int)(sizeof(kViews) / sizeof(kViews[0]));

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

int ViewTour::count(Kind k) { return k == Views ? kViewCount : worlds::places(); }

const char* ViewTour::name() const {
    if (at_ < 0 || done()) return "";
    return kind_ == Views ? kViews[at_].name : worlds::atPlace(at_ + 1)->name;
}

void ViewTour::open(app::Ui& ui) {
    if (kind_ == Views) {
        const View& v = kViews[at_];
        select(ui, v.lane);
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
        const uint32_t every = kind_ == Views ? kViews[at_].everyMs : 50u;
        const int sweep = kind_ == Views ? kViews[at_].sweep : 40, knob = kind_ == Views ? kViews[at_].knob : 0;
        if (now - turnedAt_ >= every) {
            turnedAt_ = now;
            ui.turn(knob, (turns_++ / sweep) % 2 ? 1 : -1);
        }
    }
    ended_ = now - from_ >= kPartMs;
    return ended_;
}

}  // namespace board
