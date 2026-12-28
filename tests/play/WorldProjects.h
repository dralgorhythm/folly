#pragma once
// Projects with lanes on worlds, for the hit-list gate (scripts/worlds-*.play) and test_world_lanes.cpp
#include "app/Model.h"
#include "engines/ColourParams.h"
#include "worlds/Registry.h"

namespace play {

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
    h.over = 1;
    h.world = (uint8_t)slot;
    h.channel = (uint8_t)channel;
    h.combine = combine;
}
inline void steps(app::Ground& g, int lane, int every, int from = 0) {
    for (int i = from; i < g.lanes[lane].len; i += every) app::setStepOn(app::stepAt(g, lane, i), true);
}

// For scripts/paste-on-the-step.play: lane 10 on every step, each with its own velocity and send; lane 1's sound the
// script turns
inline void makeHats(app::Project& pj) {
    app::makeNewProject(pj);
    pj.bpm = 132;
    pj.swing = 0;   // a 16th starts on its own tick, so the script can paste in its block
    app::Ground& g = pj.grounds[0];
    steps(g, 0, 4);
    steps(g, 8, 8, 4);
    steps(g, 9, 1);
    for (int i = 0; i < g.lanes[9].len; ++i) {
        app::stepAt(g, 9, i).vel = (uint8_t)(40 + i * 5);
        app::setLock(g, app::stepPos(9, i), (uint8_t)(app::kLockColour + engines::colour::DELAY), (int16_t)(i * 20));
    }
}

inline void makeWorldsFireflies(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;   // every rank plays, so FILL does not thin the world lanes
    g.bars = 2;
    setWorld(g, 0, core::unit::Fireflies);
    for (int l = 0; l < 4; ++l) tap(g, l, 0, l);
    steps(g, 4, 4);
    // fly 5 flashes on the last 16th of each beat: only steps 4 and 12 agree
    tap(g, 5, 0, 4, app::COMB_AGREE);
    steps(g, 5, 8, 3);
    tap(g, 6, 0, 5, app::COMB_STEPS_SILENCE);
    steps(g, 6, 4);   // fly 6 except on the beat
    tap(g, 7, 0, 6, app::COMB_BOTH);
    steps(g, 7, 8, 4);   // fly 7 and a backbeat of its own
}

// Pulled half way to 16ths it runs 12 ticks ahead; it loops every four bars, as its HOLD phrase does at the default
// knob
inline void makeWorldsSandpile(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;   // as above
    setWorld(g, 0, core::unit::Sandpile, 50, app::QG_16);
    g.worlds[0].cycle = 4;
    for (int l = 0; l < 4; ++l) tap(g, l, 0, l);
    steps(g, 4, 4);
}

// Fireflies snapped to 8ths runs 24 ticks ahead, and every flash is a shock to Aftershock. Ground 1 swaps B for
// Sandpile: its landing restarts the worlds on its bar line.
inline void makeWorldsCoupled(app::Project& pj) {
    app::makeNewProject(pj);
    app::Ground& g = pj.grounds[0];
    g.rest = app::EN_PEAK;   // as above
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
