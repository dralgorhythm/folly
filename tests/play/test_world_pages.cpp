// Every World's picture under the address and undefined-behaviour checks. A World in a song's slot, saved, loaded and seen on WORLD and SOURCE: every row
// of the registry, world zero too, which a song from before #640 may name (#1845). And each World played for minutes and drawn at every tick, by its
// presets and by knobs at random: what a picture works out from a state only now and then is met here (#1847).
//   ctest --test-dir tests/build -R world_pages
#include <stdio.h>
#include <string.h>

#include <memory>
#include <random>
#include <string>
#include <vector>

#include "HostServices.h"
#include "PlayRun.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

using namespace worlds;

namespace {
int fails = 0;
std::string at_;   // what is on, for the checks' own report
void ok(bool good, const char* what) { if (!good) { ++fails; printf("FAIL %s: %s\n", at_.c_str(), what); } }

constexpr int kLane = 2;   // count-ok: the demo's lane that a World plays

void pages(const WorldDesc& d) {
    at_ = std::string(d.name) + " in a song's slot";
    play::Script s;
    s.build = [](app::Project& pj) { app::makeDemo(pj); };
    play::Runner r(s);
    const int g = r.tp.pat, slot = r.pj->grounds[g].lanes[kLane].world;
    ok(heardFrom(r.pj->grounds[g].lanes[kLane]) == app::SRC_WORLD, "the demo's lane is a World's no more");
    r.pj->grounds[g].worlds[slot].type = d.id;
    MemSink file;
    ok(app::writeProject(*r.pj, file, r.lib), "it saves");
    MemSource in(file.bytes);
    const auto scratch = std::make_unique<app::Project>();
    ok(app::readProject(in, *scratch, *r.pj, r.lib), "it loads");
    ok(r.pj->grounds[g].worlds[slot].type == (placeOf(d.id) ? d.id : core::kNoUnit), "a World comes back, and what no slot may hold is an empty slot");
    r.ui->layerDown(kLane, 0, 0);
    r.ui->layerUp(kLane);
    for (const app::Key k : {app::Key::Osc2, app::Key::Osc1}) {
        r.ui->keyDown(k);
        r.ui->keyUp(k);
        r.screenHash();
    }
    ok(r.errors.empty(), "its pages are drawn");
}

void minutes(const WorldDesc& d, std::mt19937& rng) {
    constexpr int kRuns = 8, kBars = 32;   // about a minute each
    static uint8_t arena[192 * 1024];       // (tests/app/ScreenStates.h renderScreen)
    static Slot s;
    static SlotView v;
    gfx::Canvas c(arena, sizeof arena);
    TimedHit out[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    const WorldHit kick{0, 110, 64, 0};
    for (int run = 0; run < kRuns; ++run) {
        uint8_t knobs[kKnobs];
        if (run % 2 == 0 && run / 2 < d.presets) memcpy(knobs, d.preset[run / 2].knobs, sizeof knobs);
        else for (uint8_t& k : knobs) k = (uint8_t)(rng() % 128);
        at_ = std::string(d.name) + ", run " + std::to_string(run);
        s = Slot{};
        start(s, &d, (uint32_t)run + 1, knobs);
        s.mischief = (uint8_t)(run % 3 * 60);
        for (Tick t = 0; t < kBars * kTicksPerBar; ++t) {
            const bool hears = d.ear == Ear::Needs && t % (2 * kTicksPerBeat) == 0;
            tick(s, t, out, sizeof out / sizeof out[0], hears ? &kick : nullptr, hears);
            view(s, t + 1, v);
            settle(v);
            FaceIn in{v.state, v.knobs, {}, v.cycle, (uint8_t)(run % 2 ? 0 : kNoChannel), v.mischiefFired, 0xf0c060, {}, {}};
            for (uint32_t& l : in.lane) l = 0xc8602e;
            memcpy(in.part, in.lane, sizeof in.part);
            memcpy(in.readings, v.readings, sizeof in.readings);
            in.plays = true;
            in.now = v.ran();
            in.hand = &v.hand;
            c.begin(0);
            d.face(in, c, WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
        }
        ok(!c.overflowed(), "the display list holds it");
    }
}
}   // namespace

extern "C" void __asan_on_error() { fprintf(stderr, "%s\n", at_.c_str()); }

int main() {
    std::mt19937 rng(1);
    for (int i = 0; i < count(); ++i) pages(*at(i));
    for (int p = 1; p <= places(); ++p) minutes(*atPlace(p), rng);
    printf("world_pages: %d Worlds in a slot, %d played and drawn, %d failed\n", count(), places(), fails);
    return fails ? 1 : 0;
}
