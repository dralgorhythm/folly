#ifndef __VIEWS_WORLDVIEW_H
#define __VIEWS_WORLDVIEW_H

#include "views/View.h"
#include "worlds/WorldHost.h"

// The WORLD page: the world slot the selected lane taps, drawn by its face over its backdrop. The knobs are
// app::WorldMode's.
namespace views {

extern const ViewDesc kWorld;

// The world slot on show, as it runs; or, stopped or waiting for its bar line, as its setup starts it. `v.desc` null:
// an empty slot.
void worldOnShow(const app::ViewSource& ui, worlds::SlotView& v, int& slot, uint8_t& channel);

// Without the page's names. Returns the world and the channel the lane taps; null: an empty slot.
const worlds::WorldDesc* drawWorldScene(gfx::Canvas& c, const app::ViewSource& ui, uint8_t& channel);

// The faces' backdrops (gfx/Backdrop.h), loaded at boot. Without one, a face is drawn over the plain ground.
void setBackdrops(const gfx::BackdropShelf* shelf);
// null: none loaded
const gfx::Backdrop* backdropOf(core::UnitId unit);

}   // namespace views

#endif
