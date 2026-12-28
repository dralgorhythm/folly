// Every engine and World this build knows has all its parts: the registries are walked, so a new row needs nothing
// here. A missing cost is the ARM job's to catch (tools/qemu_kernels.py).
#include <stdio.h>
#include <string.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "app/Params.h"
#include "core/Id.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"
#include "gfx/Canvas.h"
#include "gfx/scenes/Scene.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

namespace {
int checks = 0, fails = 0;

enum class Part { Presets, Level, ExciteScene, BodyScene, Browse, Face };
struct Without {
    core::UnitId unit;
    Part part;
    const char* why;
};
const Without kWithout[] = {
    {core::unit::Transport, Part::Presets, "it is the clock: readings only, no knob to set"},
    {core::unit::Transport, Part::Face, "it is the clock, and has no WORLD page"},
};
bool without(core::UnitId unit, Part part) {
    for (const Without& w : kWithout)
        if (w.unit == unit && w.part == part) return true;
    return false;
}

void has(bool there, core::UnitId unit, const char* name, Part part, const char* missing) {
    ++checks;
    const bool excused = without(unit, part);
    if (there != excused) return;
    ++fails;
    if (there) printf("FAIL %s: it has the part now, so take its row out of kWithout: %s\n", name, missing);
    else printf("FAIL %s: %s\n", name, missing);
}

bool distinct(int n, const std::function<const char*(int)>& name) {
    std::set<std::string> seen;
    for (int i = 0; i < n; ++i)
        if (!name(i) || !*name(i) || !seen.insert(name(i)).second) return false;
    return true;
}

bool scene(const engines::EngineDesc& d, engines::Group group) {
    for (int p = 0; p < d.nPages; ++p)
        if (d.pages[p].group == group) return gfx::hasScene(d.id, d.pages[p]);
    return false;
}
bool browsed(core::UnitId engine) {
    for (int i = 0; i < app::presetEngineCount(); ++i)
        if (app::presetEngineAt(i) == engine) return true;
    return false;
}

void engine(const engines::EngineDesc& d) {
    const auto need = [&](bool there, Part part, const char* missing) { has(there, d.id, d.name, part, missing); };
    need(d.presets.count > 0 && distinct(d.presets.count, [&](int i) { return d.presets.name(i); }), Part::Presets,
         "no presets, or two of one name: end its kDesc with presetRows(kPresets)");
    need(d.level != nullptr, Part::Level,
         "no level(): the voice thief takes every voice of it for a loud one (engines/Engine.h)");
    need(scene(d, engines::Group::Excite), Part::ExciteScene,
         "no scene behind the first face of EXCITE: a row in gfx/scenes/Scenes.cpp");
    need(scene(d, engines::Group::Body), Part::BodyScene,
         "no scene behind the first face of BODY: a row in gfx/scenes/Scenes.cpp");
    need(browsed(d.id), Part::Browse, "BROWSE does not list it: rows of kEnginePresets in app/Params.cpp");
    ++checks;
    // values() is read nParams long
    if (d.presets.count && d.presets.rowBytes < sizeof(const char*) + d.nParams * sizeof(int16_t)) {
        ++fails;
        printf("FAIL %s: a preset row is shorter than its %d parameters: size kPresets by kParams\n", d.name,
               d.nParams);
        return;
    }
    ++checks;
    for (int i = 0; i < d.presets.count; ++i)
        for (int k = 0; k < d.nParams; ++k) {
            const int v = d.presets.values(i)[k];
            if (d.params[k].lo <= v && v <= d.params[k].hi) continue;
            ++fails;
            printf("FAIL %s: preset %s sets %s to %d, outside %d..%d\n", d.name, d.presets.name(i), d.params[k].name, v,
                   d.params[k].lo, d.params[k].hi);
        }
}

// By itself, struck on every bar line.
constexpr int kArt = 3;
worlds::SlotView played(const worlds::WorldDesc& d, int ticks) {
    worlds::SlotView v;
    memcpy(v.knobs, d.preset[0].knobs, sizeof v.knobs);
    d.reset(v.state, 7, v.knobs);
    for (int t = 0; t < ticks; ++t) {
        worlds::WorldHit hits[cap::kWorldChannels];
        const worlds::WorldHit struck{0, 110, 0, 0};
        worlds::WorldIn in{};
        worlds::WorldOut out{};
        in.tick = (core::Tick)t;
        in.knobs = v.knobs;
        in.seed = 7;
        in.heard = &struck;
        in.nHeard = t % (int)core::kTicksPerBar == 0;
        out.hits = hits;
        out.cap = cap::kWorldChannels;
        d.tick(v.state, in, out);
        memcpy(v.readings, out.readings, sizeof v.readings);
    }
    return v;
}
std::vector<uint16_t> picture(const worlds::WorldDesc& d, const worlds::SlotView& v, int ch, int rest = 0) {
    static uint8_t arena[192 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    worlds::FaceIn in{v.state, v.knobs, {}, 32768, (uint8_t)ch, 0, 0xf0c060, {}, {}, nullptr};
    // one lane's colour on all: only the marks may differ
    for (int i = 0; i < d.channels; ++i) in.lane[i] = in.part[i] = 0xd05080;
    memcpy(in.readings, v.readings, sizeof in.readings);
    in.rest = (uint16_t)rest;
    gfx::Canvas c(arena, sizeof arena);
    c.fill(0, 0, gfx::kWidth, gfx::kHeight, 0x404858);
    d.face(in, c, worlds::WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
    std::vector<uint16_t> px;
    for (int y = 0; y < gfx::kHeight; y += 20) {
        c.raster(strip, y, 20);
        px.insert(px.end(), strip, strip + gfx::kWidth * 20);
    }
    return px;
}

// A lane that hears another part of a World marks another part of its scene.
void channelShows(const worlds::WorldDesc& d) {
    // art px; what the page's own line covers does not count
    constexpr int kTop = 32 * kArt, kLines = 148 * kArt, kLeast = 100, kBars = 2;
    const worlds::SlotView v = played(d, kBars * (int)core::kTicksPerBar);
    std::vector<uint16_t> was = picture(d, v, 0);
    for (int ch = 1; ch < d.channels; ++ch) {
        const std::vector<uint16_t> now = picture(d, v, ch);
        int moved = 0;
        for (int y = kTop + 1; y < kLines; y += kArt)
            for (int x = 1; x < gfx::kWidth; x += kArt)
                moved += was[(size_t)(y * gfx::kWidth + x)] != now[(size_t)(y * gfx::kWidth + x)];
        ++checks;
        if (moved < kLeast) {
            ++fails;
            printf(
                "FAIL %s: CHANNEL from %s to %s changes %d art pixels of its scene, under %d: mark the part the lane hears (worlds/Mine.h)\n",
                d.name, d.channelName[ch - 1], d.channelName[ch], moved, kLeast);
        }
        was = now;
    }
}

void comesToRest(const worlds::WorldDesc& d) {
    constexpr int kStops = 4, kStop = 2 * (int)core::kTicksPerBar + 5, kApart = 41;
    for (int i = 0; i < kStops; ++i) {
        const worlds::SlotView v = played(d, kStop + i * kApart);
        const std::vector<uint16_t> still = picture(d, v, 0, worlds::kRestTicks);
        // 8 beats: two seconds of the fastest song
        for (const int later : {worlds::kRestTicks + 1, 2 * worlds::kRestTicks, 8 * worlds::kRestTicks}) {
            ++checks;
            if (picture(d, v, 0, later) == still) continue;
            ++fails;
            printf(
                "FAIL %s: stopped at tick %d, its scene still moves %d ticks later: it rests by worlds::kRestTicks (worlds/World.h, FaceIn::rest)\n",
                d.name, kStop + i * kApart, later);
        }
    }
}

void world(const worlds::WorldDesc& d) {
    if (d.face && d.presets) channelShows(d);
    if (d.face && d.presets) comesToRest(d);
    const auto need = [&](bool there, Part part, const char* missing) { has(there, d.id, d.name, part, missing); };
    need(d.presets > 0 && distinct(d.presets, [&](int i) { return d.preset[i].name; }), Part::Presets,
         "no presets, or two of one name: kPreset, kPresets in its kDesc");
    need(d.face != nullptr, Part::Face, "no face (the WORLD page's scene) in its kDesc");
    uint8_t own[worlds::kKnobs];
    for (int k = 0; k < worlds::kKnobs; ++k) own[k] = d.knob[k].def;
    ++checks;
    if (d.presets && worlds::presetOf(d, own) < 0) {
        ++fails;
        printf("FAIL %s: its knobs' defaults are none of its presets (worlds/World.h)\n", d.name);
    }
}
}   // namespace

int main() {
    for (int i = 0; i < engines::count(); ++i) engine(*engines::at(i));
    for (int i = 0; i < worlds::count(); ++i) world(*worlds::at(i));
    // the ends of the ranges kept for other builds and their cast sheets (tools/id_ranges.py), main's own cast numbers,
    // and the last id
    for (const int id : {1000, 1999, 20000, 20999, 21000, 21999, 0xFFFF}) {
        const core::UnitId u = (core::UnitId)id;
        ++checks;
        if (engines::find(u) || worlds::find(u) || fx::lane::find(u)) {
            ++fails;
            printf("FAIL id %d: a registry of main's has a row for it\n", id);
        }
    }
    printf("units: %d engines, %d Worlds, %d checks, %d failed\n", engines::count(), worlds::count(), checks, fails);
    return fails ? 1 : 0;
}
