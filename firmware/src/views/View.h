#ifndef __VIEWS_VIEW_H
#define __VIEWS_VIEW_H

#include <stdint.h>

#include "core/capacity/Screen.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "worlds/World.h"

namespace app {
class ViewSource;
}

// C4, the view contract: the host's own, and no place to add to. A World draws through worlds::WorldDesc::face (C2),
// which the one view there is, views::kWorld (views/WorldView.cpp), calls. Every other page is a plain draw function in
// gfx/pages, with its row in app/PanelState.h's FOLLY_MODES.
//
//   * `frame` runs on the main loop before the frame is drawn and must copy everything the view reads into the view's
//   state (at most cap::kViewStateBytes). It sees the app only through app/roles/ViewSource.h, never app::Ui: what the
//   audio interrupt moves comes copied under the role's AudioHold.
//   * `draw` is a pure function of that state: no Project, Transport or engine reads, so host, WASM and board draw the
//   same frame.
//   * `backdrop` is the static scene the frame is begun over, or null: an unchanged one costs no tiles
//   (Canvas::begin(const Backdrop&)).
//
// The knobs are app::Ui's (app/modes); a view's tile budget is docs/LEDGER.md's "Screens" row
// (tests/app/test_screen_budget.cpp).
namespace views {

using Rect = worlds::WorldRect;   // C2's rect

struct ViewDesc {
    const char* name;
    uint16_t stateBytes;   // <= cap::kViewStateBytes
    void (*frame)(const app::ViewSource&, void* viewState);
    void (*draw)(gfx::Canvas&, const void* viewState, Rect area);
    const gfx::Backdrop* (*backdrop)(const void* viewState);
};

}   // namespace views

#endif
