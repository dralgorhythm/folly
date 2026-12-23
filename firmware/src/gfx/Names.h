#ifndef __GFX_NAMES_H
#define __GFX_NAMES_H

#include "app/Fmt.h"
#include "gfx/Canvas.h"
#include "gfx/fonts/Fonts.h"

// The strip under the top knobs of a page that is one place edge to edge (WORLD, the pages beside MIX): its name, or, choosing, all there is to choose.
namespace gfx::names {

constexpr uint32_t kPaper = 0x14100c, kInk = 0xf2ead8;
constexpr int kTopY = 62, kLine = 24, kPadX = 16;

inline int upperWidth(app::Str<48>& t, const char* s) {
    t.clear();
    t.add(s);
    for (int i = 0; i < t.n; ++i) if (t.s[i] >= 'a' && t.s[i] <= 'z') t.s[i] = (char)(t.s[i] - 'a' + 'A');
    return Canvas::measure(fonts::kDisplay600_16, t.c_str(), 5);
}

// Names in a row, centred, the one that is on lit. `sheet`: on a strip of their own, over a bare picture
template <class NameAt>
void draw(Canvas& c, uint32_t accent, int cx, int y, int n, int on, int gap, NameAt nameAt, bool sheet = false) {
    app::Str<48> t;
    int w = -gap;
    for (int i = 0; i < n; ++i) w += upperWidth(t, nameAt(i)) + gap;
    int x = cx - w / 2;
    if (sheet) c.fill(x - kPadX, y - 3, w + 2 * kPadX, kLine + 2, kPaper, 190, 13);
    for (int i = 0; i < n; ++i) {
        const int tw = upperWidth(t, nameAt(i));
        if (i == on) c.fill(x - 7, y - 1, tw + 14, kLine - 3, accent, 255, 4);
        c.text(fonts::kDisplay600_16, x, y, t.c_str(), i == on ? kPaper : kInk, Align::Left, 5);
        x += tw + gap;
    }
}

inline void title(Canvas& c, const char* s, uint32_t ink) {
    const int w = Canvas::measure(fonts::kDisplay600_16, s, 5) + 2 * kPadX;
    c.fill(kWidth / 2 - w / 2, kTopY, w, kLine + 2, kPaper, 190, 13);
    c.text(fonts::kDisplay600_16, kWidth / 2, kTopY + 3, s, ink, Align::Center, 5);
}

}  // namespace gfx::names

#endif
