#ifndef __VIEWS_WORLDVIEW_H
#define __VIEWS_WORLDVIEW_H

#include "views/View.h"

// The WORLD page (U04): the world slot the selected lane taps, as its face draws it over its backdrop. The knobs are app::WorldMode's.
namespace views {

extern const ViewDesc kWorld;

// The backdrops the faces are drawn over (gfx/Backdrop.h), loaded off the card at boot on the board and preloaded in the browser and the host
// tests. Null or missing a world's: its face is drawn over the plain ground.
void setBackdrops(const gfx::BackdropShelf* shelf);

}  // namespace views

#endif
