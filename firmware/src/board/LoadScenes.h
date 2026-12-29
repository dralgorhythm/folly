#pragma once
#include "app/FxSettings.h"
#include "app/Model.h"
#include "app/Params.h"
#include "engines/Live.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"
#include "worlds/Registry.h"

// The heaviest scenes, the same on a card (SessionParts.cpp) and in the model (tests/qemu/board.cpp).
namespace board {

// The full mix is the stress song with these: bus comp, chorus beside the reverb, a send a lane and an amp.
inline void fullMixFx(app::Project& pj) {
    pj.fx.comp[0] = 1;
    pj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    constexpr int kCrunch = 2, kDrivePct = 50;   // FxParams.cpp kAmpModel, DRIVE
    pj.fx.amp[0][0] = kCrunch;
    pj.fx.amp[0][1] = kDrivePct;
}

// The last two lanes play what comes in, each its open sound and on every other step the last hit on top, tuned: LIVE's
// dearest. One holds SHORTWAVE and is PAWNSHOP's, which hears it, where the build has them. False, and nothing changed:
// no LIVE in this build.
inline bool makeLiveLanes(app::Project& pj) {
    namespace live = engines::live;
    if (!engines::find(core::unit::Live)) return false;
    constexpr int kFirst = app::kSounds - 2;
    for (int p = kFirst; p < app::kSounds; ++p) {
        app::setEngine(pj, p, core::unit::Live, engines::paramsOf);
        app::Sound& s = pj.sounds[p];
        s.mute = 0;
        s.params[live::PLAYS] = live::ALWAYS;
        s.params[live::WHEN] = live::BEAT;
        s.params[live::TUNE] = 70;
        for (app::Ground& g : pj.grounds) {
            app::setSource(g.lanes[p], app::SRC_STEPS);
            for (int i = p & 1; i < cap::kStepsPerBar; i += 2) {
                app::StepCore& st = app::stepAt(g, p, i);
                app::setStepOn(st, true);
                st.vel = 110;
                st.gate = app::gateOf(2 * app::kGatePerStep);
                app::setLock(g, app::stepPos(p, i),
                             (uint8_t)app::lockKeyOf({core::unit::Live, live::WHEN}, core::unit::Live), live::HIT1);
            }
        }
    }
    if (const fx::lane::EffectDesc* d = fx::lane::find(core::unit::LaneShortwave)) {
        fx::lane::Settings& s = pj.sounds[kFirst].slots;
        fx::lane::Record& r = s.rec[s.places()[0]];
        r.effect = d->id;
        fx::lane::defaults(*d, r.v);
    }
    if (const worlds::WorldDesc* d = worlds::find(core::unit::Pawnshop))
        for (app::Ground& g : pj.grounds) {
            app::WorldSetup& w = g.worlds[cap::kWorldSlots - 1];
            w.type = d->id;
            w.hear = kFirst;
            for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->knob[k].def;
            app::intoWorld(g.lanes[kFirst], cap::kWorldSlots - 1, 0, app::COMB_BOTH);
        }
    return true;
}

}   // namespace board
