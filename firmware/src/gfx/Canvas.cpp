#include "gfx/Canvas.h"

#include <math.h>
#include <string.h>

#include "gfx/FontBits.h"
#include "gfx/SheetRoom.h"

namespace gfx {

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int clampAlpha(int a) { return a < 0 ? 0 : a > 255 ? 255 : a; }
static inline int floorDiv16(int v) { return v >= 0 ? v / 16 : -((-v + 15) / 16); }

// A colour at alpha a (32 steps), ready to be laid over pixels in the RGB565 domain. The channels stand apart in one word (kApart), so one multiply does
// all three, and no channel's sum can reach the next one's bits.
constexpr uint32_t kApart = 0x07E0F81Fu;
struct Tint {
    uint32_t over, keep;   // the colour's share, and how many of the 32 parts of what lies under it stay
    Tint() = default;
    Tint(uint16_t c, int a) {
        const uint32_t a5 = a <= 0 ? 0 : a >= 255 ? 32 : (uint32_t)(a + 4) >> 3;
        over = ((c | (uint32_t)c << 16) & kApart) * a5;
        keep = 32 - a5;
    }
    [[gnu::always_inline]] uint32_t on(uint32_t apart) const { return (apart * keep + over) >> 5 & kApart; }
    [[gnu::always_inline]] void one(uint16_t& px) const {
        const uint32_t r = on((px | (uint32_t)px << 16) & kApart);
        px = (uint16_t)(r | r >> 16);
    }
};
[[gnu::always_inline]] static inline void blend(uint16_t& px, uint16_t c, int a) { if (a > 0) Tint(c, a).one(px); }

// one pixel at each end of a row, where the clip lets it through
static inline void ends(uint16_t* row, int x0, int x1, int left, int right, uint16_t c, int a) {
    if (left >= x0 && left < x1) blend(row[left], c, a);
    if (right > left && right >= x0 && right < x1) blend(row[right], c, a);
}

// n pixels from p in one colour
static void lay(uint16_t* p, int n, uint16_t c) {
    if (n > 0 && ((uintptr_t)p & 2)) { *p++ = c; --n; }
    const uint32_t two = c | (uint32_t)c << 16;
    for (; n >= 8; n -= 8, p += 8) { memcpy(p, &two, 4); memcpy(p + 2, &two, 4); memcpy(p + 4, &two, 4); memcpy(p + 6, &two, 4); }   // count-ok: the loop unrolled
    while (n-- > 0) *p++ = c;
}

// A tint over n pixels from p, two at a time: one word holds the left pixel's red and blue and the right one's green, the other the rest.
static void wash(uint16_t* p, int n, const Tint t) {
    if (n <= 0) return;
    if (!t.keep) { lay(p, n, (uint16_t)(t.over >> 5 | t.over >> 21)); return; }
    if ((uintptr_t)p & 2) { t.one(*p++); --n; }
    const auto pair = [&t](uint16_t* at) __attribute__((always_inline)) {
        uint32_t two;
        memcpy(&two, at, 4);
        const uint32_t l = t.on(two & kApart), r = t.on((two >> 16 | two << 16) & kApart);
        two = l | r >> 16 | r << 16;
        memcpy(at, &two, 4);
    };
    for (; n >= 4; n -= 4, p += 4) { pair(p); pair(p + 2); }   // count-ok: the loop unrolled
    if (n >= 2) { pair(p); p += 2; }
    if (n & 1) t.one(*p);
}

// -most..most: a wave of 32 steps, near enough a sine (two parabolas)
static inline int swung(int step, int most) {
    const int t = (step & 15) - 8, up = 64 - t * t;
    return (step & 16 ? -up : up) * most / 64;
}

constexpr int kCovered = 256;
// coverage 0..kCovered of pixel (px, py) inside the rounded rectangle [0,w) x [0,h) with corner radius r (r <= 0: square)
static inline int roundCover(int px, int py, int w, int h, int r) {
    if (px < 0 || py < 0 || px >= w || py >= h) return 0;
    if (r <= 0) return 256;
    // in half pixels: the pixel centre against the corner circle's centre
    const int fx = 2 * px + 1, fy = 2 * py + 1, rr = 2 * r;
    const int cx = fx < rr ? rr : (fx > 2 * w - rr ? 2 * w - rr : fx), cy = fy < rr ? rr : (fy > 2 * h - rr ? 2 * h - rr : fy);
    const int dx = fx - cx, dy = fy - cy, d2 = dx * dx + dy * dy;
    const int in = (rr - 1) * (rr - 1), out = (rr + 1) * (rr + 1);
    if (d2 <= in) return 256;
    if (d2 >= out) return 0;
    return 256 - (d2 - in) * 256 / (out - in);   // linear over the pixel straddling the edge
}

// The first column of row `ry` a round corner reaches, or up to two before it: a big ring's rows start there, not at the edge of its box.
static int cornerFrom(int ry, int h, int r) {
    const int fy = 2 * ry + 1, rr = 2 * r, dy = fy < rr ? rr - fy : fy > 2 * h - rr ? fy - 2 * h + rr : 0;
    return imax(0, (rr - (int)sqrtf((float)((rr + 1) * (rr + 1) - dy * dy))) / 2 - 1);
}

Canvas::Canvas(uint8_t* arena, size_t size) {
    unpackFonts();
    SheetRoom::takeAll();
    const uintptr_t a = (uintptr_t)arena, aligned = (a + 7) & ~(uintptr_t)7;
    arena_ = reinterpret_cast<uint8_t*>(aligned);
    cap_ = size > aligned - a ? size - (aligned - a) : 0;
}

void Canvas::begin(uint32_t background) {
    len_ = under_ = 0;
    overflow_ = false;
    cuts_ = 0;
    bg_ = rgb565(background);
    bd_ = nullptr;
    art_ = kPageArt;
    fills_ = 0;
    clipDepth_ = 0;
    open(0, kWidth);
    edge_ = -1;
    held_ = 0;
    clips_[0][0] = 0; clips_[0][1] = 0; clips_[0][2] = kWidth; clips_[0][3] = kHeight;
}

void Canvas::begin(const Backdrop& backdrop) {
    begin(0);
    bd_ = &backdrop;
}

void* Canvas::alloc(size_t n) {
    n = (n + 7) & ~(size_t)7;
    // latched: after one failure nothing more is recorded, so a frame never shows things drawn over a piece that is missing
    if (overflow_ || len_ + n > cap_) { overflow_ = true; return nullptr; }
    void* p = arena_ + len_;
    len_ += n;
    return p;
}

Canvas::Cmd* Canvas::push(Op op) {
    Cmd* c = static_cast<Cmd*>(alloc(sizeof(Cmd)));
    if (!c) return nullptr;
    memset(c, 0, sizeof(Cmd));
    c->op = op;
    c->size = (uint32_t)((sizeof(Cmd) + 7) & ~(size_t)7);
    return c;
}

void* Canvas::payload(Cmd* c, size_t n) {
    void* p = alloc(n);
    if (!p) { c->op = Op::Nop; return nullptr; }
    const size_t padded = (n + 7) & ~(size_t)7;
    memset(p, 0, padded);   // the padding too: it would keep an earlier frame's bytes, and signatures() hashes them
    c->size += (uint32_t)padded;
    return p;
}

static int clampRadius(int r, int w, int h) {
    r = imin(r, imin(w, h) / 2);   // CSS: a radius never exceeds half the box
    return imax(0, imin(r, 255));
}

int Canvas::less(int v) const {
    v *= art_;
    return v >= 0 ? v / kPageArt : -((-v + kPageArt - 1) / kPageArt);
}

void Canvas::toSmall(int& x, int& y, int& w, int& h) const {
    x = tx_ + less(x);
    y = ty_ + less(y);
    w = imax(1, less(w + 1));
    h = imax(1, less(h + 1));
}

bool Canvas::clipped(int x, int y, int w, int h) const {
    const int16_t* k = clips_[clipDepth_];
    return x >= k[0] + k[2] || y >= k[1] + k[3] || x + w <= k[0] || y + h <= k[1];
}

// Add a fill to the one, or the run of them, the list ends with. False: there is none, or it is too large or too far off for a run's bytes.
inline bool Canvas::join(const Fill& f) {
    constexpr int kMost = 255, kBack = 128;   // (a run reaches as far to the left as to the right of its first: a late lane's hits are drawn from the right)
    if (fills_ >= len_) return false;
    Cmd* const c = reinterpret_cast<Cmd*>(arena_ + fills_);
    if (fills_ + c->size != len_) return false;
    if (c->op == Op::Fill) {   // alone: it opens a run
        const int x = f.x - c->x + kBack, y = f.y - c->y + kBack;
        if ((x | y | f.w | f.h | c->w | c->h) & ~kMost) return false;
        Small* const s = static_cast<Small*>(alloc(sizeof(Small)));
        if (!s) return true;
        *s = Small{kBack, kBack, (uint8_t)c->w, (uint8_t)c->h, c->alpha, c->radius, c->c};
        c->op = Op::Fills;
        c->a1 = (int16_t)(c->x - kBack); c->a2 = (int16_t)(c->y - kBack);
        c->size += (uint32_t)sizeof(Small);
    } else if (c->op != Op::Fills) return false;
    const int x = f.x - c->a1, y = f.y - c->a2;
    if ((x | y | f.w | f.h) & ~kMost) return false;
    if (overflow_ || len_ + sizeof(Small) > cap_) { overflow_ = true; return true; }
    *reinterpret_cast<Small*>(arena_ + len_) = Small{(uint8_t)x, (uint8_t)y, (uint8_t)f.w, (uint8_t)f.h, (uint8_t)f.alpha, (uint8_t)f.radius, f.c};
    len_ += sizeof(Small);
    c->size += (uint32_t)sizeof(Small);
    const int dx = f.x - c->x, dy = f.y - c->y;   // the box takes it in
    if (dx < 0) { c->x = (int16_t)f.x; c->w = (int16_t)(c->w - dx); }
    if (dy < 0) { c->y = (int16_t)f.y; c->h = (int16_t)(c->h - dy); }
    if (const int w = f.x + f.w - c->x; w > c->w) c->w = (int16_t)w;
    if (const int h = f.y + f.h - c->y; h > c->h) c->h = (int16_t)h;
    return true;
}

void Canvas::fill(int x, int y, int w, int h, uint32_t col, int alpha, int radius) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    if (small()) {
        toSmall(x, y, w, h);
        radius = less(radius);
        if (clipped(x, y, w, h)) return;
        if (!radius) {   // no more of it than is seen: a run holds it
            const int16_t* k = clips_[clipDepth_];
            const int x0 = imax(x, k[0]), y0 = imax(y, k[1]);
            w = imin(x + w, k[0] + k[2]) - x0; h = imin(y + h, k[1] + k[3]) - y0;
            x = x0; y = y0;
        }
    }
    const Fill f{x, y, w, h, clampAlpha(alpha), clampRadius(radius, w, h), rgb565(col)};
    if (join(f)) return;
    const size_t at = len_;
    Cmd* c = push(Op::Fill);
    if (!c) return;
    fills_ = at;
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
    c->c = f.c;
    c->alpha = (uint8_t)f.alpha;
    c->radius = (uint8_t)f.radius;
}

