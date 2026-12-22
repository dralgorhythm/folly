#pragma once
// Projects with lanes on worlds (W00), for the hit-list gate (scripts/worlds-*.play) and the world-lane tests (test_world_lanes.cpp). Each starts
// from the new project (its ten sounds) and sets up Ground 0: which world sits in slot A and B, and which lanes tap which channel, how.
#include "app/Model.h"
#include "engines/ColourParams.h"
#include "worlds/Registry.h"

namespace play {

// A world's own defaults in a slot (the knobs its descriptor names).
inline void setWorld(app::Ground& g, int slot, core::UnitId type, uint8_t quantize = 0, uint8_t grid = app::QG_16) {
    app::WorldSetup& w = g.worlds[slot];
    w.type = type;
    if (const worlds::WorldDesc* d = worlds::find(type))
        for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d->knob[k].def;
    w.quantize = quantize;
    w.grid = grid;
}
inline void tap(app::Ground& g, int lane, int slot, int channel, uint8_t combine = app::COMB_WORLD) {
    app::LaneHead& h = g.lanes[lane];
    h.source = app::SRC_WORLD;
    h.world = (uint8_t)slot;
    h.channel = (uint8_t)channel;
    h.combine = combine;
}
// Steps on every `every`th step of lane `lane` from `from`.
inline void steps(app::Ground& g, int lane, int every, int from = 0) {
    for (int i = from; i < g.lanes[lane].len; i += every) app::stepAt(g, lane, i).flags |= app::kStepOn;
}

// Two hats and a bass, for a lane pasted while it plays (scripts/paste-on-the-step.play): lane 10 on every step, each with its own velocity and
// send, lane 9 on beats 2 and 4, and lane 1 a synth whose sound the script turns.
inline void makeHats(app::Project& pj) {
    app::makeNewProject(pj);
    pj.bpm = 132;
    pj.swing = 0;                                    // a 16th starts on its own tick, so the script can paste in its block
    app::Ground& g = pj.grounds[0];
    steps(g, 0, 4);
    steps(g, 8, 8, 4);
    steps(g, 9, 1);
    for (int i = 0; i < g.lanes[9].len; ++i) {
        app::stepAt(g, 9, i).vel = (uint8_t)(40 + i * 5);
        app::setLock(g, app::stepPos(9, i), (uint8_t)(app::kLockColour + engines::colour::DELAY), (int16_t)(i * 20));
    }
}

// Fireflies on A, plain: four flies on four lanes (world only), and one each through AGREE, STEPS SILENCE and BOTH, against a kick on the beat.
inline void makeWorldsFireflies(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;                           // every rank plays, so FILL (P03) does not thin the world lanes these tests read
    g.bars = 2;
    setWorld(g, 0, core::unit::Fireflies);
    for (int l = 0; l < 4; ++l) tap(g, l, 0, l);
    steps(g, 4, 4);                                  // the kick, on the beat
    tap(g, 5, 0, 4, app::COMB_AGREE); steps(g, 5, 8, 3);   // fly 5 (it flashes on the last 16th of each beat) only where steps 4 and 12 agree
    tap(g, 6, 0, 5, app::COMB_STEPS_SILENCE); steps(g, 6, 4);   // fly 6 except on the beat
    tap(g, 7, 0, 6, app::COMB_BOTH); steps(g, 7, 8, 4);   // fly 7 and a backbeat of its own
}

// Sandpile on A, pulled half way to 16ths (it runs 12 ticks ahead), looping every four bars (its HOLD phrase at the default knob is four).
inline void makeWorldsSandpile(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;                           // every rank plays, so FILL (P03) does not thin the world lanes these tests read
    setWorld(g, 0, core::unit::Sandpile, 50, app::QG_16);
    g.worlds[0].cycle = 4;
    for (int l = 0; l < 4; ++l) tap(g, l, 0, l);
    steps(g, 4, 4);
}

// Two worlds coupled: Fireflies on A snapped to 8ths (24 ticks ahead), Aftershock on B hearing the lane that plays fly 1, so every flash is a shock.
// Ground 1 swaps B for Sandpile and lands after Ground 0 (the script queues it): a Ground landing restarts the worlds on its bar line.
inline void makeWorldsCoupled(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;                           // every rank plays, so FILL (P03) does not thin the world lanes these tests read
    g.bars = 2;
    setWorld(g, 0, core::unit::Fireflies, 100, app::QG_8);
    setWorld(g, 1, core::unit::Aftershock);
    g.worlds[1].hear = 0;
    tap(g, 0, 0, 0);
    tap(g, 1, 0, 1);
    for (int c = 0; c < 3; ++c) tap(g, 2 + c, 1, c);
    app::Ground& h = pj.grounds[1];
    h = g;
    setWorld(h, 1, core::unit::Sandpile);
    h.worlds[1].hear = app::kHearNone;
}

}   // namespace play
