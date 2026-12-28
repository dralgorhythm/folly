#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// LAMP's place. The beams lie over the backdrop, and the iron they pass behind is drawn again. The lens and the
// governor are sheets worked out for each picture.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kX = 160, kMid = 74;   // the lens's middle, art pixels, as painted
// its sheet, that one's first row, and how far it is to its side
constexpr int kLensW = 92, kLensH = 71, kLensY = 38, kWide = 43;
// the governor's, its place, and its spindle's column
constexpr int kGovW = 68, kGovH = 46, kGovX = 30, kGovY = 90, kPin = 64 - kGovX;
constexpr int kFlatDots[2][2] = {{0, 2}, {3, 1}};   // [y][x]: where two tones meet, in quarters
constexpr uint32_t kIron = 0x141a34, kEdge = 0x4a3862, kCream = 0xffecc8, kWarm = 0xffd696, kHot = 0xff7846,
                   kWhite = 0xfffbe4;
constexpr Figure kTiny = {284, 153, 27, 20};

// the glass's seven, dark to light; the first five of it hot; brass dark to light; the governor's iron, where the lens
// has glass
enum Ink : uint8_t { CLEAR, GLASS, LIGHT = GLASS + 5, WHITE, HOT, BRASS = HOT + 5, IRON = GLASS, kInks = BRASS + 3 };
constexpr uint32_t kColours[kInks] = {0,        0x1a2448, 0x24406a, 0x2f6680, 0x58989a, 0xa8c8a0, 0xffe0a0, 0xfffbe4,
                                      0x2c1c40, 0x5c2848, 0xa03c48, 0xe06840, 0xffa050, 0x83503c, 0xc5803c, 0xf0b45c};
static_assert(kInks == kBackdropColours, "the lens has a colour for each");

struct State {
    float weight, bend, depth, width, drive, low, wet;
    // where the sound had it; the lens's turn 0..1; bull's eyes a second; the drum's turn; the governor's, radians
    float sweep, turn, rate, drum, arms;
    float light;
    bool awake;
};
State gState;
constexpr float kResting = 0.33f;
// a beam's half of the page for each of the four
// a beam's first column from the middle; the rows it can lie in
constexpr int kBeamX = 27, kBeamW = kAcross / 2 - kBeamX + 1, kBeamY = 31, kBeamH = 95;
static_assert(kBeamW % 2 == 0, "two pixels to a byte");
SheetRoom gAirRoom((size_t)kBeamW * (2 * kBeamH + 1));
SheetRoom gLensRoom((size_t)(kLensW / 2) * (kLensH + 1)), gGovRoom((size_t)(kGovW / 2) * (kGovH + 1));
Backdrop gLens, gGov, gAir;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
int alphaOf(float v) { return 16 * nearest(16.0f * unit(v)) * 255 / 256; }
float curveAt(int x) {
    const float d = (float)(x - kX) * (1.0f / 60.0f);
    return d * d;
}   // the room is round

struct Sheet {
    uint8_t* px;
    int w, h;
    void put(int x, int y, int c) const {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        // the first row holds its keys (gfx/Cast.h): only CLEAR is used
        uint8_t& b = px[(y + 1) * (w / 2) + (x >> 1)];
        b = (uint8_t)(x & 1 ? (b & 15) | c << 4 : (b & 240) | c);
    }
    // inside the sheet; `every`: each row, or every second
    void column(int x, int from, int to, int c, int every) const {
        const uint8_t keep = x & 1 ? 15 : 240, ink = (uint8_t)(x & 1 ? c << 4 : c);
        const int step = w / 2 * every;
        uint8_t* b = px + (from + 1) * (w / 2) + (x >> 1);
        for (int n = to - from; n > 0; n -= every, b += step) *b = (uint8_t)((*b & keep) | ink);
    }
    void show(Canvas& cv, Backdrop& as, int x, int y) const {
        for (int i = 0; i < kInks; ++i) as.pal[i] = rgb565(kColours[i]);
        as.px = px;
        as.w = w;
        as.h = h + 1;
        as.art = kPx;
        as.live = true;
        ++as.hash;   // another picture
        cv.figure(x * kPx, y * kPx, w, h, as, 0, 1, 0, 0);
    }
    void clear() const { memset(px, 0, (size_t)(w / 2) * (size_t)(h + 1)); }
};