static int edgeAt(int x0, int x1, int wide) { return x0 ? x0 : x1 < kWidth ? x1 - wide : -wide; }   // (all of it is open: beside the glass)

void Canvas::edge(int wide, uint32_t c) {
    if (!openFrom_ && openTo_ == kWidth) return;
    const size_t at = len_;
    fill(edgeAt(openFrom_, openTo_, wide), 0, wide, kHeight, c);
    if (len_ > at) edge_ = (int32_t)at;
}

void Canvas::openHeld(int x0, int x1) {
    open(x0, x1);
    if (edge_ < 0) return;
    Cmd* const c = reinterpret_cast<Cmd*>(arena_ + edge_);
    c->x = (int16_t)edgeAt(x0, x1, c->w);
}

void Canvas::stroke(int x, int y, int w, int h, int width, uint32_t col, bool dashed, int alpha, int radius) {
    if (w <= 0 || h <= 0 || width <= 0 || alpha <= 0) return;
    if (small()) { toSmall(x, y, w, h); width = imax(1, less(width)); radius = less(radius); if (clipped(x, y, w, h)) return; }
    Cmd* c = push(Op::Stroke);
    if (!c) return;
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
    c->c = rgb565(col);
    c->alpha = (uint8_t)clampAlpha(alpha);
    c->flag = dashed;
    c->a1 = (int16_t)imin(width, imin(w, h));
    c->radius = (uint8_t)clampRadius(radius, w, h);
}

int Canvas::measure(const Font& f, const char* s, int spacing16) {
    int w16 = 0;
    while (*s) {
        const Glyph* g = f.find(utf8Next(s));
        if (g) w16 += g->adv16 + spacing16;
    }
    return (w16 + 15) / 16;
}

