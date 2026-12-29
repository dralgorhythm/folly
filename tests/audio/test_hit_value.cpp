// A World hit's value reaches the engine that plays it (C1), also through a lane that FOLLOWs and after a wait for
// room. A step's and a key's is 0. DRUM's row is swapped for one that notes what start() is given.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Transport.h"
#include "audio/Instrument.h"
#include "core/Registry.h"
#include "engines/Bow.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "fx/lane/LaneFx.h"
#include "worlds/Registry.h"

namespace {
struct Start {
    core::NoteEvent ev;
    int block;
};
std::vector<Start> gStarts;
int gBlock = 0;
engines::EngineDesc listening() {
    engines::EngineDesc d = engines::drum::kDesc;
    d.start = [](void* v, const void* p, const core::NoteEvent& ev, const engines::HitCtx& c) {
        gStarts.push_back({ev, gBlock});
        engines::drum::kDesc.start(v, p, ev, c);
    };
    return d;
}
}   // namespace
namespace engines::drum_listened {
extern const EngineDesc kDesc;
const EngineDesc kDesc = listening();
}
#define drum drum_listened
#include "engines/Registry.cpp"
#undef drum

using namespace app;

namespace {

int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kRate = 44100, kBlock = 32;
constexpr int kWorldLane = 1, kFollower = 2, kSteps = 3;
SampleLib lib;

// never 0, and another on each step of two bars
uint8_t valueAt(core::Tick t) { return (uint8_t)(1 + core::stepOf(t) % 127); }

worlds::WorldDesc counting() {
    worlds::WorldDesc d = *worlds::find(core::unit::Tombola);
    d.tick = [](void*, const worlds::WorldIn& in, worlds::WorldOut& out) {
        if (core::subOf(in.tick) == 0 && out.n < out.cap) out.hits[out.n++] = {0, 100, valueAt(in.tick), 0};
    };
    return d;
}

struct Rig {
    std::unique_ptr<Project> pj = std::make_unique<Project>();
    Transport tp;
    std::unique_ptr<audio::Instrument> in = std::make_unique<audio::Instrument>();
    explicit Rig(int followers, float (*load)() = nullptr) {
        makeDefaultProject(*pj);
        Ground& g = pj->grounds[0];
        for (StepCore& s : g.steps) setStepOn(s, false);
        for (int l = 0; l < kSounds; ++l) {
            const uint8_t ch = pj->sounds[l].midiCh;
            makeSound(pj->sounds[l], core::unit::Drum, engines::paramsOf);
            pj->sounds[l].midiCh = ch;
            pj->sounds[l].mute = l < kWorldLane || (l > kSteps && l >= kSteps + followers);
            setSource(g.lanes[l], SRC_STEPS);
            g.lanes[l].lean = 0;
        }
        g.worlds[0].type = core::unit::Tombola;
        g.lanes[kWorldLane].over = 1;
        g.lanes[kWorldLane].world = 0;
        g.lanes[kWorldLane].channel = 0;
        for (int l = kFollower; l < kSounds; ++l) {
            if (l == kSteps) continue;
            setSource(g.lanes[l], SRC_FOLLOW);
            g.lanes[l].follow = kWorldLane;
        }
        for (int i = 0; i < 16; i += 2) setStepOn(stepAt(g, kSteps, i), true);
        in->init(kRate, *pj, tp, lib);
        if (load) in->setLoadSource(load);
        gStarts.clear();
        gBlock = 0;
        tp.playing = 1;
        tp.playGen = 1;
    }
    void run(double seconds) {
        float l[kBlock], r[kBlock];
        for (int b = (int)(seconds * kRate / kBlock); b > 0; --b, ++gBlock) {
            in->beginBlock();
            in->render(l, r, kBlock);
        }
    }
};

}   // namespace

int main() {
    static const worlds::WorldDesc world = counting();
    worlds::lend(&world);
    {
        Rig r(0);
        r.run(4.0);
        int n[kSounds] = {}, wrong[kSounds] = {};
        for (const Start& s : gStarts) {
            ++n[s.ev.lane];
            wrong[s.ev.lane] += s.ev.value != (s.ev.lane == kSteps ? 0 : valueAt(s.ev.tick));
        }
        printf("  starts: World %d, follower %d, steps %d\n", n[kWorldLane], n[kFollower], n[kSteps]);
        ok(n[kWorldLane] >= 16 && !wrong[kWorldLane], "the World's lane plays each hit's own value");
        ok(n[kFollower] >= 16 && !wrong[kFollower], "so does a lane that follows it");
        ok(n[kSteps] >= 8 && !wrong[kSteps], "a step's is 0");
    }
    // the same two bars with room and with little: how many starts came a block or more later
    std::vector<Start> roomy;
    for (float (*load)() : {+[] { return 0.2f; }, +[] { return 0.84f; }}) {
        Rig r(7, load);
        r.run(4.0);
        if (roomy.empty()) {
            roomy = gStarts;
            continue;
        }
        int waited = 0, wrong = 0;
        for (const Start& s : gStarts) {
            wrong += s.ev.value != (s.ev.lane == kSteps ? 0 : valueAt(s.ev.tick));
            for (const Start& o : roomy)
                waited += o.ev.lane == s.ev.lane && o.ev.tick == s.ev.tick && s.block > o.block;
        }
        printf("  starts %d, with room %d, waited %d\n", (int)gStarts.size(), (int)roomy.size(), waited);
        ok(waited > 16 && !wrong, "a hit that waited for room still has its value");
    }
    worlds::lend(nullptr);
    printf("hit_value: %d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
