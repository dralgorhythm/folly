// Pawnshop's face: a shop window at dusk, three shelves, across them the bar. What you play leaves a light on its shelf
// where in the bar it was. On the last beat the broker looks at what he buys, and on the bar line it stands where the
// light did. Tickets on a shelf's edge: where in the bar its things come back. Coins: what a shelf owes. The
// sand-glass: the term. When it has run through, all is lit for its stroke and the shutter comes down for the silence.
// Tags: what he still buys in this bar. Keys: SHELVES. The abacus: RATE. (Backdrop and cast: tools/art/pawnshop.py.)
#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Pets.h"
#include "worlds/Mine.h"
#include "worlds/Pawnshop.h"

namespace worlds {
namespace pawnshop {
namespace {

constexpr int kPx = gfx::Canvas::kPageArt;
constexpr int kStep = cap::kTicksPerStep, kBeat = (int)kTicksPerBeat, kBar = (int)kTicksPerBar;
constexpr int kDecide = 12;   // the step he buys on
constexpr int kSteps = cap::kStepsPerBar;

// Art pixels, as painted. By shelf, the low one first
constexpr int kLeft = 30, kRight = 238, kShelf[kRows] = {138, 102, 66}, kTop[kRows] = {106, 70, 36};
constexpr int kFirst = 43, kApartQ8 = 3085, kHatch = 254, kCounter = 122, kFloor = 141, kShutterTop = 35;
constexpr int kPost = 240, kKeys = 23, kBeads = 274, kCoins = 291, kOnCounter = 266;

// Windows of the cast sheet
constexpr int kGoods = 14, kGoodsWide = 22, kGoodsMiddle = 11, kFeet = 30, kOfRow[kRows] = {4, 5, 5};
constexpr gfx::Figure kGood = {0, 1, kGoodsWide, 32};   // lit: a row further down
constexpr int kLitDown = 33;
enum Pose : uint8_t { kFair, kBlink, kListens, kListensBlink, kBuying, kCounting, kLeans };
constexpr gfx::Figure kBroker = {1, 67, 58, 54};
constexpr int kBrokerY = 76, kStraightens = 7, kPosesARow = 5;
constexpr gfx::Figure kGlass = {130, 125, 12, 30}, kGlassLies = {150, 125, 14, 12}, kTag = {170, 125, 6, 9},
                      kTicket = {180, 125, 5, 6}, kTicketLit = {190, 125, 5, 6}, kKey = {200, 125, 3, 7},
                      kTiny = {210, 125, 38, 16}, kTail = {250, 125, 17, 26};
enum Tail : uint8_t { kBack, kHangs, kHalfway, kOut };

constexpr uint32_t kWall = 0x38223c, kLampRose = 0x8a5050, kLampEdge = 0xfff8dc, kShade = 0x945838, kBrass = 0xd09050,
                   kGold = 0xffd890, kPaleGold = 0xfff0b0, kSlat = 0x16424e, kSlatDark = 0x0f2c3a, kSlatLit = 0x20606a,
                   kHook = 0x44507c, kUnder = 0x241830, kSand = 0xf0c868, kSandDown = 0xd89848;
constexpr int kGlows = 40, kWide = 26, kFades = 16, kRises = 10, kSinks = kStep,
              kListensFor = 5;   // ticks; the last in steps

int placeX(int step) { return kFirst + (step * kApartQ8 >> 8); }
void block(gfx::Canvas& c, int x, int y, int w, int h, uint32_t col) {
    c.fill(x * kPx, y * kPx, w * kPx, h * kPx, col);
}
void figure(gfx::Canvas& c, const FaceIn& in, const gfx::Figure& f, int x, int y) {
    c.figure(x * kPx, y * kPx, f.w, f.h, *in.cast, f.x, f.y, 0, 0);
}
gfx::Figure good(int row, int kind, bool lit) {
    int n = kind % kOfRow[row];
    for (int r = 0; r < row; ++r) n += kOfRow[r];
    gfx::Figure f = kGood;
    f.x = (int16_t)(kGoodsWide * n);
    if (lit) f.y = (int16_t)(f.y + kLitDown);
    return f;
}

// the lamp over place x, in flat steps down to the shelf
void cone(gfx::Canvas& c, int row, int x, uint32_t col, bool wide) {
    const int top = kTop[row] + 1, drop = wide ? 3 : 4;   // rows to one more art pixel each side
    for (int y = top, half = 5; y < kShelf[row]; y += drop, ++half) {
        const int x0 = x - half > kLeft + 2 ? x - half : kLeft + 2,
                  x1 = x + half + 1 < kRight - 2 ? x + half + 1 : kRight - 2;
        block(c, x0, y, x1 - x0, y + drop < kShelf[row] ? drop : kShelf[row] - y, col);
    }
    block(c, x - 5, kTop[row], 11, 1, kLampEdge);
}

// `lit`: ticks since the shelf's last sound. A lamp goes out in flat steps; one that comes back is dimmer than the hit
// at home
uint32_t lampOf(uint32_t lane, int lit, bool home) {
    const int out = lit <= kGlows - kFades ? 0 : 1 + 3 * (lit - (kGlows - kFades)) / kFades;
    return gfx::mix(kWall, lane, (lane == kLampRose ? 0 : 120) + (home ? 0 : 25) + out * (home ? 40 : 28));
}

void shelf(gfx::Canvas& c, const FaceIn& in, const State& s, int r, int lit, int shelves, int now) {
    const int from = kOnRow - room(shelves, r), y = kShelf[r];
    const uint32_t own = in.lane[r] ? in.lane[r] : in.lane[kAll], lane = own ? own : kLampRose;
    const bool stroke = s.called && lit < kGlows;
    const auto shines = [&](int i) {
        return stroke || (lit < kGlows && i == s.which[r] % kOnRow) ||
            (s.fresh >> r & 1 && i == kOnRow - 1 && now < kGlows);
    };
    for (int i = from; i < kOnRow; ++i)
        if (s.on[r][i].name && shines(i)) {
            const int at = s.on[r][i].step(), since = lit < kGlows ? lit : now;
            const bool home = stroke || lit >= kGlows || ((now - since + 2 * kBar) / kStep & (kSteps - 1)) == at;
            cone(c, r, placeX(at), lampOf(lane, since, home), home && lit < kWide);
        }
    uint16_t back = 0;
    bool owing = false;
    for (int i = from; i < kOnRow; ++i) {
        if (!s.on[r][i].name) continue;
        const int n = strikes(s, r, i) <= kSteps ? strikes(s, r, i) : kSteps;
        owing |= n > 1;
        for (int q = 0; q < kSteps; ++q)
            if (falls(n, q)) back = (uint16_t)(back | 1 << ((s.on[r][i].step() + q) & (kSteps - 1)));
    }
    for (int i = from; i < kOnRow; ++i) {
        const Thing& t = s.on[r][i];
        if (!t.name) continue;
        const int x = placeX(t.step());
        if (shines(i) && (lit < kGlows ? lit : now) < kWide) block(c, x - 8, y, 17, 1, kLampEdge);
        figure(c, in, good(r, t.kind, shines(i)), x - kGoodsMiddle, y - kFeet);
    }
    const int step = now / kStep, hot = in.plays && lit < kStep ? step : -1;
    if (owing && !s.called)
        for (int q = 0; q < kSteps; ++q)
            if (back >> q & 1) figure(c, in, q == hot ? kTicketLit : kTicket, placeX(q) - 2, y);
}

void sandGlass(gfx::Canvas& c, const FaceIn& in, int stop, int age, int now, bool runs) {
    constexpr int kTopY = 58, kMiddle = kPost + 6, kDeep = 11;   // a bulb's rows
    static constexpr uint8_t kFull[] = {4, 6, 9, kDeep};
    const int term = termBars(stop);
    if (!term) {
        figure(c, in, kGlassLies, kPost - 1, 71);
        block(c, kPost + 2, 80, 8, 1, kSand);
        return;
    }
    figure(c, in, kGlass, kPost, kTopY);
    const int whole = term * kBar, gone = age * kBar + (runs ? now : 0), full = kFull[stop],
              up = gone >= whole ? 0 : (full * (whole - gone) + whole - 1) / whole;
    const auto half = [](int row) { return 4 - row * 5 / 13; };   // `row` from the wide end
    for (int i = kDeep - up; i < kDeep; ++i)
        if (half(i) > 0) block(c, kMiddle - half(i), kTopY + 2 + i, 2 * half(i), 1, kSand);
    for (int i = 0; i < full - up; ++i)
        if (half(i) > 0) block(c, kMiddle - half(i), kTopY + 27 - i, 2 * half(i), 1, kSandDown);
    if (runs && up) block(c, kMiddle, kTopY + 13, 1, 15, kSand);
}

// a night-light for a hit he has heard
void flame(gfx::Canvas& c, int x, int y, uint32_t col) {
    static constexpr uint8_t kHalf[] = {0, 1, 2, 1};
    constexpr int kTall = sizeof(kHalf);
    for (int i = 0; i < kTall; ++i) block(c, x - kHalf[i], y - 2 - kTall + i, 2 * kHalf[i] + 1, 1, col);
    block(c, x, y - 4, 1, 2, kLampEdge);
    block(c, x - 2, y - 2, 5, 2, kShade);
}

// Tiny, asleep on the kerb: his tail flicks on the beat, and the shutter's bang wakes him
void tiny(gfx::Canvas& c, const FaceIn& in, bool bang, int now) {
    constexpr int kX = 250, kY = 128, kAhead = 11;   // ticks: it is out as the beat falls
    const int u = (now + kAhead) % kBeat;
    const Tail is = !in.plays ? kHangs : u < 5 ? kHalfway : u < 22 ? kOut : u < 32 ? kHalfway : u < 48 ? kBack : kHangs;
    gfx::Figure him = kTiny, tail = kTail;
    if (bang) him.y = (int16_t)(him.y + him.h + 1);
    tail.x = (int16_t)(tail.x + tail.w * is);
    figure(c, in, him, kX, kY);
    figure(c, in, tail, kX + 31, kY + 6);
}

void shutter(gfx::Canvas& c, int down) {   // art pixels. Its slats stay where they are: only the foot costs tiles
    const int x = kLeft + 2, w = kRight - kLeft - 4, foot = kShutterTop + down;
    block(c, x, kShutterTop, w, down, kSlat);
    for (int y = kShutterTop + 3; y + 1 < foot; y += 5) {
        block(c, x, y, w, 1, kSlatDark);
        block(c, x, y + 1, w, 1, kSlatLit);
    }
    if (down < 4) return;
    block(c, x, foot - 3, w, 1, kBrass);
    block(c, x, foot - 2, w, 2, kShade);
    block(c, 130, foot - 2, 8, 3, kGold);
}

}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    const State& s = *static_cast<const State*>(in.st);
    for (int r = 0; r < kRows; ++r)
        if (in.channel == r || in.channel == kAll)   // the shelf the lane hears
        {
            block(c, kLeft + 2, kShelf[r] + 1, kRight - kLeft - 4, 2, mineIn(in));
            block(c, kLeft + 2, kShelf[r] + 3, kRight - kLeft - 4, 1, kUnder);   // a lane may be as brown as the wood
        }
    if (!in.cast) return;
    const int now = (int)(in.now % (Tick)kBar), step = now / kStep, rest = in.plays ? 0 : in.rest;
    const int shelves = stopAt(kShelves, in.knobs[kShelves]) + 1, buys = stopAt(kBuys, in.knobs[kBuys]),
              rate = stopAt(kRate, in.knobs[kRate]), term = stopAt(kTerm, in.knobs[kTerm]);

