#ifndef __VIEWS_VIEW_H
#define __VIEWS_VIEW_H

#include <stdint.h>

#include "core/capacity/Screen.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"
#include "worlds/World.h"

namespace app { class ViewSource; }

// C4, the view contract (research/architecture-contracts.md section 4), DRAFT: U04 drafts it with the WORLD page and it freezes with the second
// world face. A view is one row: what it copies from the interrupt side once a frame, and a pure drawing of that copy. It is for the worlds:
// every other page is a plain draw function in gfx/pages, with its row in app/PanelState.h's FOLLY_MODES.
//
//   * `frame` runs on the main loop before the frame is drawn and copies everything the view reads into the view's state (at most
//     cap::kViewStateBytes). It sees the app only through app/roles/ViewSource.h, never app::Ui: what the audio interrupt moves comes copied
//     under the role's AudioHold.
//   * `draw` is a pure function of that state (rule 1): no Project, Transport or engine reads, so host, WASM and board draw the same frame.
//   * `backdrop` is the static scene the frame is begun over, or null: an unchanged backdrop costs no tiles (Canvas::begin(const Backdrop&)).
//
// Against the contract's draft: the knob controller stays app::Ui's (app/modes, the UI threads'), so there is no `controller` column; a view's
// tile budget is docs/LEDGER.md's "Screens" row, checked by tests/app/test_screen_budget.cpp, so there is no `tileBudget` column (one home a fact).
namespace views {

using Rect = worlds::WorldRect;   // C2's rect, aliased (C2 freeze)

struct ViewDesc {
    const char* name;
    uint16_t    stateBytes;   // <= cap::kViewStateBytes
    void (*frame)(const app::ViewSource&, void* viewState);
    void (*draw)(gfx::Canvas&, const void* viewState, Rect area);
    const gfx::Backdrop* (*backdrop)(const void* viewState);
};

}  // namespace views

#endif