int Canvas::text(const Font& f, int x, int y, const char* s, uint32_t col, Align a, int spacing16, int clipW, int alpha) {
    if (!s || !*s || alpha <= 0 || small()) return 0;
    size_t n = strlen(s);
    if (n > 1024) n = 1024;   // a screen line is far shorter; keeps a command's size bounded
    int w = measure(f, s, spacing16);
    Cmd* c = push(Op::Text);
    if (!c) return w;
    char* copy = static_cast<char*>(payload(c, n + 4));
    if (!copy) return w;
    memcpy(copy, s, n);
    copy[n] = 0;
    if (clipW > 0 && w > clipW) {
        ++cuts_;
        // cut on a character boundary so the text plus an ellipsis fits
        static const char kEll[] = "\xE2\x80\xA6";
        const int ell = measure(f, kEll, spacing16);
        int w16 = 0;
        const char* p = copy;
        const char* cut = copy;
        while (*p) {
            const char* q = p;
            const Glyph* g = f.find(utf8Next(q));
            const int adv = g ? g->adv16 + spacing16 : 0;
            if ((w16 + adv + 15) / 16 + ell > clipW) break;
            w16 += adv;
            p = q;
            cut = p;
        }
        n = (size_t)(cut - copy);
        memcpy(copy + n, kEll, 4);
        w = (w16 + 15) / 16 + ell;
    }
    c->x = (int16_t)(a == Align::Center ? x - w / 2 : a == Align::Right ? x - w : x);
    c->y = (int16_t)y;
    c->w = (int16_t)w;
    c->h = (int16_t)f.lineHeight();
    c->c = rgb565(col);
    c->alpha = (uint8_t)clampAlpha(alpha);
    c->a1 = (int16_t)spacing16;
    c->font = &f;
    return w;
}

// A curve's columns are looked at a block at a time. How far each block goes is worked out once, when the curve is listed, in steps of 4 rows (a byte holds the screen).
static constexpr int kLook = 32, kReachStep = 4;
static constexpr int strokeHalf(int thickness, bool fine) { return fine ? thickness / 2 : (thickness - 1) / 2; }

void Canvas::trace(bool fine, int x0, const int16_t* ys, int n, int thickness, uint32_t col, int fillTo, uint32_t fillColor, int fillAlpha) {
    if (n <= 0) return;
    if (n > kWidth + 1) n = kWidth + 1;
    const int from = n;   // the columns given
    if (small()) {
        n = imax(1, less(n));
        x0 = tx_ + less(x0);
        thickness = imax(1, less(thickness));
        if (fillTo >= 0) fillTo = ty_ + less(fillTo);
        if (clipped(x0, 0, n, kHeight)) return;
    }
    Cmd* c = push(Op::Curve);
    if (!c) return;
    const int blocks = (n + kLook - 1) / kLook;
    int16_t* copy = static_cast<int16_t*>(payload(c, sizeof(int16_t) * (size_t)n + 2 * (size_t)blocks));   // count-ok: and how far each block goes, a byte up and a byte down
    if (!copy) return;
    for (int i = 0; i < n; ++i) copy[i] = small() ? (int16_t)((fine ? ty_ * kFine : ty_) + less(ys[imin(from - 1, (i * kPageArt + 1) / art_)])) : fine ? (int16_t)((ys[i] + 2) & ~3) : ys[i];   // a quarter px: the eye has no use for less, and what as good as stands is not sent again
    int top = copy[0], bot = copy[0];
    for (int i = 1; i < n; ++i) { top = imin(top, copy[i]); bot = imax(bot, copy[i]); }
    if (fine) top = floorDiv16(top), bot = floorDiv16(bot) + 1;
    uint8_t* reach = reinterpret_cast<uint8_t*>(copy + n);
    for (int b = 0, half = strokeHalf(thickness, fine) + 1; b < blocks; ++b, reach += 2) {
        int lo = kHeight * kFine, hi = 0;
        for (int i = imax(0, b * kLook - half), end = imin(n, (b + 1) * kLook + half); i < end; ++i) { lo = imin(lo, copy[i]); hi = imax(hi, copy[i]); }
        if (fine) lo = lo >> 4, hi = (hi + kFine - 1) >> 4;
        reach[0] = (uint8_t)(imax(0, lo) / kReachStep);
        reach[1] = (uint8_t)imin(255, (hi + kReachStep - 1) / kReachStep);
    }
    c->flag = fine;
    c->x = (int16_t)x0;
    c->y = (int16_t)(top - thickness);
    c->w = (int16_t)n;
    c->h = (int16_t)((fillTo >= 0 ? imax(bot, fillTo) : bot) + thickness - c->y + 1);
    c->c = rgb565(col);
    c->c2 = rgb565(fillColor);
    c->alpha = 255;
    c->radius = (uint8_t)clampAlpha(fillAlpha);
    c->a1 = (int16_t)imax(1, thickness);
    c->a2 = (int16_t)fillTo;
}

void Canvas::columns(int x0, const int16_t* lo, const int16_t* hi, const uint8_t* pick, int n, uint32_t a, uint32_t b, int wide, int alpha) {
    if (n <= 0 || alpha <= 0) return;
    if (n > kWidth) n = kWidth;
    // (in a small scene a column an art pixel wide stays one; of the page's own px, every third or two of every three are kept)
    const int from = n, across = small() && wide == kPageArt ? art_ : wide;
    const bool thin = small() && wide != kPageArt;
    if (thin) n = imax(1, less(n));
    const auto at = [&](int i) { return thin ? imin(from - 1, (i * kPageArt + 1) / art_) : i; };
    const auto row = [&](int16_t v) { return small() ? ty_ + less(v) : v; };
    if (small()) x0 = tx_ + less(x0);
    int top = row(lo[at(0)]), bot = row(hi[at(0)]);
    for (int i = 1; i < n; ++i) { top = imin(top, row(lo[at(i)])); bot = imax(bot, row(hi[at(i)])); }
    Cmd* c = push(Op::Columns);
    if (!c) return;
    int16_t* p = static_cast<int16_t*>(payload(c, sizeof(int16_t) * 3 * (size_t)n));
    if (!p) return;
    for (int i = 0; i < n; ++i) { p[3 * i] = (int16_t)row(lo[at(i)]); p[3 * i + 1] = (int16_t)row(hi[at(i)]); p[3 * i + 2] = pick[at(i)]; }
    c->x = (int16_t)x0;
    c->y = (int16_t)top;
    c->w = (int16_t)(n * across);
    c->a1 = (int16_t)across;
    c->a2 = (int16_t)(255 - clampAlpha(alpha));   // how much of what is under it stays
    c->h = (int16_t)(bot - top);
    c->c = rgb565(a);
    c->c2 = rgb565(b);
}

void Canvas::hatch(int x, int y, int w, int h, uint32_t col, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0 || small()) return;
    Cmd* c = push(Op::Hatch);
    if (!c) return;
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)w; c->h = (int16_t)h;
    c->c = rgb565(col);
    c->alpha = (uint8_t)clampAlpha(alpha);
}

void Canvas::picture(int x, int y, int w, int h, const Backdrop& b, int sx, int sy, int art) {
    if (sx < 0 || sy < 0) return;
    w = imin(w, b.w - sx);
    h = imin(h, b.h - sy);
    if (w <= 0 || h <= 0) return;
    Cmd* c = push(Op::Picture);
    if (!c) return;
    c->x = (int16_t)x; c->y = (int16_t)y; c->w = (int16_t)(w * art); c->h = (int16_t)(h * art);
    c->a1 = (int16_t)sx; c->a2 = (int16_t)sy;
    c->radius = (uint8_t)art;
    c->bd = &b;
}