    for (int i = 0; i < stopsOf(kRate) - 1; ++i) {   // the beads that went across stand on the left
        const int x = kBeads + 4 * i + (i < rate ? 0 : 4);
        block(c, x, 49, 3, 5, kBrass);
        block(c, x, 49, 3, 1, kGold);
        block(c, x, 53, 3, 1, kShade);
    }
    for (int r = 0; r < kRows; ++r) {
        const int lit = s.rung[r] > 2 ? kGlows : s.rung[r] * kStep + now % kStep + rest;
        for (int q = 0; q < kSteps && in.plays; ++q)
            if (s.yours[r] >> q & 1) flame(c, placeX(q), kShelf[r], in.hears ? in.hears : kBrass);
        shelf(c, in, s, r, lit, shelves, now + rest);
        if (in.plays) {   // now, across every shelf; it glides, on whole screen pixels
            const int x = kFirst * kPx + now * (15 * kApartQ8 >> 8) * kPx / (15 * kStep), end = (kRight - 2) * kPx;
            const int x0 = x - 6 * kPx > (kLeft + 2) * kPx ? x - 6 * kPx : (kLeft + 2) * kPx,
                      x1 = x + 6 * kPx < end ? x + 6 * kPx : end;
            if (x1 > x0) c.fill(x0, (kShelf[r] + 1) * kPx, x1 - x0, 2 * kPx, kLampEdge);
        }
        for (int i = 0; i < kOnRow; ++i) {
            const int y = kShelf[r] - 25 + 9 * i;
            block(c, kKeys + 1, y - 1, 1, 1, kHook);
            if (i < room(shelves, r)) figure(c, in, kKey, kKeys, y);
        }
    }

