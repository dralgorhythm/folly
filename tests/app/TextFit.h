#pragma once
// Does every text on a frame have room? Follows each text's ink through the recorded display list, in drawing order. It
// must not know any page.
//   hits     its ink touches another text's
//   close    nearer than kGapX beside or kGapY above or below another's
//   covered  something drawn later hides part of it (a toast may cover anything; hidden whole it is not on the screen)
//   struck   a line drawn later goes through it
//   outside  a clip or the glass's edge cuts it
//   beside   nearer than kPad to a box it is not in
//   tight    nearer than kPad to the edge of its own box
//   cut      it ends in an ellipsis
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "gfx/Canvas.h"

namespace gfx {

struct TextFit {
    static constexpr int kGapX = 3, kGapY = 2, kPad = 3;
    struct Box {
        int x0, y0, x1, y1, r = 0, nth = 0;
        int w() const { return x1 - x0; }
        int h() const { return y1 - y0; }
    };
    struct Found {
        std::string what, text, other;
        Box at;
        int by;
    };

    static std::vector<Found> look(const Canvas& cv) {
        TextFit f(cv);
        f.walk();
        return f.found;
    }

    static std::string words(const Canvas& cv) {
        std::string w;
        for (size_t pos = 0; pos < cv.len_;) {
            const Canvas::Cmd& c = *reinterpret_cast<const Canvas::Cmd*>(cv.arena_ + pos);
            pos += c.size;
            if (c.op == Canvas::Op::Text) w.append(reinterpret_cast<const char*>(Canvas::payloadOf(c))).push_back('\n');
        }
        return w;
    }

    struct Mark {
        std::string text;
        Box at;
        int alpha;
        uint16_t c;
    };   // a text, or (with none) a fill or an outline
    // what starts between two lines of the glass, in drawing order
    static std::vector<Mark> marks(const Canvas& cv, int top, int bottom) {
        std::vector<Mark> m;
        for (size_t pos = 0; pos < cv.len_;) {
            const Canvas::Cmd& c = *reinterpret_cast<const Canvas::Cmd*>(cv.arena_ + pos);
            pos += c.size;
            const bool text = c.op == Canvas::Op::Text;
            if (c.op == Canvas::Op::Fill || c.op == Canvas::Op::Fills)
                for (int i = 0; i < Canvas::fillsIn(c); ++i) {
                    const Canvas::Fill f = Canvas::fillAt(c, i);
                    if (f.y >= top && f.y < bottom) m.push_back({"", {f.x, f.y, f.x + f.w, f.y + f.h}, f.alpha, f.c});
                }
            if ((!text && c.op != Canvas::Op::Stroke) || c.y < top || c.y >= bottom) continue;
            m.push_back({text ? reinterpret_cast<const char*>(Canvas::payloadOf(c)) : "",
                         {c.x, c.y, c.x + c.w, c.y + c.h},
                         c.alpha,
                         c.c});
        }
        return m;
    }

    // texts that start above their clip: the page wrote a line the glass never shows
    static int above(const Canvas& cv) {
        int n = 0, top = 0;
        for (size_t pos = 0; pos < cv.len_;) {
            const Canvas::Cmd& c = *reinterpret_cast<const Canvas::Cmd*>(cv.arena_ + pos);
            pos += c.size;
            if (c.op == Canvas::Op::Clip) top = c.y;
            else if (c.op == Canvas::Op::Text) n += c.y < top;
        }
        return n;
    }

    using Op = Canvas::Op;
    using Cmd = Canvas::Cmd;

   private:
    struct Run {
        std::string s;
        Box ink;
        int drawn = 0, kept = 0, hidden = 0, struck = 0;
        bool over = false, toast = false;
        int home = 0;
        const Cmd* c = nullptr;
        Box clip;
        std::string by;
    };
    explicit TextFit(const Canvas& c) : cv(c), owner((size_t)kWidth * kHeight, -1) {}

    const Canvas& cv;
    std::vector<int16_t> owner;   // whose ink shows at each pixel, -1 none
    std::vector<Run> runs;
    std::vector<Found> found;
    std::vector<Box> boxes;

