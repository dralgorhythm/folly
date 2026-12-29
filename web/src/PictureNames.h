// Which unit or picture a baked backdrop belongs to, by its file's name: the browser and the host tests hold the
// pictures by name, the card by number (tools/make_sd_content.py). A picture that is no World's or engine's must have a
// row here (tests/app/ScreenStates.h).
#pragma once
#include <strings.h>

#include <string>

#include "core/PictureId.h"
#include "engines/Registry.h"
#include "gfx/Cast.h"
#include "worlds/Registry.h"

inline core::UnitId pictureNamed(std::string name) {
    static constexpr struct {
        const char* name;
        core::UnitId id;
    } kPictures[] = {
        {"sampler", core::unit::Sampler},   // its pages are not in the engine registry
        {"fxdelay", core::unit::FxDelay},
        {"fxreverb", core::unit::FxReverb},
        {"fxchorus", core::unit::FxChorus},
        {"movers", core::unit::Movers},
        {"evening", core::unit::Evening},
        {"porch", core::unit::Porch},
        {"finds_beach", core::unit::FindsBeach},
        {"finds_village", core::unit::FindsVillage},
        {"finds_woods", core::unit::FindsWoods},
        {"finds_lake", core::unit::FindsLake},
        {"theatre", core::unit::Theatre},
        {"eveninglake", core::unit::EveningLake},
        {"forge", core::unit::Forge},
        {"ciderpress", core::unit::CiderPress},
        {"sunfield", core::unit::SunField},
        {"fountains", core::unit::Fountains},
        {"lavender", core::unit::Lavender},
        {"television", core::unit::Television},
        {"orchard", core::unit::Orchard},
        {"sill", core::unit::Sill},
        {"wharf", core::unit::Wharf},
        {"iceship", core::unit::IceShip},
        {"house", core::unit::House},
        {"lamproom", core::unit::LampRoom},
        {"chapel", core::unit::Chapel},
        {"wireless", core::unit::Wireless},
        {"hill_town", core::unit::HillTown},
        {"foldcliff", core::unit::FoldCliff},
        {"openwater", core::unit::OpenWater},
        {"jetty", core::unit::Jetty},
        {"cables", core::unit::Cables},
        {"pets", core::unit::Pets},
    };
    static const std::string kEnd = "_cast";   // a scene's figures (gfx/Cast.h)
    const bool cast = name.size() > kEnd.size() && name.compare(name.size() - kEnd.size(), kEnd.size(), kEnd) == 0;
    if (cast) name.resize(name.size() - kEnd.size());
    core::UnitId id = core::kNoUnit;
    for (const auto& p : kPictures)
        if (name == p.name) id = p.id;
    for (int i = 0; i < worlds::count(); ++i)
        if (strcasecmp(worlds::at(i)->name, name.c_str()) == 0) id = worlds::at(i)->id;
    for (int i = 0; i < engines::count(); ++i)
        if (strcasecmp(engines::at(i)->name, name.c_str()) == 0) id = engines::at(i)->id;
    return cast && id != core::kNoUnit ? (core::UnitId)(id + gfx::kCast) : id;
}
