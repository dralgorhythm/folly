#ifndef __APP_ROLES_VIEWSOURCE_H
#define __APP_ROLES_VIEWSOURCE_H

#include <stdint.h>

#include "gfx/Moves.h"
#include "worlds/WorldHost.h"

namespace app {

namespace v10 { struct WorldSetup; }   // app/Model.h (the model's namespace until the flip's namespace goes)

// What a C4 view (views/View.h) may copy in its frame step: the whole of what views/ sees of the app. A view never includes app/Ui.h; a new
// view that needs more adds a narrow read here, so "a pure drawing of a copy" cannot erode from the frame side. Main loop only.
class ViewSource {
   public:
    virtual ~ViewSource() {}
    // The world slot on show (A or B), copied whole under an AudioHold, its cycle settled after the hold. `channel`: the selected lane's
    // channel on that slot, or worlds::kNoChannel when the lane does not tap it. False: this build has no world view.
    virtual bool worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const = 0;
    // The Ground on show's setup for a slot (0..cap::kWorldSlots-1): what PLAY starts there.
    virtual const v10::WorldSetup& worldSetup(int slot) const = 0;
    // The lane a slot's channel is heard on (the first, when several tap it), or -1: none plays it, or none that is heard.
    virtual int worldLane(int slot, int channel) const = 0;
#if DBOY_RIDE
    // How lately a lane that rides a slot's world (LaneHead RIDE) was struck, in the Ground on show (pattern()): 255 as it is, 0 a quarter of a second later.
    virtual uint8_t worldLoud(int slot) const = 0;
    virtual bool plays() const = 0;   // the transport runs
#endif
    virtual uint16_t rest() const { return 0; }   // worlds::FaceIn::rest
    // The Energy playing now, 0..cap::kRanks-1 (stopped: the Ground's resting level).
    virtual uint8_t worldEnergy() const = 0;
    // The WORLD page is choosing (its top knobs pick the world), and the lane that three bars gives to it, or -1: a lane plays it already.
    virtual bool worldChoosing(int& gives) const = 0;
    virtual const char* upKey() const { return GLYPH_OK; }   // the key that goes up a level, as it is printed
    // One of the world's own knobs is being turned: its setting passes through named ones on the way, and is none of them yet.
    virtual bool worldTurning() const = 0;
    // A world's settings on their way to where they are now (app/Ease.h): a preset moves its scene there and does not swap it.
    virtual void easedWorld(worlds::SlotView& v) const = 0;
    // The clocks a scene goes by (gfx/Moves.h), for the selected lane: for what lives in a scene and is no part of the World.
    virtual gfx::Moves moves() const = 0;
};

}  // namespace app

#endif
