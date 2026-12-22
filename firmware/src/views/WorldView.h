#ifndef __VIEWS_WORLDVIEW_H
#define __VIEWS_WORLDVIEW_H

#include "views/View.h"
#include "worlds/WorldHost.h"

// The WORLD page (U04): the world slot the selected lane taps, as its face draws it over its backdrop. The knobs are app::WorldMode's.
namespace views {

extern const ViewDesc kWorld;

// The world slot the app has on show, as it runs; or, stopped or waiting for its bar line, as its setup starts it, so a picture of it shows what
// PLAY (or the bar) brings. `v.desc` null: an empty slot.
void worldOnShow(const app::ViewSource& ui, worlds::SlotView& v, int& slot, uint8_t& channel);

// Its scene alone, the page's names left off (SOURCE, on a lane it plays): which world it is and the channel the lane taps, or null: an empty slot.
const worlds::WorldDesc* drawWorldScene(gfx::Canvas& c, const app::ViewSource& ui, uint8_t& channel);

// The backdrops the faces are drawn over (gfx/Backdrop.h), loaded off the card at boot on the board and preloaded in the browser and the host
// tests. Null or missing a world's: its face is drawn over the plain ground.
void setBackdrops(const gfx::BackdropShelf* shelf);
const gfx::Backdrop* backdropOf(core::UnitId unit);   // a world's, or an engine's scene's (gfx/scenes/Scene.h); null: none loaded

}  // namespace views

#endif