// The governor: the lens's speed throws its balls out, WEIGHT is how big all of it is
void governor(const Sheet& to, float rate, float turn, float weight) {
    const float out = unit(log2f(fmaxf(rate, 0.3f) * (1.0f / 0.3f)) * (1.0f / 4.54f)), lean = 0.22f + 1.05f * out,
                r = 3.0f + 5.5f * weight, reach = 25.0f * sinf(lean), hang = 7.0f + 25.0f * cosf(lean);
    const int collar = nearest(27.0f - 8.0f * out);
    const auto line = [&](float x0, float y0, float x1, float y1, int c) {
        for (int i = 0; i <= 26; ++i)
            to.put(nearest(between(x0, x1, (float)i * (1.0f / 26.0f))),
                   nearest(between(y0, y1, (float)i * (1.0f / 26.0f))), c);
    };
    for (int y = 5; y < kGovH; ++y) to.put(kPin, y, BRASS), to.put(kPin - 1, y, BRASS);
    // the flywheel
    const int wide = nearest(5.0f + 28.0f * weight), thick = nearest(3.0f + 11.0f * weight);
    for (int x = -wide; x <= wide; ++x) {
        const int mark = (int)(asinf((float)x / (float)wide) * 2.0f + turn + 8.0f) & 1;
        for (int y = 0; y < thick; ++y)
            to.put(kPin + x, kGovH - 3 - y, y == thick - 1 ? BRASS + 2 : y == 0 ? BRASS : IRON + mark);
    }
    for (int i = 0; i < 2; ++i) {
        const float side = (cosf(turn) < 0.0f) == (i > 0) ? -1.0f : 1.0f, x = (float)kPin + side * reach * sinf(turn);
        line((float)kPin, 5.0f, x, hang, BRASS + i);
        line(between((float)kPin, x, 0.45f), between(5.0f, hang, 0.45f), (float)kPin, (float)collar, BRASS);
        for (int dy = -8; dy <= 8; ++dy)   // the largest
            for (int dx = -8; dx <= 8; ++dx) {   // the largest
                const float d = sqrtf((float)(dx * dx + dy * dy)), lit = (float)(dx + dy);
                if (d < r)
                    to.put(nearest(x) + dx, nearest(hang) + dy,
                           d < r - 0.8f && lit < -0.35f * r ? BRASS + 2
                               : lit < 0.35f * r            ? BRASS + 1
                                                            : BRASS);
            }
    }
    for (int x = -4; x < 5; ++x)
        for (int y = 0; y < 3; ++y) to.put(kPin + x, collar + y, BRASS + 2), to.put(kPin + x / 2, 2 + y, BRASS + 2);
}
}   // namespace

