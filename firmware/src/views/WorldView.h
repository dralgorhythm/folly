#ifndef __VIEWS_WORLDVIEW_H
#define __VIEWS_WORLDVIEW_H

#include "views/View.h"
#include "worlds/WorldHost.h"

// The WORLD page: the world slot the selected lane taps, as its face draws it over its backdrop. The knobs are
// app::WorldMode's.
namespace views {

extern const ViewDesc kWorld;

// The world slot the app has on show, as it runs; or, stopped or waiting for its bar line, as its setup starts it.
// `v.desc` null: an empty slot.
void worldOnShow(const app::ViewSource& ui, worlds::SlotView& v, int& slot, uint8_t& channel);

// Without the page's names. Returns which world it is and the channel the lane taps, or null: an empty slot.
const worlds::WorldDesc* drawWorldScene(gfx::Canvas& c, const app::ViewSource& ui, uint8_t& channel);

// The backdrops the faces are drawn over (gfx/Backdrop.h), loaded at boot. Null or missing a world's: its face is drawn
// over the plain ground.
void setBackdrops(const gfx::BackdropShelf* shelf);
// a world's, or an engine's scene's (gfx/scenes/Scene.h); null: none loaded
const gfx::Backdrop* backdropOf(core::UnitId unit);

}   // namespace views

#endif
