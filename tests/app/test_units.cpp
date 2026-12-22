// Every engine and World this build knows has all its parts. The registries are walked, so a new row is held to this with nothing to edit
// here; a failure names the unit, the part, and where the part goes. A part a unit does without on purpose is a row of kWithout, with why.
// (An engine's cost sweep and a World's cost row are the ARM job's to miss: tests/qemu/costs.cpp, tools/qemu_kernels.py.)
//   tests/build/units_test
#include <stdio.h>
#include <string.h>

#include <functional>
#include <set>
#include <string>

#include "app/Params.h"
#include "core/Id.h"
#include "engines/Registry.h"
#include "gfx/scenes/Scene.h"
#include "worlds/Registry.h"

namespace {
int checks = 0, fails = 0;

enum class Part { Presets, Level, ExciteScene, BodyScene, Browse, Face };
struct Without { core::UnitId unit; Part part; const char* why; };
const Without kWithout[] = {
    {core::unit::Transport, Part::Presets, "it is the clock: readings only, no knob to set"},
    {core::unit::Transport, Part::Face, "it is the clock, and has no WORLD page"},
};
bool without(core::UnitId unit, Part part) {
    for (const Without& w : kWithout) if (w.unit == unit && w.part == part) return true;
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

// Names a player can tell apart, none empty.
bool distinct(int n, const std::function<const char*(int)>& name) {
    std::set<std::string> seen;
    for (int i = 0; i < n; ++i) if (!name(i) || !*name(i) || !seen.insert(name(i)).second) return false;
    return true;
}

bool scene(const engines::EngineDesc& d, engines::Group group) {
    for (int p = 0; p < d.nPages; ++p) if (d.pages[p].group == group) return gfx::hasScene(d.id, d.pages[p]);   // the key's first face
    return false;
}
bool browsed(core::UnitId engine) {
    for (int i = 0; i < app::presetEngineCount(); ++i) if (app::presetEngineAt(i) == engine) return true;
    return false;
}

void engine(const engines::EngineDesc& d) {
    const auto need = [&](bool there, Part part, const char* missing) { has(there, d.id, d.name, part, missing); };
    need(d.presets.count > 0 && distinct(d.presets.count, [&](int i) { return d.presets.name(i); }), Part::Presets,
         "no presets, or two of one name: end its kDesc with presetRows(kPresets)");
    need(d.level != nullptr, Part::Level, "no level(): the voice thief takes every voice of it for a loud one (engines/Engine.h)");
    need(scene(d, engines::Group::Excite), Part::ExciteScene, "no scene behind the first face of EXCITE: a row in gfx/scenes/Scenes.cpp");
    need(scene(d, engines::Group::Body), Part::BodyScene, "no scene behind the first face of BODY: a row in gfx/scenes/Scenes.cpp");
    need(browsed(d.id), Part::Browse, "BROWSE does not list it: rows of kEnginePresets in app/Params.cpp");
    ++checks;
    if (d.presets.count && d.presets.rowBytes < sizeof(const char*) + d.nParams * sizeof(int16_t)) {   // (values() is read nParams long)
        ++fails;
        printf("FAIL %s: a preset row is shorter than its %d parameters: size kPresets by kParams\n", d.name, d.nParams);
        return;
    }
    ++checks;
    for (int i = 0; i < d.presets.count; ++i)
        for (int k = 0; k < d.nParams; ++k) {
            const int v = d.presets.values(i)[k];
            if (d.params[k].lo <= v && v <= d.params[k].hi) continue;
            ++fails;
            printf("FAIL %s: preset %s sets %s to %d, outside %d..%d\n", d.name, d.presets.name(i), d.params[k].name, v, d.params[k].lo, d.params[k].hi);
        }
}

void world(const worlds::WorldDesc& d) {
    const auto need = [&](bool there, Part part, const char* missing) { has(there, d.id, d.name, part, missing); };
    need(d.presets > 0 && distinct(d.presets, [&](int i) { return d.preset[i].name; }), Part::Presets, "no presets, or two of one name: kPreset, kPresets in its kDesc");
    need(d.draw && d.face, Part::Face, "no draw (the lane cell) or no face (the WORLD page's scene) in its kDesc");
    uint8_t own[worlds::kKnobs];
    for (int k = 0; k < worlds::kKnobs; ++k) own[k] = d.knob[k].def;
    ++checks;
    if (d.presets && worlds::presetOf(d, own) < 0) { ++fails; printf("FAIL %s: its knobs' defaults are none of its presets (worlds/World.h)\n", d.name); }
}
}  // namespace

int main() {
    for (int i = 0; i < engines::count(); ++i) engine(*engines::at(i));
    for (int i = 0; i < worlds::count(); ++i) world(*worlds::at(i));
    printf("units: %d engines, %d Worlds, %d checks, %d failed\n", engines::count(), worlds::count(), checks, fails);
    return fails ? 1 : 0;
}