    tiny(c, in, s.called && now >= 2 * kBeat && now < 3 * kBeat + kBeat / 2, now);

    // what lies on the counter: up one after the other, down in the bar's last step
    int bought = 0;
    for (int r = 0; r < kRows; ++r) bought += s.bought[r].name != 0;
    const bool buying = bought && step >= kDecide && rest < kSinks;
    Pose pose = kFair;
    const bool blinks = in.plays ? in.now % 700 < 16 : in.pets && in.pets->turn(0, 2) < 160;
    if (buying) pose = kBuying;
    else if (!in.plays) pose = in.pets && in.pets->turn(1, 2) < 1900 ? kCounting : blinks ? kBlink : kFair;
    else if (s.called) pose = now < kBeat ? kLeans : kFair;
    else if (s.since < kListensFor) pose = blinks ? kListensBlink : kListens;
    else if (termBars(term) && s.age && 4 * s.age >= 3 * termBars(term)) pose = kLeans;
    else if (blinks) pose = kBlink;
    gfx::Figure him = kBroker;
    him.x = (int16_t)(him.x + (kBroker.w + 1) * (pose % kPosesARow));
    him.y = (int16_t)(him.y + (kBroker.h + 1) * (pose / kPosesARow));
    const int up = buying ? now + rest - kDecide * kStep : 0, left = kBar - now - rest;
    const int tall = up < left ? up / 2 : left / 2;
    const int y = kBrokerY - (tall < kStraightens ? (tall > 0 ? tall : 0) : kStraightens) +
        ((in.now + kBeat / 2) / (2 * kBeat) & 1);   // off the beat, where the rest moves
    him.h = (int16_t)(kCounter - y < kBroker.h ? kCounter - y : kBroker.h);
    figure(c, in, him, kHatch, y);
    for (int r = 0; r < kRows; ++r) {   // what they owe, each shelf's dearest
        int n = 0;
        for (int i = kOnRow - room(shelves, r); i < kOnRow; ++i)
            if (s.on[r][i].name && strikes(s, r, i) > n) n = s.called ? 1 : strikes(s, r, i);
        if (!n) continue;
        const int high = (5 * (n <= kSteps ? n : kSteps) + 6) / 4, x = kCoins + 7 * r;
        block(c, x, kCounter - high, 6, high, kGold);
        for (int k = 1; k < high; k += 2) block(c, x, kCounter - 1 - k, 6, 1, kBrass);
        block(c, x, kCounter - high - 1, 6, 1, kPaleGold);
    }
    for (int r = 0, k = 0; r < kRows && buying; ++r) {
        if (!s.bought[r].name) continue;
        const int up = now + rest - kDecide * kStep - 14 * k++, left = kBar - now - rest;
        if (up <= 0) continue;
        int hidden = up < kRises ? 26 * (kRises - up) / kRises : 0;
        if (left < kSinks && 26 * (kSinks - left) / kSinks > hidden) hidden = 26 * (kSinks - left) / kSinks;
        gfx::Figure f = good(r, s.bought[r].kind, false);
        const int top = kCounter - kFeet + hidden;
        f.h = (int16_t)(kCounter - top);
        if (f.h > 0) figure(c, in, f, kOnCounter + 14 * r - kGoodsMiddle, top);
    }

    sandGlass(c, in, term, s.called ? termBars(term) : s.age, now, in.plays && !s.called && !s.played);
    for (int i = 0; i < 3; ++i) {
        block(c, kPost + 4, 94 + 12 * i, 4, 1, kHook);
        if (i < buys - (buying ? bought : 0)) figure(c, in, kTag, kPost + 3, 94 + 12 * i);
    }
    if (s.called) {   // one beat lit, down in one, shut, up in one; STOP lifts it
        constexpr int kWay = kFloor - kShutterTop, kBounces = 12;
        const int in4 = now % kBeat, up4 = kBeat - in4;
        int down = 0;
        if (now >= 3 * kBeat) down = kWay * up4 / kBeat * up4 * (3 * kBeat - 2 * up4) / (kBeat * kBeat);
        else if (now >= 2 * kBeat) down = kWay - (now - 2 * kBeat < kBounces ? 2 : 0);
        else if (now >= kBeat) down = kWay * in4 / kBeat * in4 / kBeat;   // it falls
        down = down * (rest < kRestTicks ? kRestTicks - rest : 0) / kRestTicks;
        if (down) shutter(c, down);
    }
}

}   // namespace pawnshop
}   // namespace worlds