void Canvas::figure(int x, int y, int w, int h, const Backdrop& sheet, int sx, int sy, uint32_t col, uint32_t lit, int flip, int alpha, int swing, int phase, int size) {
    w = imin(w, sheet.w - sx) * size >> 8;
    h = imin(h, sheet.h - sy) * size >> 8;
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    int art = sheet.art;
    if (small()) { art = imax(1, less(art)); x = tx_ + less(x); y = ty_ + less(y); swing = less(swing); if (clipped(x - swing, y, w * art + 2 * swing, h * art)) return; }
    Cmd* c = push(Op::Figure);
    if (!c) return;
    c->x = (int16_t)(x - swing); c->y = (int16_t)y; c->w = (int16_t)(w * art + 2 * swing); c->h = (int16_t)(h * art);
    c->a1 = (int16_t)sx; c->a2 = (int16_t)sy;
    c->c = rgb565(col); c->c2 = rgb565(lit);
    c->alpha = (uint8_t)clampAlpha(alpha);
    c->flag = (uint8_t)(flip | phase << 2);
    c->radius = (uint8_t)swing;
    c->bd = &sheet;
    if (uint32_t* p = static_cast<uint32_t*>(payload(c, 2 * sizeof(uint32_t)))) { p[0] = (uint32_t)((256 << 8) / size); p[1] = (uint32_t)art; }   // stored pixels a drawn one, in 1/256; px a drawn one
}

void Canvas::pushClip(int x, int y, int w, int h) {
    if (small()) toSmall(x, y, w, h);
    const int16_t* cur = clips_[clipDepth_];
    const int x0 = imax(x, cur[0]), y0 = imax(y, cur[1]);
    int x1 = imin(x + w, cur[0] + cur[2]), y1 = imin(y + h, cur[1] + cur[3]);
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    if (clipDepth_ < 7) ++clipDepth_;
    int16_t* nc = clips_[clipDepth_];
    nc[0] = (int16_t)x0; nc[1] = (int16_t)y0; nc[2] = (int16_t)(x1 - x0); nc[3] = (int16_t)(y1 - y0);
    Cmd* c = push(Op::Clip);
    if (!c) return;
    c->x = nc[0]; c->y = nc[1]; c->w = nc[2]; c->h = nc[3];
}

void Canvas::popClip() {
    if (clipDepth_ > 0) --clipDepth_;
    const int16_t* cur = clips_[clipDepth_];
    Cmd* c = push(Op::Clip);
    if (!c) return;
    c->x = cur[0]; c->y = cur[1]; c->w = cur[2]; c->h = cur[3];
}

// ---------------------------------------------------------------------------------------------------------------------------------

void Canvas::rasterText(const Cmd& c, uint16_t* strip, int base, int y0, int y1, int cx0, int cx1) const {
    const Font& f = *c.font;
    const char* s = reinterpret_cast<const char*>(payloadOf(c));
    int pen16 = c.x * 16;
    while (*s) {
        const Glyph* g = f.find(utf8Next(s));
        if (!g) continue;
        const int gx = floorDiv16(pen16 + 8) + g->dx, gy = c.y + g->top;
        pen16 += g->adv16 + c.a1;
        if (!g->w || gy >= y1 || gy + g->h <= y0 || gx >= cx1 || gx + g->w <= cx0) continue;
        const uint8_t* bits = fontBits + f.at + g->off;
        const int ra = imax(y0, gy), rb = imin(y1, gy + g->h);
        const int xa = imax(cx0, gx), xb = imin(cx1, gx + g->w);
        for (int y = ra; y < rb; ++y) {
            uint16_t* row = strip + (y - base) * kWidth;
            const int r0 = (y - gy) * g->w;
            for (int x = xa; x < xb; ++x) {
                const int i = r0 + (x - gx);
                const int cov = (bits[i >> 1] >> ((i & 1) * 4)) & 15;
                if (cov) blend(row[x], c.c, c.alpha == 255 ? cov * 17 : cov * 17 * c.alpha / 255);
            }
        }
    }
}

// How far a pixel row lies below an edge that falls by `wide - kFine` across the pixel, in 32nds: `down`: from the edge's top to the row's foot, in 1/kFine px,
// `each` 32 / wide in 1/65536
[[gnu::always_inline]] static inline int under(int down, int wide, int each) { return down <= 0 ? 0 : down >= wide ? 32 : down * each >> 16; }

// The columns [from, to) of a line(), at most 32: a round pen along its points. A column's two edges are the pen's furthest reach there, and each is taken
// half way to its neighbours', so a pixel is covered as far as the pen covers it.
void Canvas::rasterLine(const Cmd& c, uint16_t* strip, int base, int y0, int y1, int from, int to) {
    constexpr int kMost = 34, kReach = 8;   // count-ok: 32 columns and one each side; the widest pen's
    static_assert(kFine == 16, "a whole px is a shift by 4 in here");
    const int16_t* const ys = reinterpret_cast<const int16_t*>(payloadOf(c));
    const int n = c.w, reach = imin(kReach, c.a1 / 2);
    int pen[kReach + 1];   // how high it is, so far from its middle
    for (int k = 0; k <= reach; ++k) pen[k] = (int)(sqrtf((float)(c.a1 * c.a1 - 4 * k * k)) * (float)(kFine / 2) + 0.5f);
    int16_t top[kMost], bot[kMost];
    const int16_t* const last = ys + n - 1;
    const uint32_t ink = (c.c | (uint32_t)c.c << 16) & kApart;
    for (int i = from - 1; i <= to; ++i) {
        const int16_t* const at = ys + (i < 0 ? 0 : i >= n ? n - 1 : i);
        const bool ends = at - reach < ys || at + reach > last;
        int t = *at - pen[0], b = *at + pen[0];
        for (int k = 1; k <= reach; ++k) {
            const int l = ends && at - k < ys ? *ys : at[-k], r = ends && at + k > last ? *last : at[k], p = pen[k];
            if (l < r) { if (l - p < t) t = l - p; if (r + p > b) b = r + p; }
            else { if (r - p < t) t = r - p; if (l + p > b) b = l + p; }
        }
        top[i - from + 1] = (int16_t)t;
        bot[i - from + 1] = (int16_t)b;
    }
    for (int i = from; i < to; ++i) {
        const int16_t *const t = top + (i - from) + 1, *const b = bot + (i - from) + 1;
        int ta = (t[-1] + t[0]) >> 1, tb = (t[0] + t[1]) >> 1, ba = (b[-1] + b[0]) >> 1, bb = (b[0] + b[1]) >> 1;
        if (ta > tb) { const int v = ta; ta = tb; tb = v; }
        if (ba > bb) { const int v = ba; ba = bb; bb = v; }
        const int first = imax(y0, ta >> 4), end = imin(y1, (bb >> 4) + 1);
        if (first >= end) continue;
        const int wt = tb - ta + kFine, wb = bb - ba + kFine, et = (32 << 16) / wt, eb = (32 << 16) / wb;
        const int solid = (tb + kFine - 1) >> 4, open = ba >> 4;   // the rows between are covered whole
        uint16_t* px = strip + c.x + i + (first - base) * kWidth;
        for (int y = first; y < end; ++y, px += kWidth) {
            if (y >= solid && y < open) { *px = c.c; continue; }
            const int foot = (y + 1) * kFine;
            int part = y < solid ? under(foot - ta, wt, et) : 32;
            if (y >= open) part -= under(foot - ba, wb, eb);
            if (part <= 0) continue;
            const uint32_t r = (((*px | (uint32_t)*px << 16) & kApart) * (32u - (uint32_t)part) + ink * (uint32_t)part) >> 5 & kApart;
            *px = (uint16_t)(r | r >> 16);
        }
    }
}