void lampRoom(Canvas& cv, const Backdrop* smithy, bool opened, float dtMs, const Lamp& to, const Moves& moves) {
    State& s = gState;
    const float way = opened ? 1.0f : 1.0f - powf(0.62f, dtMs * 0.03f);
    for (int i = 0; i < 7; ++i) (&s.weight)[i] += ((&to.weight)[i] - (&s.weight)[i]) * way;   // the knobs
    // The sound's sweep is a quarter of a turn. While the lane is quiet the effect sleeps and says nothing new, so the
    // lens goes on at SPEED and closes on the sound's place over a fifth of a second: it never stands or goes back.
    if (opened)
        s.turn = 0.25f * to.sweep, s.rate = to.speed, s.drum = s.arms = 0.0f, s.sweep = to.sweep, s.awake = false,
        s.light = to.lit ? 1.0f : kResting;
    const auto short_ = [](float d) { return d - floorf(d + 0.5f); };
    const bool awake = to.sweep != s.sweep;
    const float now = (awake && s.awake ? short_(to.sweep - s.sweep) * 1000.0f / fmaxf(dtMs, 1.0f) : to.speed);
    s.rate += (fmaxf(now, 0.0f) - s.rate) * 0.3f;
    s.awake = awake;
    s.sweep = to.sweep;
    const float by = s.rate * 0.001f * dtMs,
                off = awake || to.speed <= 0.0f ? short_(to.sweep - 4.0f * s.turn - by) * unit(dtMs * (1.0f / 90.0f))
                                                : 0.0f,
                on = to.speed > 0.0f ? fmaxf(by + off, 0.35f * by) : by + off;
    s.turn += 0.25f * on;
    s.turn -= floorf(s.turn);
    s.drum += 0.22f * on * unit(4.0f * s.low);
    s.drum -= floorf(s.drum * 5.0f) * 0.2f;   // its five slots are the same
    const float rests = (to.lit ? 1.0f : kResting) - s.light;
    s.light += fminf(fmaxf(rests, -0.0007f * dtMs), 0.004f * dtMs);
    s.arms = fmodf(s.arms + fminf(s.rate, 3.0f) * kPi * 0.001f * dtMs, 2.0f * kPi);

    const float level = 0.35f + 0.65f * ringing(moves, 30.0f, 350.0f),
                glows = s.light * s.wet * (0.30f + 0.70f * level);
    // sine and cosine of where it points: 1 to the right, 1 at us
    struct Eye {
        float side, near_, x, across, wide, ring, rim, hot;
    } eyes[4];
    const float blur = unit((s.rate - 1.6f) * (1.0f / 3.0f));
    float flash = 0.0f;
    int faces = 0;
    for (int k = 0; k < 4; ++k) {
        Eye& e = eyes[k];
        const float at = 2.0f * kPi * (s.turn + 0.25f * (float)k);
        e.side = sinf(at);
        e.near_ = cosf(at);
        if (e.near_ > eyes[faces].near_) faces = k;
        const float fr = fmaxf(e.near_, 0.0f), sq = fmaxf(fr, 0.16f) * (1.0f + 1.1f * blur);
        e.x = (float)kX + 0.97f * (float)kWide * e.side;
        e.across = 1.0f / (sq * sq);
        e.wide = 1.0f / fmaxf(e.near_ * e.near_, 0.09f);
        e.ring = 0.25f + 1.55f * glows * between(0.55f, fr * fr * sqrtf(fr), s.depth);
        e.rim = blur < 0.6f ? 27.0f + 1.6f / fmaxf(sq, 0.35f) : 0.0f;
        e.rim *= e.rim;
        const float full = fr * fr * fr;
        e.hot = 2.6f + 1.2f * fr;
        flash = fmaxf(flash, full * full * full * fr);
    }
    flash *= glows * (0.10f + 0.90f * s.depth) * fminf(fmaxf(2.2f - s.rate * (1.0f / 2.2f), 0.25f), 1.0f);

    // The beams: a core, a middle and a rim of ever fewer dots
    const Sheet air{gAirRoom.px(), 2 * kBeamW, 2 * kBeamH};
    memset(air.px + kBeamW, 0, (size_t)kBeamW * 2 * kBeamH);
    // low, it is rose, or it lies on the sky like mist
    const uint32_t clear = mix(kCream, 0xf08c7c, nearest(255.0f * (s.light - kResting) / (1.0f - kResting)));
    gAir.pal[1] = rgb565(mix(0xff965a, clear, nearest(230.0f * s.drive)));
    gAir.px = air.px;
    gAir.w = air.w;
    gAir.h = air.h + 1;
    gAir.art = kPx;
    gAir.live = true;
    ++gAir.hash;   // another picture
    float boat = 0.0f;
    for (int n = 0; n < 4; ++n) {   // the beams
        const Eye& e = eyes[n];
        const float far = fabsf(e.side),
                    strong = (0.60f + 0.40f * level) * s.light * s.wet * fminf(1.6f * far, 1.0f) *
            unit(8.0f * far - 0.8f) * unit(25.0f * s.width) * unit(1.0f + 2.0f * e.near_);
        const float ends = 30.0f + 210.0f * s.width * far + (float)kWide;
        const bool left = e.side < 0.0f;
        if (strong < 0.05f) continue;
        const int atX = n % 2 * kBeamW, atY = n / 2 * kBeamH;
        int first = kBeamH, last = 0;
        for (int i = 0; i < kBeamW && (float)(kBeamX + i) < ends; ++i) {
            const int d = kBeamX + i, x = atX + (left ? kBeamW - 1 - i : i);
            const float over = (float)i * (1.0f / 120.0f),
                        mid = (float)(kMid - kBeamY) + (left ? -46.0f : 46.0f) * s.bend * over * over,
                        in = curveAt(kX + d);
            const float half = 2.5f + (float)d * (0.05f + 0.12f * fmaxf(e.near_, 0.0f));
            const auto row = [&](float y) { return nearest(fminf(fmaxf(y, in), (float)kBeamH - in)); };
            static constexpr struct {
                float half, far;
            } kSteps[] = {{1.05f, 0.80f}, {0.80f, 0.90f}, {0.52f, 1.0f}};
            for (int j = 0; j < 3; ++j) {   // the steps
                // each comes to a point
                const float w = kSteps[j].half * half * unit((ends * kSteps[j].far - (float)d) * (1.0f / 60.0f));
                int y0 = row(mid - w);
                const int y1 = row(mid + w);
                if (y0 < first) first = y0;
                if (y1 > last) last = y1;
                if (j == 0 && (x & 1)) continue;   // a dot in four
                if (j < 2) y0 += (y0 + (j ? x : 0)) & 1;
                air.column(x, atY + y0, atY + y1, 1, j < 2 ? 2 : 1);
            }
        }
        cv.figure((left ? kX - kBeamX - kBeamW : kX + kBeamX) * kPx, (kBeamY + first) * kPx, kBeamW, last - first, gAir,
                  atX, atY + first + 1, 0, 0, 0, alphaOf(0.85f * strong));
        const float hits = fmaxf(1.0f - 2.4f * fabsf(e.side - 0.93f) - 0.5f * fabsf(e.near_ - 0.37f), 0.0f);
        boat = fmaxf(boat, hits * hits * strong * fminf(2.0f * s.width, 1.0f));
    }
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    memset(pick, 0, (size_t)kAcross);
    if (const int lit = alphaOf(1.3f * boat)) {
        for (int i = 0; i < 7; ++i) lo[i] = (int16_t)((103 - 2 * (i > 0 ? i : 1)) * kPx), hi[i] = 101 * kPx;
        for (int i = 7; i < 15; ++i) lo[i] = (int16_t)((87 + (i - 5) * 5 / 3) * kPx), hi[i] = 101 * kPx;
        cv.columns(255 * kPx, lo, hi, pick, 7, kCream, 0, kPx, lit);
        cv.columns(264 * kPx, lo + 7, hi + 7, pick, 8, kCream, 0, kPx, lit);
    }
    // the iron before them
    static constexpr int16_t kPosts[] = {-4, 40, 280, 324};
    for (const int x : kPosts) {
        cv.fill((x - 2) * kPx, 31 * kPx, 5 * kPx, 95 * kPx, kIron);
        cv.fill((x < kX ? x + 2 : x - 2) * kPx, 31 * kPx, kPx, 95 * kPx, kEdge);
    }
    cv.fill(0, 62 * kPx, kWidth, 2 * kPx, kIron);

    for (int k = 0; k < 5; ++k) {
        const float at = s.drum + 0.2f * (float)k, turn = at - floorf(at + 0.5f);
        const auto col = [&](float off) {
            return nearest((float)kX + 28.0f * sinf(2.0f * kPi * fminf(fmaxf(turn + off, -0.25f), 0.25f)));
        };
        const int a = col(-0.046f), b = col(0.046f), a1 = col(-0.034f), b1 = col(0.034f);
        if (b > a) cv.fill(a * kPx, 118 * kPx, (b - a) * kPx, 11 * kPx, 0x4a2c3c);
        if (b1 > a1)
            cv.fill(a1 * kPx, 119 * kPx, (b1 - a1) * kPx, 9 * kPx,
                    mix(mix(0xffaa60, 0x3c2234, nearest(255.0f * s.low)), 0x38203a,
                        nearest(255.0f * (0.55f + 0.45f * level))));
    }

    // the lens: prisms over the bull's eyes; DRIVE heats it from the middle of each
    const Sheet lens{gLensRoom.px(), kLensW, kLensH};
    lens.clear();
    const Eye* facing[4];
    int seen = 0;
    for (const Eye& e : eyes)
        if (e.near_ > -0.12f) facing[seen++] = &e;
    float hot[4], glow[kWide + 1];   // [dots]
    for (int i = 0; i < 4; ++i) {
        const float r = fmaxf(62.0f * s.drive + 4.5f - 9.0f * (0.13f + 0.25f * (float)i), 0.0f);
        hot[i] = r * r;
    }
    // a bull's eye's rings, by the square of how far out, in quarters
    constexpr int kRings = 27 * 27 / 4;
    float rings[kRings + 1];
    for (int i = 0; i <= kRings; ++i) {
        const float r = 2.0f * sqrtf((float)i);
        const int step = (int)r % 5;
        rings[i] = (r < 6.0f       ? 3.2f
                        : step < 1 ? -0.5f
                        : step < 3 ? 1.7f
                                   : 1.0f) *
            (1.0f - 0.45f * blur) * fminf(1.2f - r * (1.0f / 38.0f), 1.0f);
    }
    for (int i = 0; i <= kWide; ++i) glow[i] = expf(-(float)(i * i) * (1.0f / 256.0f));
    for (int y = 0; y < kLensH; ++y) {
        const float v = (float)(y + kLensY - kMid) * (1.0f / 38.0f), dy = (float)(y + kLensY - kMid),
                    half = (float)kWide * sqrtf(1.0f - powf(fabsf(v), 3.2f)) * (1.0f - 0.08f * v * v);
        const int wide = (int)half, band = (y + 2) % 5;
        const float base = 1.70f +
            (band == 4       ? -0.6f
                 : band == 0 ? 0.35f
                             : 0.0f),
                    mid = 1.5f * glows * expf(-dy * dy * (1.0f / 484.0f)), per = 1.0f / half, dy2 = dy * dy;
        // the eyes that can be seen in this row, and from where to where each: beyond that none of its rings or its
        // heat
        int near_ = 0;
        struct {
            const Eye* eye;
            int from, to;
        } here[4];
        for (int k = 0; k < seen; ++k) {
            const Eye& e = *facing[k];
            const float ringed = (fmaxf(729.0f, e.rim) - dy2 * 0.96f) / e.across, heats = (hot[0] - dy2) / e.wide,
                        far = fmaxf(ringed, heats);
            if (far <= 0.0f) continue;
            const float reach = sqrtf(far) + 1.0f, mid_ = e.x - (float)kX;
            here[near_++] = {&e, (int)floorf(mid_ - reach), (int)ceilf(mid_ + reach)};
        }
        uint8_t* const row = lens.px + (y + 1) * (kLensW / 2);
        for (int dx = -wide; dx <= wide; ++dx) {
            const int x = kX + dx, far = dx < 0 ? -dx : dx, dots = kFlatDots[(y + kLensY) & 1][x & 1];
            float t = base - 0.55f * per * (float)far - 0.30f * per * (float)dx + mid * glow[far];
            bool heated = false;
            for (int k = 0; k < near_; ++k) {
                if (dx < here[k].from || dx > here[k].to) continue;
                const Eye& e = *here[k].eye;
                const float d = (float)x - e.x, d2 = d * d, out = d2 * e.across + dy2 * 0.96f;
                heated |= d2 * e.wide + dy2 < hot[dots];
                if (out < 729.0f) t = 1.1f + rings[(int)(out * 0.25f)] * e.ring;
                else if (out < e.rim) t = e.hot;
            }
            t = fminf(fmaxf(t, 0.0f), 6.0f);
            const int low = (int)t, tone = low + (t - (float)low > 0.39f + 0.075f * (float)dots),
                      ink = tone < 5 && heated ? HOT + tone : GLASS + (tone < 6 ? tone : 6);
            const int at = dx + kLensW / 2, c = dx == -wide ? BRASS + 2 : dx == wide ? BRASS : ink;
            row[at >> 1] |= (uint8_t)(c << ((at & 1) * 4));   // it was cleared
        }
        for (int k = 0; k < 4; ++k) {   // the brass between two of them
            const float at = 2.0f * kPi * (s.turn + 0.125f + 0.25f * (float)k);
            if (cosf(at) <= 0.0f) continue;
            const float side = sinf(at);
            const int x = nearest(side * half) + kLensW / 2;
            for (int i = -1; i < 1; ++i) lens.put(x + i, y, side < 0.2f ? BRASS + 2 : BRASS + 1);
        }
    }
    lens.show(cv, gLens, kX - kLensW / 2, kLensY);
    if (const int a = alphaOf(1.6f * flash)) {
        const int x = nearest(eyes[faces].x * kPx), y = kMid * kPx, n = nearest(58.0f * flash),
                  up = nearest(20.0f * flash);
        round(cv, x, y, (4.0f + 7.0f * flash) * kPx, (4.0f + 7.0f * flash) * kPx, kWhite, a);
        cv.fill(x - n * kPx, y, 2 * n * kPx, kPx, kWhite, a);
        cv.fill(x, y - up * kPx, kPx, 2 * up * kPx, kWhite, a);
    }

    const Sheet gov{gGovRoom.px(), kGovW, kGovH};
    gov.clear();
    governor(gov, s.rate, s.arms, sqrtf(unit(s.weight)));
    gov.show(cv, gGov, kGovX, kGovY);
    gGov.pal[IRON] = rgb565(kEdge);
    gGov.pal[IRON + 1] = rgb565(0x34284e);
    if (smithy)
        cv.figure(214 * kPx, 126 * kPx, kTiny.w, kTiny.h, *smithy, kTiny.x, kTiny.y, 0, 0, 0,
                  150 + nearest(100.0f * unit(1.5f * flash)));

    // DRIVE: sparks
    const int sparks = nearest(26.0f * s.drive * (0.4f + 0.6f * level));
    for (int k = 0; k < sparks; ++k) {
        const float at = (float)(moves.runMs % 3600000u) * (0.0004f + 0.00004f * (float)(k * 7 % 11)) +
            (float)(k * 37 % 100) * 0.01f,
                    up = at - floorf(at),
                    out = (float)(kWide + 3 + k * 5 % 9) + 6.0f * up + 2.0f * sinf(6.0f * up + (float)k);
        cv.fill(nearest(((float)kX + (k & 1 ? out : -out)) * kPx), nearest((106.0f - 74.0f * up) * kPx), kPx, kPx,
                up < 0.5f ? 0xffc060 : 0xe06840, up > 0.8f ? 128 : 255);
    }
}

}   // namespace gfx::scenes
