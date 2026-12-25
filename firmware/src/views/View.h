#ifndef __VIEWS_VIEW_H
#define __VIEWS_VIEW_H

#include <stdint.h>

#include "core/capacity/Screen.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "worlds/World.h"

namespace app { class ViewSource; }

// C4, the view contract: the host's own, and no place to add to. A World draws through worlds::WorldDesc::face (C2); the one view there is,
// views::kWorld (the WORLD page, views/WorldView.cpp), calls it, and nobody outside the host writes a view.
// A view is one row: what it copies from the interrupt side once a frame, and a pure drawing of that copy. It is for the worlds:
// every other page is a plain draw function in gfx/pages, with its row in app/PanelState.h's FOLLY_MODES.
//
//   * `frame` runs on the main loop before the frame is drawn and copies everything the view reads into the view's state (at most
//     cap::kViewStateBytes). It sees the app only through app/roles/ViewSource.h, never app::Ui: what the audio interrupt moves comes copied
//     under the role's AudioHold.
//   * `draw` is a pure function of that state: no Project, Transport or engine reads, so host, WASM and board draw the same frame.
//   * `backdrop` is the static scene the frame is begun over, or null: an unchanged backdrop costs no tiles (Canvas::begin(const Backdrop&)).
//
// What a row leaves out, and why: the knob controller is app::Ui's (app/modes), so there is no `controller` column; a view's
// tile budget is docs/LEDGER.md's "Screens" row, checked by tests/app/test_screen_budget.cpp, so there is no `tileBudget` column (one home a fact).
namespace views {

using Rect = worlds::WorldRect;   // C2's rect, aliased

struct ViewDesc {
    const char* name;
    uint16_t    stateBytes;   // <= cap::kViewStateBytes
    void (*frame)(const app::ViewSource&, void* viewState);
    void (*draw)(gfx::Canvas&, const void* viewState, Rect area);
    const gfx::Backdrop* (*backdrop)(const void* viewState);
};

}  // namespace views

#endif
