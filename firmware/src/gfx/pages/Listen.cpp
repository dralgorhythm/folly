#include "app/ListenFrom.h"
#include "audio/Listens.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// LISTEN (U05): one column per listen point, centred under its DEPTH capsule and over its FROM capsule. Each column is a bipolar track: DEPTH's reach drawn dim
// from the middle, what the point gets now drawn solid over it (live while the lane plays), the point's name over it, its source and mode under.
void drawListen(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const ListenMode& lm = ui.listen();
    const Sound& s = ui.project().sounds[ui.part()];
    const int kColW = capX(1) - capX(0);   // a column is a knob column: it follows the capsules wherever they sit
    constexpr int kTrackW = 28, kTop = 136, kHalf = 118, kMid = kTop + kHalf;
    bool any = false;
    for (int i = 0; i < cap::kListenPoints; ++i) any = any || lm.point(i).name;
    if (!any) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "this sound has no listen points yet", kDim, Align::Center); return; }
    for (int i = 0; i < cap::kListenPoints; ++i) {
        const engines::ListenPoint& pt = lm.point(i);
        const int cx = capX(i) + kCapW / 2;   // under its DEPTH capsule and over its FROM capsule
        if (i) cv.fill(cx - kColW / 2, kMainTop + 8, 1, kMainH - 16, kLine);
        if (!pt.name) { cv.text(F::kDisplay700_22, cx, 100, "-", kDim, Align::Center); continue; }
        const Listen& l = s.listens[i];
        const bool on = l.source != LSRC_OFF && l.depth != 0;
        cv.text(F::kDisplay700_22, cx, 100, pt.name, on ? acc : kDim, Align::Center, kLs04);
        cv.fill(cx - kTrackW / 2, kTop, kTrackW, 2 * kHalf, kStepOff, 255, 3);
        cv.fill(cx - kTrackW / 2 - 6, kMid, kTrackW + 12, 1, kDim);
        const int reach = jr(l.depth / 1000.0 * kHalf);
        if (reach) cv.fill(cx - kTrackW / 2, reach > 0 ? kMid - reach : kMid, kTrackW, reach > 0 ? reach : -reach, acc, 70, 3);
        const int now = jr(f.listen[i] * kHalf);
        if (now) cv.fill(cx - kTrackW / 2 + 5, now > 0 ? kMid - now : kMid, kTrackW - 10, now > 0 ? now : -now, acc, 255, 2);
        Text from;
        lm.fromName(listenFrom(l), from);
        cv.text(F::kMono600_18, cx, kTop + 2 * kHalf + 12, from.c_str(), l.source != LSRC_OFF ? kInk : kDim, Align::Center, 0, kColW - 16);
        cv.text(F::kMono400_16, cx, kTop + 2 * kHalf + 36, ListenMode::modeName(audio::listenMode(l.mode, pt.modes)), kDim, Align::Center);
    }
}

}  // namespace gfx::page