void Canvas::raster(uint16_t* strip, int y0, int rows, int x0, int x1) const {
    const int y1 = y0 + rows;
    x0 = imax(0, x0);
    x1 = imin(kWidth, x1);
    if (x0 >= x1) return;
    if (bd_)
        for (int r = 0; r < rows; ++r) {
            uint16_t* const row = strip + r * kWidth;
            if (r && bd_->sameRow(y0 + r, y0 + r - 1)) memcpy(row + x0, row - kWidth + x0, (size_t)(x1 - x0) * sizeof *row);
            else bd_->fillRow(row, y0 + r, x0, x1);
        }
    else
        for (int r = 0; r < rows; ++r) lay(strip + r * kWidth + x0, x1 - x0, bg_);
    // the column range is one more clip, under every clip the list sets
    int cx0 = x0, cy0 = 0, cx1 = x1, cy1 = kHeight;
    size_t pos = 0;
    while (pos < len_) {
        const Cmd& c = *reinterpret_cast<const Cmd*>(arena_ + pos);
        if (c.size == 0) break;   // cannot happen; never loop forever
        pos += c.size;
        if (c.op == Op::Nop) continue;
        if (c.op == Op::Clip) {
            cx0 = imax(x0, c.x); cy0 = imax(0, c.y); cx1 = imin(x1, c.x + c.w); cy1 = imin(kHeight, c.y + c.h);
            continue;
        }
        const int extra = c.op == Op::Text ? 4 : 0;   // glyph ink may reach a little past the line box
        const int ya = imax(imax(y0, cy0), c.y - extra), yb = imin(imin(y1, cy1), c.y + c.h + extra);
        if (ya >= yb) continue;
        switch (c.op) {
            case Op::Fill: case Op::Fills:
                for (int i = 0, n = fillsIn(c); i < n; ++i) {
                    const Fill f = fillAt(c, i);
                    const int xa = imax(cx0, f.x), xb = imin(cx1, f.x + f.w), ra = imax(ya, f.y), rb = imin(yb, f.y + f.h);
                    if (xa >= xb || ra >= rb) continue;
                    const Tint t(f.c, f.alpha);
                    for (int y = ra; y < rb; ++y) {
                        uint16_t* row = strip + (y - y0) * kWidth;
                        const int ry = y - f.y;
                        int in = 0;   // the columns at each end of this row that the corner's edge crosses: the two ends mirror each other
                        if (f.radius > 0 && (ry < f.radius || ry >= f.h - f.radius))
                            for (int cov; in < f.radius && (cov = roundCover(in, ry, f.w, f.h, f.radius)) < kCovered; ++in) ends(row, xa, xb, f.x + in, f.x + f.w - 1 - in, f.c, f.alpha * cov >> 8);
                        const int ma = imax(xa, f.x + in);
                        wash(row + ma, imin(xb, f.x + f.w - in) - ma, t);
                    }
                }
                break;
            case Op::Stroke: {
                const int wd = c.a1, r = c.radius;
                const int dash = wd * 3;
                // dashed: each side gets an odd number of segments, so every corner sits on a dash (as Chrome draws it)
                const int segX = imax(1, c.w / dash) | 1, segY = imax(1, c.h / dash) | 1;
                const int xa = imax(cx0, c.x), xb = imin(cx1, c.x + c.w);
                const int innerR = r > wd ? r - wd : 0;
                const Tint t(c.c, c.alpha);
                const auto part = [&](uint16_t* row, int from, int to) {   // the columns [from, to) of the box
                    from = imax(xa, c.x + from);
                    wash(row + from, imin(xb, c.x + to) - from, t);
                };
                for (int y = ya; y < yb && !c.flag; ++y) {
                    const int ry = y - c.y, in = ry < r || ry >= c.h - r ? r : 0;
                    uint16_t* row = strip + (y - y0) * kWidth;
                    for (int k = in ? cornerFrom(ry, c.h, r) : 0; k < in; ++k) {
                        const int out = roundCover(k, ry, c.w, c.h, r);
                        if (!out) continue;
                        const int hole = roundCover(k - wd, ry - wd, c.w - 2 * wd, c.h - 2 * wd, innerR);
                        if (hole == kCovered) break;   // and so is every column from here to the middle
                        ends(row, xa, xb, c.x + k, c.x + c.w - 1 - k, c.c, c.alpha * (out - hole) >> 8);
                    }
                    if (ry < wd || ry >= c.h - wd) { part(row, in, c.w - in); continue; }
                    part(row, in, wd);
                    part(row, imax(wd, c.w - wd), c.w - in);
                }
                for (int y = ya; y < yb && c.flag; ++y) {
                    const int ry = y - c.y;
                    const bool band = ry < wd || ry >= c.h - wd;
                    const int right = c.x + c.w - (ry < r || ry >= c.h - r ? imax(r, wd) : wd);   // where this row's right side starts, its corner included
                    const int skip = ry < r || ry >= c.h - r ? cornerFrom(ry, c.h, r) : 0, end = imin(xb, c.x + c.w - skip);
                    uint16_t* row = strip + (y - y0) * kWidth;
                    for (int x = imax(xa, c.x + skip); x < end; ++x) {
                        const int rx = x - c.x;
                        const bool side = rx < wd || rx >= c.w - wd;
                        int cov = 256;
                        const bool nearCorner = r && (ry < r || ry >= c.h - r) && (rx < r || rx >= c.w - r);
                        if (nearCorner) {
                            const int hole = roundCover(rx - wd, ry - wd, c.w - 2 * wd, c.h - 2 * wd, innerR);
                            if (hole == kCovered) { x = imax(x, c.x + c.w - 2 - rx); continue; }   // over to the same place at the other end
                            cov = roundCover(rx, ry, c.w, c.h, r) - hole;
                        } else if (!band && !side) {
                            x = imax(x, right - 1);   // jump over the inside
                            continue;
                        }
                        if (cov <= 0) continue;
                        const bool on = band ? ((rx * segX / c.w) & 1) == 0 : ((ry * segY / c.h) & 1) == 0;
                        if (on) blend(row[x], c.c, c.alpha * cov >> 8);
                    }
                }
                break;
            }
            case Op::Text: rasterText(c, strip, y0, ya, yb, cx0, cx1); break;
            case Op::Curve: {
                const int16_t* ys = reinterpret_cast<const int16_t*>(payloadOf(c));
                const bool fine = c.flag;
                const int t = c.a1, half = strokeHalf(t, fine), n = c.w;
                const uint8_t* const reach = reinterpret_cast<const uint8_t*>(ys + n);
                const auto rowOf = [&](int i) __attribute__((always_inline)) { return fine ? (ys[i] + kFine - 1) >> 4 : ys[i]; };   // where the ground begins
                const int ia = imax(0, cx0 - c.x), ib = imin(n, cx1 - c.x);
                const Tint under(c.c2, c.radius);
                for (int from = ia, to; from < ib; from = to) {
                    const int b = from / kLook;
                    to = imin(ib, (b + 1) * kLook);
                    const int top = reach[2 * b] * kReachStep, bot = reach[2 * b + 1] * kReachStep;   // how far the line goes in these columns, a stroke's reach each side included
                    if (c.radius)   // the ground under the line: whole rows below it, and above its lowest point the runs of columns it has passed
                        for (int y = imax(ya, top); y < imin(yb, c.a2); ++y) {
                            uint16_t* const row = strip + (y - y0) * kWidth + c.x;
                            if (y >= bot) { wash(row + from, to - from, under); continue; }
                            for (int i = from; i < to; ++i) {
                                const int first = i;
                                while (i < to && rowOf(i) <= y) ++i;
                                wash(row + first, i - first, under);
                            }
                        }
                    if (fine) {   // (`top` and `bot`: a row round each end for the pen)
                        if (top - half - 2 < yb && bot + half + 2 > ya) rasterLine(c, strip, y0, ya, yb, from, to);
                        continue;
                    }
                    if (top - half >= yb || bot + half < ya) continue;
                    // a stroked polyline: the segments touching columns i-half .. i+half, each covering its two end values
                    for (int i = from; i < to; ++i) {
                        const int ka = imax(0, i - half), kb = imin(n - 1, i + half);
                        int lo = ys[ka], hi = lo;
                        if (ka) { const int mid = (lo + ys[ka - 1]) / 2; lo = imin(lo, mid); hi = imax(hi, mid); }   // the half of a segment that reaches in from the left
                        for (int k = ka + 1; k <= kb; ++k) { const int v = ys[k]; if (v < lo) lo = v; if (v > hi) hi = v; }
                        if (!half && i + 1 < n) { const int mid = (ys[i] + ys[i + 1]) / 2; lo = imin(lo, mid); hi = imax(hi, mid); }
                        const int x = c.x + i;
                        for (int y = imax(ya, lo - half); y < imin(yb, hi + half + 1); ++y) strip[(y - y0) * kWidth + x] = c.c;
                    }
                }
                break;
            }
            case Op::Columns: {
                const int16_t* p = reinterpret_cast<const int16_t*>(payloadOf(c));
                const int wide = c.a1, first = imax(0, cx0 - c.x) / wide, stays = c.a2;
                const auto bar = [&](int at, int across, int y, int last, uint16_t col) {   // rows [y, last)
                    uint16_t* q = strip + (y - y0) * kWidth + at;
                    if (stays) { for (; y < last; ++y, q += kWidth) for (int i = 0; i < across; ++i) blend(q[i], col, 255 - stays); }
                    else if (across == kPageArt) { for (; y < last; ++y, q += kWidth) q[0] = q[1] = q[2] = col; }
                    else for (; y < last; ++y, q += kWidth) for (int i = 0; i < across; ++i) q[i] = col;
                };
                p += 3 * first;
                for (int x = c.x + first * wide, end = imin(cx1, c.x + c.w); x < end; x += wide, p += 3) {
                    const int lo = p[0], hi = p[1];
                    const uint16_t col = p[2] & 1 ? c.c2 : c.c;
                    const int xa = imax(cx0, x), xb = imin(end, x + wide);
                    if (!(p[2] & kLeads) || x + wide >= c.x + c.w) {
                        if (const int y = imax(ya, lo), last = imin(yb, hi); y < last) bar(xa, xb - xa, y, last, col);
                        continue;
                    }
                    const int lo1 = p[3], hi1 = p[4];
                    if (imin(lo, lo1) >= yb || imax(hi, hi1) <= ya || (lo >= hi && lo1 >= hi1)) continue;
                    const int from = imax(ya, imax(lo, lo1)), to = imin(yb, imin(hi, hi1));   // the rows every pixel of it has; over and under them a slope
                    const bool whole = from < to;
                    if (whole) bar(xa, xb - xa, from, to, col);
                    if (whole && from == ya && to == yb) continue;
                    for (int at = xa; at < xb; ++at) {
                        const int y = imax(ya, lo + (lo1 - lo) * (at - x) / wide), last = imin(yb, hi + (hi1 - hi) * (at - x) / wide);
                        if (y < (whole ? from : last)) bar(at, 1, y, whole ? from : last, col);
                        if (whole && to < last) bar(at, 1, to, last, col);
                    }
                }
                break;
            }
            case Op::Hatch: {
                // the distance along the 135deg gradient is (x + y) / sqrt 2: in 1/256 px, 181 per pixel; a band of 9 px every 18
                const int xa = imax(cx0, c.x), xb = imin(cx1, c.x + c.w);
                for (int y = ya; y < yb; ++y) {
                    uint16_t* row = strip + (y - y0) * kWidth;
                    int d = (((y - c.y) + (xa - c.x)) * 181) % (18 * 256);
                    for (int x = xa; x < xb; ++x) {
                        if (d >= 9 * 256) blend(row[x], c.c, c.alpha);
                        d += 181;
                        if (d >= 18 * 256) d -= 18 * 256;
                    }
                }
                break;
            }
            case Op::Picture: {
                const int xa = imax(cx0, c.x), xb = imin(cx1, c.x + c.w);
                const int off = c.x - c.a1 * c.radius;   // where the stored picture's first column would be
                for (int y = ya, was = -1; y < yb; ++y) {
                    const int down = (y - c.y) / c.radius;
                    uint16_t* const row = strip + (y - y0) * kWidth;
                    if (down == was) memcpy(row + xa, row - kWidth + xa, (size_t)(imax(xa, xb) - xa) * sizeof *row);
                    else c.bd->fill(row + off, down + c.a2, xa - off, xb - off, c.radius);
                    was = down;
                }
                break;
            }
            case Op::Figure: {
                const uint32_t* const how = reinterpret_cast<const uint32_t*>(payloadOf(c));
                const int step = (int)how[0], art = (int)how[1], fw = c.w - 2 * c.radius;
                const uint8_t* const px = c.bd->px;
                const int keys[4] = {px[0] & 15, px[0] >> 4, px[1] & 15, px[1] >> 4};   // count-ok: a sheet's keys (gfx/Cast.h)
                uint16_t pal[kBackdropColours];
                memcpy(pal, c.bd->pal, sizeof pal);
                pal[keys[1]] = c.c;
                pal[keys[2]] = c.c2;
                pal[keys[3]] = (uint16_t)(c.c >> 1 & 0x7BEF);
                Tint inks[kBackdropColours];
                for (int i = 0; i < kBackdropColours; ++i) inks[i] = Tint(pal[i], c.alpha);
                const int across = fw / art, dir = c.flag & kMirror ? -step : step;
                for (int down = (ya - c.y) / art; c.y + down * art < yb; ++down) {   // a stored row: the same runs on each of its screen rows
                    const int row = c.flag & kUpset ? c.h / art - 1 - down : down;
                    const uint8_t* src = c.bd->stored((row * step >> 8) + c.a2);
                    const int at = c.x + c.radius + (c.radius ? swung(down * 5 + (c.flag >> 2), c.radius) : 0);   // count-ok: how fast the swing goes down the water
                    const int xa = imax(cx0, at), xb = imin(cx1, at + fw), ra = imax(ya, c.y + down * art), rb = imin(yb, c.y + (down + 1) * art);
                    if (xa >= xb) continue;
                    int over = (xa - at) / art, was = keys[0], from = xa;
                    const int last = (xb - 1 - at) / art;
                    for (int o = (c.flag & kMirror ? across - 1 - over : over) * step; ; ++over, o += dir) {
                        int i = -1;
                        if (over <= last) { const int sx = c.a1 + (o >> 8); i = src[sx >> 1] >> ((sx & 1) * 4) & 15; if (i == was) continue; }
                        const int x = over <= last ? imax(xa, at + over * art) : xb;
                        if (was != keys[0]) for (int y = ra; y < rb; ++y) wash(strip + (y - y0) * kWidth + from, x - from, inks[was]);
                        if (i < 0) break;
                        was = i;
                        from = x;
                    }
                }
                break;
            }
            case Op::Clip: case Op::Nop: break;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Signatures. Each command (but a curve: pieceOf) is hashed once (all its bytes, which are all set: Cmd has no unset padding and payload() zeroes its own, with the
// clip in force), then folded, in list order, into every tile its footprint reaches. A command that moved changes the signature of the tiles
// it left (it is missing there now) and of the tiles it reached.

bool Canvas::textInk(const Cmd& c, int& x0, int& x1) {
    const Font& f = *c.font;
    const char* s = reinterpret_cast<const char*>(payloadOf(c));
    int pen16 = c.x * 16;
    x0 = kWidth * 4; x1 = -kWidth * 4;
    while (*s) {   // the pen walk of rasterText()
        const Glyph* g = f.find(utf8Next(s));
        if (!g) continue;
        const int gx = floorDiv16(pen16 + 8) + g->dx;
        pen16 += g->adv16 + c.a1;
        if (!g->w) continue;
        x0 = imin(x0, gx);
        x1 = imax(x1, gx + g->w);
    }
    return x0 < x1;
}

static inline uint32_t fold(uint32_t sig, uint32_t h) {
    sig = (sig ^ h) * 0x9E3779B1u;
    return sig ^ (sig >> 15);
}

// The columns [x0, x1) of a curve or of columns(): a hash of everything raster() reads to draw them, and where.
Canvas::Piece Canvas::pieceOf(const Cmd& c, int x0, int x1) {
    const int16_t* p = reinterpret_cast<const int16_t*>(payloadOf(c));
    const bool curve = c.op == Op::Curve, fine = curve && c.flag;
    const int half = curve && !fine ? (c.a1 - 1) / 2 : 0, reach = fine ? c.a1 / 2 + 1 : curve ? half + 1 : 0, pen = c.a1 * (kFine / 2), each = curve ? 1 : 3, wide = curve ? 1 : c.a1;   // a stroke looks at its neighbours' ends too
    const int i0 = imax(0, x0 - c.x - reach) / wide;
    int i1 = (imin(c.w, x1 - c.x + reach) + wide - 1) / wide;
    if (!curve && i1 > i0 && i1 * wide < c.w && p[3 * i1 - 1] & kLeads) ++i1;   // count-ok: a column's low, high and pick
    Piece o{2166136261u, 0, kHeight, 0, 0, kHeight};
    auto mixIn = [&o](uint32_t word) { o.hash = (o.hash ^ word) * 16777619u; };
    mixIn((uint32_t)c.op | (uint32_t)c.radius << 8 | (uint32_t)(uint16_t)c.a1 << 16);
    mixIn((uint32_t)c.c | (uint32_t)c.c2 << 16);
    mixIn((uint32_t)(uint16_t)c.a2 | (uint32_t)(uint16_t)(c.x + i0) << 16);
    mixIn((uint32_t)(i1 - i0) | (uint32_t)fine << 16);
    int pick = -1;   // one colour all through
    bool one = true;
    o.within = o.hash * 16777619u + 1u;
    for (int i = i0; i < i1; ++i) {
        const int16_t* at = p + i * each;
        for (int k = 0; k < each; ++k) mixIn((uint16_t)at[k]);
        if (!curve && at[0] >= at[1] && !((at[2] & kLeads && i + 1 < i1 && at[3] < at[4]) || (i > i0 && at[-1] & kLeads && at[-3] < at[-2]))) { o.within = (o.within ^ (uint32_t)(i - i0)) * 16777619u; continue; }   // a gap between bars: it is one at every height
        const int y = fine ? (at[0] - pen) >> 4 : at[0], foot = fine ? (at[0] + pen - 1) >> 4 : y;   // the first and the last row it touches
        o.top = imin(o.top, y);
        o.bot = imax(o.bot, curve ? foot + 1 : at[1]);
        o.in0 = imax(o.in0, foot);
        if (!curve) o.in1 = imin(o.in1, at[1]), one = one && (pick < 0 || at[2] == pick), pick = at[2];   // count-ok: a column's low, high and pick
    }
    if (curve) {
        o.top -= half; o.bot += half;
        o.in0 += half + 1;
        o.in1 = c.a2 >= 0 && c.radius ? c.a2 : 0;
        o.bot = imax(o.bot, o.in1);
    } else if (one && pick >= 0) o.within ^= (uint32_t)pick;
    else o.in1 = 0;
    return o;
}

// What a live sheet's figure shows in [x0, x1) by [y0, y1): the colours of its stored pixels there. Only one that stands upright and whole is told apart so finely.
uint32_t Canvas::shownOf(const Cmd& c, int x0, int y0, int x1, int y1) {
    const int art = (int)reinterpret_cast<const uint32_t*>(payloadOf(c))[1];
    if (c.flag || c.radius || c.w / art > c.bd->w || art < c.bd->art) { x0 = c.x; y0 = c.y; x1 = c.x + c.w; y1 = c.y + c.h; }
    uint32_t h = 2166136261u;
    const int from = ((x0 - c.x) / art + c.a1) / 2, to = ((x1 - 1 - c.x) / art + c.a1) / 2;
    for (int sy = (y0 - c.y) / art + c.a2; sy <= (y1 - 1 - c.y) / art + c.a2; ++sy) {
        const uint8_t* const src = c.bd->stored(sy);
        for (int i = from; i <= to; ++i) h = (h ^ ((uint32_t)c.bd->pal[src[i] & 15] | (uint32_t)c.bd->pal[src[i] >> 4] << 16)) * 16777619u;
    }
    return h;
}

uint32_t Canvas::base() const { return bd_ ? fold(fold(0x811C9DC5u, bg_), bd_->hash) : fold(0x811C9DC5u, bg_); }   // a backdrop: its picture, by hash

void Canvas::signatures(uint32_t* sig, int tileW, int tileH, int tilesX, int tilesY, uint32_t* ink) const {
    const int n = tilesX * tilesY;
    const uint32_t seed = base();
    for (int i = 0; i < n; ++i) sig[i] = seed;
    if (ink) memset(ink, 0, (size_t)n * sizeof(uint32_t));
    const int w = imin(kWidth, tilesX * tileW), hgt = imin(kHeight, tilesY * tileH);
    int cx0 = 0, cy0 = 0, cx1 = w, cy1 = hgt;
    const auto withClip = [&](uint32_t h) { return ((h ^ (uint32_t)(cx0 | cx1 << 16)) * 16777619u ^ (uint32_t)(cy0 | cy1 << 16)) * 16777619u; };
    const auto reach = [&](uint32_t h, int xa, int xb, int ya, int yb) {   // fold it into every tile its footprint reaches, and the footprint, cut to each, into the ink
        const int tx0 = xa / tileW, tx1 = (xb - 1) / tileW, ty1 = (yb - 1) / tileH;
        for (int ty = ya / tileH; ty <= ty1; ++ty) {
            const int ry0 = imax(ya - ty * tileH, 0), ry1 = imin(yb - ty * tileH, tileH);
            for (int tx = tx0, i = ty * tilesX + tx0; tx <= tx1; ++tx, ++i) {
                sig[i] = fold(sig[i], h);
                if (ink) ink[i] = inkUnion(ink[i], inkBox(imax(xa - tx * tileW, 0), imin(xb - tx * tileW, tileW), ry0, ry1));
            }
        }
    };
    size_t pos = 0;
    while (pos < len_) {
        const Cmd& c = *reinterpret_cast<const Cmd*>(arena_ + pos);
        if (c.size == 0) break;   // as raster()
        pos += c.size;
        if (c.op == Op::Nop) continue;
        if (c.op == Op::Clip) {   // as raster()
            cx0 = imax(0, c.x); cy0 = imax(0, c.y); cx1 = imin(w, c.x + c.w); cy1 = imin(hgt, c.y + c.h);
            continue;
        }
        // the footprint: the rows raster() visits, and the columns each op can reach
        const int extra = c.op == Op::Text ? 4 : 0;
        const int ya = imax(cy0, c.y - extra), yb = imin(cy1, c.y + c.h + extra);
        if (ya >= yb) continue;
        int xa = c.x, xb = c.x + c.w;
        if (c.op == Op::Text && !textInk(c, xa, xb)) continue;
        xa = imax(cx0, xa); xb = imin(cx1, xb);
        if (xa >= xb) continue;
        if (c.op == Op::Curve || c.op == Op::Columns) {   // a tile of its own for each piece: a curve that moved at one end leaves the rest alone
            for (int tx = xa / tileW; tx <= (xb - 1) / tileW; ++tx) {
                const Piece piece = pieceOf(c, imax(xa, tx * tileW), imin(xb, (tx + 1) * tileW));
                const int top = imax(piece.top, cy0), bot = imin(piece.bot, cy1);
                for (int ty = top / tileH; top < bot && ty <= (bot - 1) / tileH; ++ty) {
                    uint32_t& at = sig[ty * tilesX + tx];
                    at = fold(fold(at, ty * tileH >= piece.in0 && (ty + 1) * tileH <= piece.in1 ? piece.within : piece.hash), (uint32_t)(cx0 | cx1 << 16) ^ (uint32_t)(cy0 | cy1 << 16) * 16777619u);
                    if (!ink) continue;
                    uint32_t& box = ink[ty * tilesX + tx];
                    box = inkUnion(box, inkBox(imax(xa - tx * tileW, 0), imin(xb - tx * tileW, tileW), imax(top - ty * tileH, 0), imin(bot - ty * tileH, tileH)));
                }
            }
            continue;
        }
        if (c.op == Op::Fill || c.op == Op::Fills) {   // each by itself, the same alone or in a run
            for (int i = 0, many = fillsIn(c); i < many; ++i) {
                const Fill f = fillAt(c, i);
                const int fxa = imax(cx0, f.x), fxb = imin(cx1, f.x + f.w), fya = imax(cy0, f.y), fyb = imin(cy1, f.y + f.h);
                if (fxa >= fxb || fya >= fyb) continue;
                uint32_t h = 2166136261u;
                const uint32_t words[] = {(uint32_t)(uint16_t)f.x | (uint32_t)f.y << 16, (uint32_t)(uint16_t)f.w | (uint32_t)f.h << 16, (uint32_t)f.alpha | (uint32_t)f.radius << 8 | (uint32_t)f.c << 16};
                for (const uint32_t word : words) h = (h ^ word) * 16777619u;
                reach(withClip(h), fxa, fxb, fya, fyb);
            }
            continue;
        }
        // the command: its bytes and payload, word by word (every size is a multiple of 8), and the clip it is drawn under
        uint32_t h = 2166136261u;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&c);
        for (uint32_t i = 0; i < c.size; i += 4) {
            uint32_t word;
            memcpy(&word, p + i, 4);
            h = (h ^ word) * 16777619u;
        }
        reach(withClip(h), xa, xb, ya, yb);
        if (c.op != Op::Figure || !c.bd->live) continue;
        for (int ty = ya / tileH; ty <= (yb - 1) / tileH; ++ty)
            for (int tx = xa / tileW; tx <= (xb - 1) / tileW; ++tx) {
                uint32_t& at = sig[ty * tilesX + tx];
                at = fold(at, shownOf(c, imax(xa, tx * tileW), imax(ya, ty * tileH), imin(xb, (tx + 1) * tileW), imin(yb, (ty + 1) * tileH)));
            }
    }
}

}  // namespace gfx