    static Box meet(Box a, Box b) {
        return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1), 0};
    }
    static std::string say(Box b) {
        return std::to_string(b.x0) + "," + std::to_string(b.y0) + " " + std::to_string(b.w()) + "x" +
            std::to_string(b.h());
    }

    static bool holds(const Box& b, int x, int y) {
        const int in = std::min({x - b.x0, b.x1 - 1 - x, y - b.y0, b.y1 - 1 - y});
        if (in < kPad) return false;
        const int cx = std::clamp(x, b.x0 + b.r, std::max(b.x0 + b.r, b.x1 - 1 - b.r)),
                  cy = std::clamp(y, b.y0 + b.r, std::max(b.y0 + b.r, b.y1 - 1 - b.r));
        const int dx = x - cx, dy = y - cy, far = b.r - kPad + 1;
        return b.r <= kPad || dx * dx + dy * dy <= far * far;
    }
    template <class F>
    static void ink(const Cmd& c, F&& f) {
        const Font& font = *c.font;
        const char* s = reinterpret_cast<const char*>(Canvas::payloadOf(c));
        int pen16 = c.x * 16;
        while (*s) {
            const Glyph* g = font.find(utf8Next(s));
            const int v = pen16 + 8, gx = (v >= 0 ? v / 16 : -((-v + 15) / 16)) + g->dx, gy = c.y + g->top;
            pen16 += g->adv16 + c.a1;
            const uint8_t* bits = fontBits + g->off;
            for (int i = 0; i < g->w * g->h; ++i)
                if (((bits[i >> 1] >> ((i & 1) * 4)) & 15) >= 6) f(gx + i % g->w, gy + i / g->w);
        }
    }

    void rub(Box b, bool line, bool over, const char* by) {
        b = meet(b, {0, 0, kWidth, kHeight});
        for (int y = b.y0; y < b.y1; ++y)
            for (int x = b.x0; x < b.x1; ++x) {
                int16_t& o = owner[(size_t)y * kWidth + x];
                if (o < 0) continue;
                Run& r = runs[(size_t)o];
                --r.kept;
                if (!over) {
                    ++(line ? r.struck : r.hidden);
                    r.by = std::string(by) + " " + say(b);
                } else r.over = true;
                o = -1;
            }
    }

    // What a clip leaves of a box; an edge it cuts loses its round corners
    static Box shown(Box b, Box clip) {
        if (b.y0 < clip.y0) b.y0 = clip.y0, b.r = 0;
        if (b.y1 > clip.y1) b.y1 = clip.y1, b.r = 0;
        if (clip.x0 > 0 && b.x0 < clip.x0) b.x0 = clip.x0, b.r = 0;
        if (clip.x1 < kWidth && b.x1 > clip.x1) b.x1 = clip.x1, b.r = 0;
        return b;
    }
    // not a hairline, nor a band right across the glass
    void box(Box b) {
        if (b.w() >= 12 && b.h() >= 12 && b.w() < kWidth) {
            b.nth = ++nth;
            boxes.push_back(b);
        }
    }
    int nth = 0;
    void empty(const Box& in) {   // a box mostly under something opaque holds nothing now
        boxes.erase(std::remove_if(boxes.begin(), boxes.end(),
                                   [&](const Box& o) {
                                       const Box m = meet(o, in), seen = meet(o, {0, 0, kWidth, kHeight});
                                       return m.w() > 0 && m.h() > 0 && m.w() * m.h() * 4 > seen.w() * seen.h();
                                   }),
                    boxes.end());
    }

    void walk() {
        Box clip{0, 0, kWidth, kHeight};
        for (size_t pos = 0; pos < cv.len_;) {
            const Cmd& c = *reinterpret_cast<const Cmd*>(cv.arena_ + pos);
            const bool over = cv.under_ && pos >= cv.under_, edge = (int32_t)pos == cv.edge_;
            pos += c.size;
            if (edge) continue;
            const Box b{c.x, c.y, c.x + c.w, c.y + c.h, c.op == Op::Stroke ? c.radius : 0}, in = meet(b, clip);
            constexpr int kHides = 110;   // of 255: less is a tint
            constexpr int kLight = 30;   // a band of light is at most this deep
            const int16_t* p = reinterpret_cast<const int16_t*>(Canvas::payloadOf(c));
            switch (c.op) {
                case Op::Clip: clip = b; break;
                case Op::Fill:
                case Op::Fills:
                    for (int i = 0; i < Canvas::fillsIn(c); ++i) {
                        const Canvas::Fill f = Canvas::fillAt(c, i);
                        // a passing light (gfx/Moments.h)
                        if (f.alpha < 255 && ((f.w == kWidth && f.h <= kLight) || (f.h == kHeight && f.w <= kLight)))
                            continue;
                        if (f.alpha < kHides) continue;
                        const Box one{f.x, f.y, f.x + f.w, f.y + f.h, f.radius}, seen = meet(one, clip);
                        rub(seen, f.w <= 4 || f.h <= 4, over, "fill");
                        empty(seen);
                        if (!over) box(shown(one, clip));
                    }
                    break;
                case Op::Picture:
                    rub(in, false, over, "picture");
                    empty(in);
                    break;
                case Op::Stroke:
                    if (c.alpha >= kHides && !over) {
                        const int t = c.a1;
                        for (const Box& e : {Box{b.x0, b.y0, b.x1, b.y0 + t}, Box{b.x0, b.y1 - t, b.x1, b.y1},
                                             Box{b.x0, b.y0, b.x0 + t, b.y1}, Box{b.x1 - t, b.y0, b.x1, b.y1}})
                            rub(meet(e, clip), true, over, "outline");
                    }
                    if (!over) box(shown(b, clip));
                    break;
                case Op::Curve:
                    for (int i = 0; i < c.w; ++i) {
                        const int a = i ? p[i - 1] : p[i], lo = std::min(a, (int)p[i]) - c.a1 / 2,
                                  hi = std::max(a, (int)p[i]) + (c.a1 + 1) / 2;
                        rub(meet({c.x + i, lo, c.x + i + 1, hi}, clip), true, over, "curve");
                    }
                    break;
                case Op::Columns:
                    // a1: how wide each is
                    for (int i = 0; i * c.a1 < c.w; ++i)
                        rub(meet({c.x + i * c.a1, p[3 * i], c.x + (i + 1) * c.a1, p[3 * i + 1]}, clip), true, over,
                            "wave");
                    break;
                case Op::Text: text(c, clip, over); break;
                default: break;
            }
        }
        judge();
    }

    void text(const Cmd& c, Box clip, bool over) {
        Run r;
        r.s = reinterpret_cast<const char*>(Canvas::payloadOf(c));
        r.c = &c;
        r.clip = clip;
        r.toast = over;
        r.ink = {kWidth * 4, kHeight * 4, -kWidth * 4, -kHeight * 4};
        const int me = (int)runs.size();
        int lost = 0;
        std::vector<std::pair<int, int>> on;
        ink(c, [&](int x, int y) {
            r.ink = {std::min(r.ink.x0, x), std::min(r.ink.y0, y), std::max(r.ink.x1, x + 1),
                     std::max(r.ink.y1, y + 1)};
            ++r.drawn;
            if (x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) ++lost;
            else on.push_back({x, y});
        });
        if (!r.drawn) return;
        r.kept = (int)on.size();
        runs.push_back(r);
        if (on.empty()) return;
        if (lost) add("outside", runs.back(), say(clip), lost);
        int nearest = 99, whose = -1;
        for (const auto& [x, y] : on)
            for (int dy = -kGapY; dy <= kGapY; ++dy)
                for (int dx = -kGapX; dx <= kGapX; ++dx) {
                    const int px = x + dx, py = y + dy;
                    if (px < 0 || py < 0 || px >= kWidth || py >= kHeight) continue;
                    const int o = owner[(size_t)py * kWidth + px];
                    if (o < 0 || o == me || (over && !runs[(size_t)o].over)) continue;
                    if (dx && dy && abs(dx) + abs(dy) > 3) continue;
                    const int d = std::max(abs(dx), abs(dy));
                    if (d < nearest) {
                        nearest = d;
                        whose = o;
                    }
                }
        if (whose >= 0) pairs.push_back({me, whose, nearest});
        for (const auto& [x, y] : on) {
            int16_t& o = owner[(size_t)y * kWidth + x];
            if (o >= 0) --runs[(size_t)o].kept;
            o = (int16_t)me;
        }
        if (over) return;   // a toast's words have their own room round them
        const int mx = (r.ink.x0 + r.ink.x1) / 2, my = (r.ink.y0 + r.ink.y1) / 2;
        const Box* home = nullptr;
        for (const Box& b : boxes)
            if (mx >= b.x0 && mx < b.x1 && my >= b.y0 && my < b.y1 && (!home || b.w() * b.h() <= home->w() * home->h()))
                home = &b;
        if (home) {
            int out = 0;   // ink that is not kPad inside it, its round corners too
            for (const auto& [x, y] : on) out += !holds(*home, x, y);
            if (out) tights.push_back({me, *home, out});
            else runs.back().home = home->nth;
        }
    }
    struct Pair {
        int a, b, gap;
    };
    struct Tight {
        int a;
        Box in;
        int px;
    };
    std::vector<Pair> pairs;
    std::vector<Tight> tights;

    void add(const char* what, const Run& r, const std::string& other, int by) {
        found.push_back({what, r.s, other, r.ink, by});
    }
    void judge() {
        const auto shown = [](const Run& r) { return r.kept * 20 > r.drawn; };
        for (const Pair& p : pairs) {
            const Run &a = runs[(size_t)p.a], &b = runs[(size_t)p.b];
            if (shown(a) && shown(b)) add(p.gap ? "close" : "hits", a, "\"" + b.s + "\"", p.gap);
        }
        for (const Run& r : runs)
            if (shown(r) && !r.toast)
                for (const Box& b : boxes) {
                    if (b.nth <= r.home) continue;   // under the text's own box
                    const int gx = std::max(b.x0 - r.ink.x1, r.ink.x0 - b.x1),
                              gy = std::max(b.y0 - r.ink.y1, r.ink.y0 - b.y1), gap = std::max(gx, gy);
                    if (gap >= 0 && gap < kPad) {
                        add("beside", r, say(b), gap);
                        break;
                    }
                }
        for (const Tight& t : tights)
            if (shown(runs[(size_t)t.a])) add("tight", runs[(size_t)t.a], say(t.in), t.px);
        for (const Run& r : runs) {
            if (!shown(r)) continue;
            if (r.hidden) add("covered", r, r.by, r.hidden * 100 / r.drawn);
            if (r.struck) add("struck", r, r.by, r.struck * 100 / r.drawn);
            if (r.s.find("\xE2\x80\xA6") != std::string::npos) add("cut", r, "", 0);
        }
    }
};

}   // namespace gfx
