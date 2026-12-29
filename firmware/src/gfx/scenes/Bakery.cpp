#include "gfx/scenes/Bakery.h"

#include "app/Theory.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"

namespace gfx::scenes::bakery {
namespace {

// Windows of the cast sheet (tools/art/bakery.py)
constexpr Figure kBaker = {1, 1, 57, 53}, kFern = {172, 54, 27, 27}, kJam = {1, 107, 42, 40}, kBag = {128, 107, 23, 32},
                 kLiftedBag = {230, 54, 23, 32};
constexpr int kBakerX = 41, kBakerY = 45, kCounter = 97, kFernX = 80, kFernY = 116;
enum Pose : uint8_t { Near, Half, Far, Blinks, Push1, Push2, Push3, Ouch };
enum Squeeze : uint8_t { kSqueezes = 4, kHolds = 3, kStill = 7, kLifted = 8 };

constexpr uint32_t kBody = kCream, kLow = 0xd0a898, kShade = 0x946878, kGloss = 0xfffaf0, kBefore = 0x643840;
constexpr uint32_t kJams[2][3] = {{0x7c1c40, 0xc42460, 0xff86a4}, {0x6c1c40, 0x8a2a50, 0x8a2a50}};   // now, before
constexpr int kJamFrom = 5;   // its first in the sheet's palette, which has the baker's skin there
constexpr float kPictureMs = 1000.0f / 30.0f;

// The bar as it is piped, nothing rounded off: screen pixels high, and columns since a sound began
struct Piped {
    const Icing& bar;
    Wave &tall = gWaves.a, &since = gWaves.b;
    int h(int c) const { return tall.y[c]; }
    bool begins(int c) const { return !since.y[c]; }
    bool jam(int c) const { return bar.h[c] == Icing::kTooLoud; }
    explicit Piped(const Icing& b) : bar(b) {
        static_assert(Icing::kCols <= kWaveCols && kUp * kPx < 128);
        gWaves.key = 0;
        int gone = 99;
        for (int c = 0; c < Icing::kCols; ++c) {
            if (bar.begins(c) && gone > 6) gone = 0;
            tall.y[c] = (int8_t)((bar.h[c] * kUp * kPx + Icing::kFull / 2) / Icing::kTooLoud);
            since.y[c] = (int8_t)(gone < 99 ? gone++ : 99);
        }
    }
};

// Columns [from, to) of it, over the cake or lifted with the slice. Rows of the screen
struct Layer {
    int from, to;
    const Slice& s;
    template <class Row>
    void draw(Canvas& cv, uint32_t a, uint32_t b, Row&& row) const {
        if (to <= from) return;
        for (int c = from; c < to; ++c) {
            int lo = 0, hi = 0;
            bool pick = false;
            row(c, lo, hi, pick);
            const int y = lo < hi ? s.over(c) * kPx : 0;
            gColumns.a[c - from] = (int16_t)(lo - y), gColumns.b[c - from] = (int16_t)(hi - y);
            gColumns.pick[c - from] = pick;
        }
        cv.columns(nearest(colX((float)from)), gColumns.a, gColumns.b, gColumns.pick, to - from, a, b, kCol);
    }
};
constexpr int kFootY = (kFoot + 1) * kPx, kThin = 1;   // of a height: thinner is not drawn

void cream(Canvas& cv, const Piped& p, int from, int to, const Slice& s) {
    const Layer l{from, to, s};
    l.draw(cv, kBody, kJams[0][1], [&](int c, int& lo, int& hi, bool& jam) {
        if (p.h(c) > kThin) lo = kFootY - p.h(c), hi = kFootY, jam = p.jam(c);
    });
    l.draw(cv, kLow, kJams[0][0], [&](int c, int& lo, int& hi, bool& jam) {
        if (p.h(c) > kThin) lo = kFootY - p.h(c) * 3 / 10, hi = kFootY + kPx, jam = p.jam(c);
    });
    // its edge, and a cut where a sound began
    l.draw(cv, kGloss, kShade, [&](int c, int& lo, int& hi, bool& cut) {
        const int h = p.h(c), next = c + 1 < to ? p.h(c + 1) : h;
        if (h <= kThin) return;
        cut = c > from && next > 24 && p.begins(c + 1 < to ? c + 1 : c) && !p.begins(c);
        lo = kFootY - h, hi = cut ? kFootY : lo + 2;
    });
}

void before(Canvas& cv, const Piped& p, int from, int to, int nozzle,
            const Slice& s) {   // it sinks as the nozzle comes
    Layer{from, to, s}.draw(cv, kBefore, 0, [&](int c, int& lo, int& hi, bool&) {
        const int ahead = c - nozzle, h = nozzle < 0 || ahead > 14 ? p.h(c) : ahead < 6 ? 0 : p.h(c) * (ahead - 5) / 10;
        if (h > kThin) lo = kFootY - h, hi = kFootY + kPx;
    });
}

// The first column of each jam of a bar, from `c` on; kCols: no more
int nextJam(const Icing& bar, int c) {
    while (c < Icing::kCols && bar.h[c] != Icing::kTooLoud) ++c;
    return c;
}
constexpr int kJamWide = 45;

void jam(Canvas& cv, const Backdrop& cast, int col, float ms, bool old, int up) {
    static Backdrop dressed[2];
    static uint32_t of = 0;
    if (of != cast.hash) {
        of = cast.hash;
        for (int k = 0; k < 2; ++k) {
            dressed[k] = cast;
            dressed[k].hash = cast.hash + 0x9e3779b9u * (uint32_t)(k + 1);
            for (int i = 0; i < 3; ++i) dressed[k].pal[kJamFrom + i] = rgb565(kJams[k][i]);
        }
    }
    const int at = col * kCol / kPx, x = kLeft + 2 + (at < 6 ? 6 : at > 172 ? 172 : at);
    const int frame = old || ms > 230.0f ? 2 : ms > 60.0f ? 1 : 0;
    cv.figure((x - 19) * kPx, (86 - up) * kPx, kJam.w, kJam.h, dressed[old], kJam.x + frame * kJam.w, kJam.y, 0, 0);
    // its drips run down the front, and stop there
    constexpr struct {
        int8_t x, wide, late, far;
    } kDrips[] = {{-2, 3, 3, 11}, {4, 2, 7, 7}};
    for (const auto& d : kDrips) {
        const float t = ms / kPictureMs - (float)d.late;
        const int far = old ? d.far : (int)fminf((float)d.far, t < 4.0f ? 2.0f * t : 8.0f + 0.6f * (t - 4.0f));
        if (far < 3) continue;
        const int y = kFoot + far - up, x0 = x + d.x;
        art(cv, x0, kFoot - up, x0 + d.wide, y, kJams[old][1]);
        art(cv, x0 - 1, y - 2, x0 + d.wide + 1, y + 1, kJams[old][1]);
        if (d.wide > 2) {
            art(cv, x0 + d.wide, kFoot + 1 - up, x0 + d.wide + 1, y - 1, kJams[old][0]);
            if (!old) art(cv, x0, y - 1, x0 + 1, y, kJams[old][2]);
        }
    }
}

// ms since the newest jam of this bar burst, long ago without one
float jamAge(const Bench& b, float stepMs) {
    float at = -1e6f;
    const float now = b.step() * (float)Icing::kStep;
    for (int c = nextJam(b.icing(0), 0); c < Icing::kCols && (float)c <= now; c = nextJam(b.icing(0), c + kJamWide))
        at = (float)c;
    return b.replays() ? 1e6f : (now - at) * stepMs * (1.0f / (float)Icing::kStep);
}
constexpr float kLeast = 0.03f;   // of level(): softer, and the bag is shut

void disc(Canvas& cv, int x, int y, float r, uint32_t c) {
    for (int dy = -(int)r; dy <= (int)r; ++dy) {
        const int half = (int)sqrtf(r * r - (float)(dy * dy));
        art(cv, x - half, y + dy, x + half + 1, y + dy + 1, c);
    }
}
}   // namespace

void lifted(Canvas& cv, const Backdrop& room, const Slice& s, uint32_t lane) {
    constexpr int kTop = 87, kEnd = 133;
    const int x0 = kLeft + s.from * kCol / kPx, wide = (s.to - s.from) * kCol / kPx;
    if (s.up > 0) {
        cv.picture(x0 * kPx, (kTop + 2 - s.up) * kPx, wide, kEnd - kTop - 2, room, x0, kTop + 2, Canvas::kPageArt);
        art(cv, x0, kTop + 2 - s.up, x0 + wide, kTop + 3 - s.up, mix(lane, 0xffffff, 190));
    }
    art(cv, x0, kEnd - s.up - (s.up ? 0 : 2), x0 + wide, kEnd, lane);   // the cut under it
}

void icing(Canvas& cv, const Backdrop* cast, const Bench& b, float stepMs, const Slice& s) {
    constexpr float kDullsMs = 270.0f;
    const Icing &now = b.icing(0), &last = b.icing(1);
    const bool whole = b.replays(), silent = !now.most();
    const int nozzle = whole ? Icing::kCols - 1 : (int)(b.step() * (float)Icing::kStep);
    if (!whole && last.most()) {
        const Piped p(last);
        // it dulls from the left when its bar is over
        const float dulls = fminf(kDullsMs, stepMs * 8.0f);
        const int dull = silent || b.sinceLine() >= dulls ? Icing::kCols
                                                          : (int)(b.sinceLine() / dulls * (float)Icing::kCols),
                  from = silent ? 0 : nozzle + 1;
        before(cv, p, from, dull, silent ? -1 : nozzle, s);
        if (dull < Icing::kCols) cream(cv, p, dull > nozzle + 14 ? dull : nozzle + 14, Icing::kCols, s);
        for (int c = nextJam(last, from ? from + 18 : 0); cast && c < Icing::kCols; c = nextJam(last, c + kJamWide))
            jam(cv, *cast, c, 0.0f, true, s.over(c));
    }
    if (silent) return;
    const Piped p(now);
    cream(cv, p, 0, nozzle + 1, s);
    // a step that is loud enough lights the cake's edge
    for (int q = 0; q < Bench::kPlaces && q * Icing::kStep <= nozzle; ++q) {
        int most = 0;
        bool bad = false;
        for (int c = q * Icing::kStep; c < (q + 1) * Icing::kStep && c <= nozzle; ++c)
            most = p.h(c) > most ? p.h(c) : most, bad = bad || p.jam(c);
        if (most < (int)(kGood * (float)(kUp * kPx))) continue;
        const int x = kLeft + q * kApart, up = s.over(q * Icing::kStep), x1 = x - 8 + q / 4;
        art(cv, x, 119 - up, x + kApart - 1, 121 - up, bad ? kJams[0][1] : kGold);
        art(cv, x1, 89 - up, x1 + kApart - 1, 90 - up, bad ? kJams[0][1] : kGold);
    }
    const float colMs = stepMs * (1.0f / (float)Icing::kStep);
    for (int c = nextJam(now, 0); cast && c <= nozzle; c = nextJam(now, c + kJamWide))
        jam(cv, *cast, c, whole ? 1e4f : (b.step() * (float)Icing::kStep - (float)c) * colMs, false, s.over(c));
}

void knife(Canvas& cv, float col, const Knife& k) {
    // the blade from its point up: how far its edge is from its back
    static constexpr uint8_t kWide[] = {1, 2, 3, 4, 5, 6, 6, 7, 7, 8};
    constexpr int kBlade = 19, kHandle = 11, kMost = kWide[sizeof kWide - 1];
    constexpr uint32_t kSteel = 0xb4bccc, kBack = 0x7c849c, kEdge = 0xf8fcff;
    const int x = nearest(colX(col)), cake = 88 - k.up, side = 88 - k.beside, point = cake + k.deep,
              heel = point - kBlade;
    // from its back toward its edge, which goes first
    const auto box = [&](int from, int to, int y0, int y1, uint32_t c) {
        if (y1 > y0) cv.fill(k.back ? x - to * kPx : x + from * kPx, y0 * kPx, (to - from) * kPx, (y1 - y0) * kPx, c);
    };
    const auto wide = [&](int y) {
        const int i = point - 1 - y;
        return i < (int)sizeof kWide ? (int)kWide[i] : kMost;
    };
    const int shown = point < side ? point : side;
    if (k.deep > 0) box(-1, 0, cake, 117 - k.up, kDark), box(0, 1, cake, 117 - k.up, k.c);
    box(-1, kMost + 1, heel - 1, heel, kDark);
    for (int y = heel; y < shown; ++y) box(-1, wide(y) + 1, y, y + 1, kDark);
    if (point < side) box(-1, 2, point, point + 1, kDark);
    for (int y = heel; y < shown; ++y) {
        const int w = wide(y);
        box(0, w, y, y + 1, kSteel);
        if (w > 2) box(0, 1, y, y + 1, kBack);
        box(w - 1, w, y, y + 1, kEdge);
    }
    box(-1, 6, heel - kHandle - 1, heel, kDark);
    box(0, 5, heel - kHandle, heel - 2, k.c), box(0, 5, heel - 2, heel, kGold);
    box(1, 2, heel - kHandle, heel - 3, mix(k.c, 0xffffff, 110));
}

static void oneBag(Canvas& cv, const Backdrop& cast, float col, int frame, int up, const Bag& b) {
    const int x = nearest(colX(col));   // its middle, on the screen's own pixels
    if (x < -14 * kPx || x > kWidth + 14 * kPx) return;
    const auto box = [&](int x0, int y0, int x1, int y1, uint32_t c) {
        cv.fill(x + x0 * kPx, y0 * kPx, (x1 - x0) * kPx, (y1 - y0) * kPx, c);
    };
    const Figure f = frame == kLifted ? kLiftedBag : Figure{(int16_t)(kBag.x + frame * kBag.w), kBag.y, kBag.w, kBag.h};
    const int lift = frame == kLifted ? 4 : up, y = 64 - (frame == kLifted ? 0 : up);
    constexpr int kFlat = 4, kSeam = 11;   // the empty half is that much narrower
    if (!b.side) cv.figure(x - kSeam * kPx, y * kPx, f.w, f.h, cast, f.x, f.y, 0, 0);
    else {
        const int left = b.side > 0 ? kSeam - kFlat : kSeam, right = b.side > 0 ? kSeam : kSeam + kFlat;
        cv.figure(x - left * kPx, y * kPx, left, f.h, cast, f.x, f.y, 0, 0);
        cv.figure(x, y * kPx, f.w - right, f.h, cast, f.x + right, f.y, 0, 0);
    }
    box(-4, 59, 5, 61, kGold), box(-4, 57, -2, 63, kBrown), box(3, 57, 5, 63, kBrown), box(0, 61, 1, 65, kGold);
    box(-3, 69, 4, 70, b.c ? b.c : kBrass);
    if (b.c) box(-6, 75, 6, 79, b.c), box(3, 75, 6, 79, mix(b.c, kDark, 170));
    const int half = 1 + nearest(2.0f * b.open), tip = 95 - lift;
    box(-half - 1, tip, half + 2, tip + 3, kGold), box(-half, tip + 3, half + 1, tip + 6, kBrass);
    box(-half, tip, 1 - half, tip + 5, kGloss);
}

void bag(Canvas& cv, const Backdrop& cast, const Bench& bench, float stepMs, const Bag& b) {
    const float col = bench.step() * (float)Icing::kStep, v = Icing::level(bench.level()), jams = jamAge(bench, stepMs);
    const bool shut = v < kLeast || !bench.goes();
    const int age = (int)(bench.sinceHit() / kPictureMs);
    if (!shut) {   // a thin thread of it, onto what lies there
        const int x = nearest(colX(col)), y = kFootY - nearest(v * (float)(kUp * kPx)), top = 98 * kPx;
        if (y > top) cv.fill(x - kPx, top, 2 * kPx, y - top, jams < 60.0f ? kJams[0][1] : kBody);
    }
    const int frame = shut ? kLifted
        : age < kSqueezes  ? age
        : v > 0.3f         ? kSqueezes + (int)(bench.sinceHit() * (1.0f / 130.0f)) % kHolds
                           : kStill,
              up = jams < 66.0f ? 3
        : jams < 100.0f         ? 1
                                : 0;
    // two of them, a bar apart: the next comes from the baker's hand as this one leaves
    constexpr float kBar = (float)Icing::kCols;
    if (bench.goes() && col > kBar - 48.0f) oneBag(cv, cast, col - kBar, kLifted, 0, b);
    if (bench.goes() && col < 21.0f && bench.icing(1).most()) oneBag(cv, cast, col + kBar, kLifted, 0, b);
    oneBag(cv, cast, col, frame, up, b);
}

void people(Canvas& cv, const Backdrop& cast, const Bench& b, float stepMs, const Moves& m) {
    const float col = b.step() * (float)Icing::kStep, colMs = stepMs * (1.0f / (float)Icing::kStep),
                left = ((float)Icing::kCols - col) * colMs, jams = jamAge(b, stepMs),
                quick = fminf(1.0f, stepMs * 16.0f / 1000.0f);   // at a fast tempo they push faster
    const bool goes = b.goes() && !b.replays();
    Pose pose = m.running && m.runMs % 3300 < 130 ? Blinks : Half;
    if (goes) {
        if (left < 70.0f * quick || (b.sinceLine() < 60.0f * quick)) pose = Push2;
        else if (left < 200.0f * quick) pose = Push1;
        else if (left < 320.0f * quick || b.sinceLine() < 160.0f * quick) pose = Push3;
        else if (jams > 60.0f && jams < 400.0f) pose = Ouch;
        else if (pose != Blinks)
            pose = col < (float)Icing::kCols / 3.0f ? Near : col < (float)Icing::kCols / 1.5f ? Half : Far;
    }
    constexpr int kHat = 24, kInRow = 5;   // rows of it, poses in a row of the sheet
    const int sx = kBaker.x + kBaker.w * (pose % kInRow), sy = kBaker.y + kBaker.h * (pose / kInRow),
              hop = pose == Ouch && jams < 130.0f ? 2 : 0, tall = kCounter - kBakerY;
    cv.figure(kBakerX * kPx, (kBakerY + kHat) * kPx, kBaker.w - 1, tall - kHat, cast, sx, sy + kHat, 0, 0);
    cv.figure(kBakerX * kPx, (kBakerY - hop) * kPx, kBaker.w - 1, kHat, cast, sx, sy, 0, 0);
    const bool up = goes && jams > 160.0f && ((jams < 730.0f) || (jams > 900.0f && jams < 1200.0f));
    cv.figure(kFernX * kPx, kFernY * kPx, kFern.w - 1, kFern.h - 1, cast, kFern.x + up * kFern.w, kFern.y, 0, 0);
}

void scale(Canvas& cv, const Tuner& t, bool words) {
    constexpr int kX = 52, kY = 121, kFace = 15, kWord = 414, kTall = 24;   // kWord, kTall: of the screen
    constexpr float kTurn = 1.3f * 3.1415927f / 180.0f;   // a cent's
    constexpr uint32_t kInk = 0x3a2440, kGreen = 0x3a8a3c, kFlour = 0xf0e4c8, kLime = 0xe4f0c0;
    const bool shows = t.steady(), good = shows && t.inTune();
    disc(cv, kX, kY, (float)kFace, good ? kLime : kFlour);
    const auto line = [&](float cents, int from, int to, int wide, uint32_t c) {
        const float x = sinf(cents * kTurn), y = cosf(cents * kTurn);
        for (int i = from; i <= to; ++i) {
            const int px = kX + nearest((float)i * x), py = kY - nearest((float)i * y);
            art(cv, px, py, px + (y > fabsf(x) ? wide : 1), py + (y > fabsf(x) ? 1 : wide), c);
        }
    };
    for (int c = -50; c <= 50; c += 25) line((float)c, c ? 12 : 10, 13, c ? 1 : 2, c ? 0x8c6c58 : kGreen);
    line(t.needle(), 0, 12, 2, good ? kGreen : 0xc8402c);
    art(cv, kX - 1, kY - 1, kX + 3, kY + 2, kInk);
    if (!shows) return;
    app::Str<8> note;
    note.add(app::kNoteNames[t.note() % 12]).num(t.note() / 12 - 1);
    cv.text(fonts::kDisplay700_22, kX * kPx + 2, kY * kPx + 13, note.c_str(), kInk, Align::Center);
    if (!words) return;
    app::Str<12> word;
    if (good) word.add("IN TUNE");
    else word.num(t.cents() < 0 ? -t.cents() : t.cents()).add(t.cents() < 0 ? " FLAT" : " SHARP");
    const int wide = Canvas::measure(fonts::kDisplay600_16, word.c_str()) + 22;
    cv.fill(kX * kPx + 2 - wide / 2, kWord, wide, kTall, 0x0c0e18, 255, kTall / 2);
    cv.text(fonts::kDisplay600_16, kX * kPx + 2, kWord + 4, word.c_str(), good ? 0x96d282 : kCream, Align::Center);
}

void threshold(Canvas& cv, float level) {
    const int y = kFootY - nearest(level * (float)(kUp * kPx));
    for (int k = 0; k < 2; ++k) {
        for (int c = 0; c < Icing::kCols; ++c) {
            const bool on = c % 12 < 8;
            gColumns.a[c] = (int16_t)(y + k * kCol), gColumns.b[c] = (int16_t)(y + (k + on) * kCol);
            gColumns.pick[c] = 0;
        }
        cv.columns(kLeft * kPx, gColumns.a, gColumns.b, gColumns.pick, Icing::kCols, k ? kDark : kGloss, 0, kCol);
    }
}

void window(Canvas& cv, const Shelf& on, const Trays& t) {
    constexpr int kX = 151, kWide = 137, kBase = 54, kHigh = 8, kMostUp = 6;
    if (t.all <= 0) return;
    const int each = kWide / t.all < 36 ? kWide / t.all : 36, wide = each - 3 < 29 ? each - 3 : 29;
    for (int k = 0; k < t.all; ++k) {
        const int i = t.first + k, x = kX + each * k, y = kBase - kHigh;
        const bool counts = i >= t.from && i < t.from + t.n, sounds = i == t.sounding;
        art(cv, x - 1, kBase, x + wide + 1, kBase + 2, sounds ? kGloss : counts ? kBrass : kBrown);
        const int full = i < on.count() ? on.filled(i) * wide / Icing::kCols : 0;
        if (full < wide) {   // a bar still to come
            art(cv, x + full, y + 1, x + wide, y + 2, 0x8a5c60);
            art(cv, x + wide - 1, y + 1, x + wide, kBase, 0x8a5c60);
            if (!full) art(cv, x, y + 1, x + 1, kBase, 0x8a5c60);
        }
        if (full > 0) {
            art(cv, x, y, x + full, y + 4, kChocolate);
            art(cv, x, y + 4, x + full, kBase, counts ? kSponge : 0x8a4a2c);
            int worst = -1;
            for (int c = 0; c < full; ++c) {
                int most = 0;
                for (int j = c * Icing::kCols / wide; j < (c + 1) * Icing::kCols / wide; ++j)
                    most = on[i].h[j] > most ? on[i].h[j] : most;
                if (most == Icing::kTooLoud && worst < 0) worst = c;
                const int h = most > 8 ? 1 + most * kMostUp / 256 : 0;
                gColumns.a[c] = (int16_t)((y - h) * kPx), gColumns.b[c] = (int16_t)((y + (h > 0)) * kPx);
                gColumns.pick[c] = 0;
            }
            cv.columns(x * kPx, gColumns.a, gColumns.b, gColumns.pick, full, counts ? kCream : kShade, 0, kPx);
            if (worst >= 0) {
                const int at = x + (worst < wide - 4 ? worst : wide - 4);
                art(cv, at - 1, y - 5, at + 4, y, kJams[0][1]), art(cv, at, y, at + 2, y + 4, kJams[0][1]);
                art(cv, at, y - 4, at + 1, y - 3, kJams[0][2]);
            }
        }
        // a glass dome drops on what is kept, one after the other
        const float ms = t.kept - 130.0f * (float)(i - t.from);
        if (!counts || t.kept < 0.0f || ms < 0.0f) continue;
        const int drop = ms < 130.0f ? nearest(-14.0f * (1.0f - ms / 130.0f)) : ms < 165.0f ? 1 : 0, top = 37 + drop;
        art(cv, x + 3, top, x + wide - 3, top + 1, kGold), art(cv, x + 1, top + 1, x + 3, top + 3, kGold);
        art(cv, x + wide - 3, top + 1, x + wide - 1, top + 3, kGold);
        art(cv, x - 1, top + 3, x, kBase, kGold), art(cv, x + wide, top + 3, x + wide + 1, kBase, kGold);
        art(cv, x + wide / 2 - 1, top - 2, x + wide / 2 + 2, top, kGold);
    }
}

void lamp(Canvas& cv, Lamp l, float part) {
    constexpr int kX = 304, kY = 43, kBoard = 135, kX0 = 106, kX1 = 316;
    disc(cv, kX, kY, 7.0f, kBrown);
    disc(cv, kX, kY, 5.2f, l == Records ? kRed : l == Waits ? kGold : l == Asks ? kCream : kDark);
    if (l == Waits || l == Asks) disc(cv, kX, kY, 3.0f, kDark);
    if (l == Records) art(cv, kX - 2, kY - 3, kX + 1, kY - 1, kGloss);
    if (l == Records || l == Asks) art(cv, kX0, kBoard, kX1, kBoard + 2, l == Asks ? kCream : kRed);
    if (l == Waits) art(cv, kX0, kBoard, kLeft + nearest(part * (float)Icing::kCols), kBoard + 2, kGold);
}

void hatch(Canvas& cv, bool open) {   // MONITOR's shutter
    constexpr int kX = 127, kY = 34, kX1 = 139, kY1 = 56;
    art(cv, kX - 1, kY - 1, kX1 + 1, kY1 + 1, kBrown);
    art(cv, kX, kY, kX1, kY1, open ? 0xffd890 : kDark);
    if (open) {
        art(cv, kX, kY, kX1, kY + 4, kBrass);
        art(cv, kX + 2, kY + 12, kX1 - 2, kY1, kBrass);
    } else
        for (int y = kY + 1; y < kY1; y += 3) art(cv, kX, y, kX1, y + 2, 0x8a5c60);
}

void timer(Canvas& cv, int quarters) {   // AUTO STOP's: how long the silence, by quarters
    constexpr int kX = 304, kY = 71, kFace = 4;
    disc(cv, kX, kY, 6.2f, kBrown);
    disc(cv, kX, kY, 5.2f, kCream);
    for (int q = 0; q < quarters; ++q)   // from the top round to the right
        for (int i = 0; i <= kFace; ++i) {
            const int far = (int)sqrtf(20.0f - (float)(i * i)), y = q == 0 || q == 3 ? kY - i : kY + i;
            if (q < 2) art(cv, kX, y, kX + far + 1, y + 1, kRed);
            else art(cv, kX - far, y, kX + 1, y + 1, kRed);
        }
    art(cv, kX, kY - 4, kX + 1, kY + 1, kDark);
}

void cloth(Canvas& cv, uint32_t lane, const uint32_t lanes[3], float three) {
    constexpr int kX0 = 106, kX1 = 316, kY = 137, kEnd = 141, kEach = (kX1 - kX0) / 3;
    art(cv, kX0, kY, kX1, kEnd, lane);
    art(cv, kX0, kY, kX1, kY + 1, mix(lane, 0xffffff, 190));
    if (three <= 0.0f) return;
    for (int b = 0; b < 3; ++b) {
        const int x = kX0 + kEach * b, to = x + nearest((float)kEach * soft(three * 1.6f - 0.3f * (float)b));
        art(cv, x, kY, to, kEnd, lanes[b]);
        art(cv, x, kY, to, kY + 1, mix(lanes[b], 0xffffff, 190));
        if (b && to > x) art(cv, x - 1, kY, x + 1, kEnd, kDark);
    }
}

}   // namespace gfx::scenes::bakery
