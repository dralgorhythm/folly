#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/String.h"
#include "gfx/scenes/Scene.h"

namespace gfx {
namespace {
struct Row {
    core::UnitId engine;
    uint8_t excite, body;   // the first knob of each of the two pages it is on
    SceneDraw draw;
};
constexpr Row kScenes[] = {
    {core::unit::Drum, engines::drum::A_SRC, engines::drum::A_SHAPE, scenes::rainGarden},
    {core::unit::String, engines::string::HARDNESS, engines::string::TUNE, scenes::rooftops},
    {core::unit::Metal, engines::metal::SET, engines::metal::LO_FREQ, scenes::snowPorch},
    {core::unit::Modal, engines::modal::HARDNESS, engines::modal::MATERIAL, scenes::autumnPond},
    {core::unit::Fm, engines::fm::RATIO, engines::fm::TUNE, scenes::observatory},
};
}  // namespace

SceneDraw sceneOf(core::UnitId engine, const engines::PageDef& page) {
    for (const Row& r : kScenes)
        if (r.engine == engine && (page.knob[0] == r.excite || page.knob[0] == r.body)) return r.draw;
    return nullptr;
}

}  // namespace gfx
