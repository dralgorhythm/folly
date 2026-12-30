#include "app/Params.h"
#include "engines/Bow.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Live.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/String.h"
#include "gfx/scenes/Scene.h"

namespace gfx {
namespace {
struct Row {
    core::UnitId engine;
    uint8_t excite, body;   // the first knob of each of its two pages
    SceneDraw draw;
};
constexpr Row kScenes[] = {
    {core::unit::Drum, engines::drum::A_SRC, engines::drum::A_SHAPE, scenes::rainGarden},
    {core::unit::String, engines::string::HARDNESS, engines::string::TUNE, scenes::rooftops},
    {core::unit::Metal, engines::metal::SET, engines::metal::LO_FREQ, scenes::snowPorch},
    {core::unit::Modal, engines::modal::HARDNESS, engines::modal::TUNE, scenes::autumnPond},
    {core::unit::Fm, engines::fm::RATIO, engines::fm::TUNE, scenes::aquarium},
    {core::unit::Grain, engines::grain::SAMPLE, engines::grain::TUNE, scenes::rainField},
    {core::unit::Prism, engines::prism::MODEL, engines::prism::CUTOFF, nullptr},
    // AMP: the same scene
    {core::unit::Prism, engines::prism::ATK_CURVE, engines::prism::ATK_CURVE, nullptr},
    {core::unit::Bow, engines::bow::HAND, engines::bow::TUNE, scenes::nextDoor},
    {core::unit::Live, engines::live::PLAYS, engines::kNoParam, scenes::sliceOfCake},
};
const Row* rowOf(core::UnitId engine, const engines::PageDef& page) {
    for (const Row& r : kScenes)
        if (r.engine == engine && (page.knob[0] == r.excite || page.knob[0] == r.body)) return &r;
    return nullptr;
}
}   // namespace

SceneDraw sceneOf(core::UnitId engine, const engines::PageDef& page) {
    if (scenes::isAmpPlace(engine, page)) return scenes::ampPlace;
    const Row* r = rowOf(engine, page);
    return r ? r->draw : nullptr;
}
bool hasScene(core::UnitId engine, const engines::PageDef& page) {
    return !scenes::isAmpPlace(engine, page) && rowOf(engine, page);
}
SceneDraw samplerScene(int page) {
    return page == app::PG_SMP ? scenes::beach : page == app::PG_SFLT ? scenes::beachWave : nullptr;
}

}   // namespace gfx
