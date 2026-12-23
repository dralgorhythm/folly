#ifndef __GFX_NAMES_H
#define __GFX_NAMES_H

#include "app/Fmt.h"
#include "app/Picker.h"
#include "gfx/Canvas.h"
#include "gfx/fonts/Fonts.h"

// The strip under the top knobs of a page that is one place edge to edge (WORLD, the pages beside MIX): its name, or, choosing, all there is to choose.
namespace gfx::names {

constexpr uint32_t kPaper = 0x14100c, kInk = 0xf2ead8;
constexpr int kTopY = 62, kLine = 24, kPadX = 16;

template <int N>
int upperWidth(app::Str<N>& t, const char* s) {
    t.clear();
    t.add(s);
    for (int i = 0; i < t.n; ++i) if (t.s[i] >= 'a' && t.s[i] <= 'z') t.s[i] = (char)(t.s[i] - 'a' + 'A');
    return Canvas::measure(fonts::kDisplay600_16, t.c_str(), 5);
}

// Names in a row, centred, the one that is on lit, and a dot at the one the player came with (`came`, -1: none). `sheet`: on a strip of their own, over a
// bare picture
constexpr int kRing = 11, kRingGap = 6;
template <class NameAt>
int rowWidth(int from, int n, int gap, int came, NameAt nameAt) {
    app::Str<32> t;
    int w = -gap;
    for (int i = from; i < from + n; ++i) w += upperWidth(t, nameAt(i)) + gap + (i == came ? kRing + kRingGap : 0);
    return w;
}
struct Lit { int x = 0, w = 0; };   // where the name that is on stands
template <class NameAt>
Lit draw(Canvas& c, uint32_t accent, int cx, int y, int n, int on, int gap, NameAt nameAt, bool sheet = false, int from = 0, int came = -1) {
    app::Str<32> t;
    const int w = rowWidth(from, n, gap, came, nameAt);
    int x = cx - w / 2;
    Lit lit;
    if (sheet) c.fill(x - kPadX, y - 3, w + 2 * kPadX, kLine + 2, kPaper, 190, 13);
    for (int i = from; i < from + n; ++i) {
        const int ring = i == came ? kRing + kRingGap : 0, tw = upperWidth(t, nameAt(i)) + ring;
        const uint32_t ink = i == on ? kPaper : kInk;
        if (i == on) {
            lit = {x - 7, tw + 14};
            c.fill(lit.x, y - 1, lit.w, kLine - 3, accent, 255, 4);
        }
        if (ring) c.fill(x + 1, y + 5, kRing - 2, kRing - 2, ink, 255, kRing / 2);
        c.text(fonts::kDisplay600_16, x + ring, y, t.c_str(), ink, Align::Left, 5);
        x += tw + gap;
    }
    return lit;
}

// The line a picker chooses on (app/Picker.h): all the names where there is room, else the one that is on with one neighbour each side
template <class NameAt>
Lit pick(Canvas& c, uint32_t accent, const app::Choices& p, NameAt nameAt) {
    constexpr int kGap = 26, kMost = 560;
    int from = 0, n = p.n;
    if (rowWidth(0, n, kGap, p.came, nameAt) > kMost) {
        const int at = p.on < 0 ? 0 : p.on, to = at + 1 < p.n ? at + 1 : at;
        from = at ? at - 1 : 0;
        n = to - from + 1;
    }
    return draw(c, accent, kWidth / 2, kTopY + 3, n, p.on, kGap, nameAt, true, from, p.came);
}

// The knobs are up a level: the key that does it, lit, at the left end of the line
inline void level(Canvas& c, uint32_t accent) {
    const int w = Canvas::measure(fonts::kDisplay600_16, GLYPH_KNOB, 5) + 14;
    c.fill(kPadX, kTopY, w, kLine + 2, accent, 255, 4);
    c.text(fonts::kDisplay600_16, kPadX + w / 2, kTopY + 3, GLYPH_KNOB, kPaper, Align::Center, 0);
}

// What a key does now, at the right end of the line
inline void sign(Canvas& c, uint32_t accent, const char* s) {
    const int w = Canvas::measure(fonts::kDisplay600_16, s, 5);
    c.fill(kWidth - 2 * kPadX - w, kTopY, w + 2 * kPadX - 8, kLine + 2, kPaper, 190, 13);
    c.text(fonts::kDisplay600_16, kWidth - kPadX - 4, kTopY + 3, s, accent, Align::Right, 5);
}

inline void title(Canvas& c, const char* s, uint32_t ink) {
    const int w = Canvas::measure(fonts::kDisplay600_16, s, 5) + 2 * kPadX;
    c.fill(kWidth / 2 - w / 2, kTopY, w, kLine + 2, kPaper, 190, 13);
    c.text(fonts::kDisplay600_16, kWidth / 2, kTopY + 3, s, ink, Align::Center, 5);
}

}  // namespace gfx::names

#endif
