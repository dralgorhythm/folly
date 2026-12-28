#ifndef __APP_ROLES_VIEWSOURCE_H
#define __APP_ROLES_VIEWSOURCE_H

#include <stdint.h>

#include "gfx/Moves.h"
#include "worlds/WorldHost.h"

namespace app {

namespace v10 {
struct WorldSetup;
}   // app/Model.h

// What a C4 view (views/View.h) may copy in its frame step. A view must never include app/Ui.h; one that needs more
// adds a narrow read here. Main loop only.
class ViewSource {
   public:
    virtual ~ViewSource() {}
    // The world slot on show, copied whole under an AudioHold. `channel`: the selected lane's on it, or
    // worlds::kNoChannel. False: this build has no world view.
    virtual bool worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const = 0;
    // In the Ground on show: what PLAY starts there.
    virtual const v10::WorldSetup& worldSetup(int slot) const = 0;
    // The first lane heard on that channel, or -1.
    virtual int worldLane(int slot, int channel) const = 0;
    // How lately a lane that rides the slot's world was struck: 255 now, 0 a quarter of a second later.
    virtual uint8_t worldLoud(int slot) const = 0;
    virtual bool plays() const = 0;   // the transport runs
    virtual uint16_t rest() const { return 0; }   // worlds::FaceIn::rest
    // 0..cap::kRanks-1 (stopped: the Ground's resting level).
    virtual uint8_t worldEnergy() const = 0;
    // The WORLD page's top knobs pick the world.
    virtual bool worldChoosing() const = 0;
    virtual const char* upKey() const { return GLYPH_OK; }   // as printed
    // Views must not name the setting it passes through.
    virtual bool worldTurning() const = 0;
    // Towards where they are now (app/Ease.h), so a preset moves its scene instead of swapping it.
    virtual void easedWorld(worlds::SlotView& v) const = 0;
    // The clocks a scene goes by, for the selected lane.
    virtual gfx::Moves moves() const = 0;
};

}   // namespace app

#endif
