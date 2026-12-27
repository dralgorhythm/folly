// Aftershock's face (U04): the visual package's chalkboard (worlds/aftershock/render.py). A hit heard throws a ball in at the left, and it bounces
// away along the chalk floor: each landing is an echo, so where the arcs meet the floor is the rhythm. The kernel's future is known, so the newest
// roll's path is dotted ahead of its ball: WIDTH spaces the landings, POSITION makes them long and short, ABSORB flattens them, DRIFT closes them
// up or opens them out. With no roll live the path is the one a hit would take.
//   A ball wears the colour of the lane its next landing plays; the landing throws chalk in that colour, bigger the louder.
//   The first landing is ringed, the second underlined, the tail ticked: the three channels.
//   Mischief is Milo's: he bats at the ball as an echo flares.
// The board, its frame and the cat (Milo: tools/art/chalk_milo.py) are the backdrop; the small face draws the same balls over a bare floor.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "worlds/Aftershock.h"
#include "worlds/Mine.h"

namespace worlds {
namespace aftershock {

namespace {
namespace A = gfx::art;
constexpr uint32_t kChalk = 0xe4e6da, kFaint = 0x8a8f7a, kGlint = 0xfffef4;
constexpr int kBurstTicks = 20;    // how long a landing's chalk hangs
constexpr int kMaxPxQ8 = 4 << 8;   // the widest a tick is drawn
constexpr int kMaxLandings = 64;   // more than any roll has
constexpr int kDabs = 360;         // the most a path is dotted with: the frame's arena is shared
constexpr int kIdleShock = 100;    // the velocity of the hit the idle path is for

// Where the rolls are drawn: from x0 along the floor for `span`, no higher than `tall`; r: a ball's radius; gap: between a path's dabs;
// marks: a landing says which channel it is.
struct Stage { int x0, span, floor, tall, r, gap; bool marks; };

int across(const Stage& g, int pxQ8, int age) { return g.x0 + (age * pxQ8 >> 8); }

// How high a flight of `gap` ticks goes: by how loud the ball last landed, and never a needle.
int height(const Stage& g, int pxQ8, int vel, int gap) {
    const int h = g.tall * vel / 127, most = (gap * pxQ8 >> 8) * 3 / 2 + g.r;
    return h < most ? h : most;
}
int lift(int h, int f) { return (int)(4LL * h * f * (1024 - f) >> 20); }   // f: 0..1024 through the flight

Pulse shocked(const uint8_t* k, int vel) {
    Pulse p{};
    begin(p, k, (uint8_t)vel);
    return p;
}

// The scale: the longest roll these knobs make fills the board.
int scaleOf(const Stage& g, const uint8_t* k) {
    Pulse p = shocked(k, 127);
    int end = p.gap;
    for (int i = 0; i < kMaxLandings; ++i) {
        const uint32_t v = echoVel(p, k);
        if (v < kFloor) break;
        end = p.age += p.wait;
        if (!bounce(p, k, v, 0)) break;
    }
    const int px = (g.span << 8) / (end > 0 ? end : 1);
    return px < kMaxPxQ8 ? px : kMaxPxQ8;
}

uint32_t chalkOf(const uint32_t* lanes, int ch, uint32_t accent) { return !lanes ? accent : lanes[ch] ? lanes[ch] : kFaint; }
int channelOf(int echo) { return echo < kTail ? echo : (int)kTail; }

// One flight's dotted arc, where the ball's middle goes; what the ball has flown is fainter. `mine`: the lane's colour, on a flight whose landing it hears.
void arc(gfx::Canvas& c, const Stage& g, int xa, int xb, int h, int upTo, int& dabs, uint32_t mine) {
    int n = (xb - xa + 2 * h) / g.gap;
    if (n < 2) return;
    if (n > dabs) n = dabs;
    dabs -= n;
    for (int i = 1; i < n; ++i) {
        const int f = i * 1024 / n;
        c.fill(A::snap(xa + (xb - xa) * i / n), A::snap(g.floor - g.r - lift(h, f)), mine ? 2 * A::kPx : A::kPx, mine ? 2 * A::kPx : A::kPx, mine ? mine : kChalk, f < upTo ? 70 : mine ? 255 : 190);
    }
}

// Where a landing will be (or was): ringed, underlined or ticked, in the colour of the lane that plays it.
void landing(gfx::Canvas& c, const Stage& g, int x, int ch, uint32_t col, int alpha) {
    x = A::snap(x);
    if (!g.marks) { c.fill(x, g.floor, A::kPx, A::kPx, col, alpha); return; }
    c.fill(x - A::kPx, g.floor, 3 * A::kPx, A::kPx, col, alpha);
    if (ch == kSecond) c.fill(x - 4 * A::kPx, g.floor + 3 * A::kPx, 9 * A::kPx, A::kPx, col, alpha);
    if (ch != kFirst) return;
    static constexpr int8_t kRing[][2] = {{-4, 0}, {-3, -3}, {0, -4}, {3, -3}, {4, 0}, {3, 3}, {0, 4}, {-3, 3}};
    for (const auto& d : kRing) c.fill(x + d[0] * A::kPx, g.floor + d[1] * A::kPx, A::kPx, A::kPx, col, alpha);
}

// Chalk thrown up as a ball lands, `since` ticks ago: five strokes that fly out and fade.
void burst(gfx::Canvas& c, const Stage& g, int x, int vel, int since, uint32_t col) {
    static constexpr int8_t kRay[][2] = {{-9, -4}, {-5, -8}, {0, -10}, {5, -8}, {9, -4}};
    const int reach = g.r + (vel * g.r >> 5), out = reach * (since + 6) / (kBurstTicks + 6), alpha = 255 - 200 * since / kBurstTicks;
    for (const auto& d : kRay)
        for (int k = 0; k < 4; ++k) {   // count-ok: a stroke's four dabs
            const int at = g.r / 2 + out * (k + 2) / 5;
            c.fill(x + d[0] * at / 10 - A::kPx, g.floor + d[1] * at / 10, 2 * A::kPx, 2 * A::kPx, col, alpha);
        }
}

void ball(gfx::Canvas& c, const Stage& g, int x, int y, uint32_t col, int alpha) {
    y -= g.r;   // it stands on the floor, not in it
    const int r = g.r - A::kPx;
    A::disc(c, x + 2, y + 2, r, 0x101814, alpha / 2, true);   // its shade on the slate: the window is up on the left
    x -= A::kPx; y -= 2;
    A::disc(c, x, y, r, gfx::mix(0x101814, col, 110), alpha, true);
    A::disc(c, x - 1, y - 2, r - A::kPx / 2, col, alpha, true);
    c.fill(x - r / 2, y - r / 2 - 1, A::kPx, A::kPx, kGlint, alpha);
}

// `lanes`: a colour a channel (0: no lane plays it), or none for the small face, which is all accent.
void rolls(const State& s, gfx::Canvas& c, const Stage& g, uint32_t accent, const uint32_t* lanes, int mine = kNoChannel, uint32_t lane = 0, int rest = 0) {
    uint8_t k[kKnobs];
    for (int i = 0; i < kKnobs; ++i) k[i] = s.knobs[i] & 127;   // a copy: clamp everything derived from it
    const int px = scaleOf(g, k);
    int newest = -1;
    for (int i = 0; i < kPulses; ++i)
        if (s.p[i].wQ8 && (newest < 0 || s.p[i].age < s.p[newest].age)) newest = i;

    // the newest roll's path: from its shock with these knobs up to the ball, then on from where the ball is
    const bool live = newest >= 0;
    Pulse at = live ? s.p[newest] : Pulse{};
    if (at.gap == 0 || at.wait > at.gap) at.wait = at.gap = at.gap ? at.gap : 1;
    const int now = live ? at.age : 0, from = now - (at.gap - at.wait);
    int dabs = kDabs;
    Pulse p = shocked(k, live ? at.shock : kIdleShock);
    for (int i = 0, x = g.x0; i < kMaxLandings; ++i) {
        const bool flown = live && i < at.bounce, flying = live && i == at.bounce;
        if (flying) { p = at; p.age = (uint16_t)(from > 0 ? from : 0); p.wait = p.gap; x = across(g, px, p.age); }
        const uint32_t v = echoVel(p, k);
        const int end = across(g, px, p.age + p.wait);
        if (end > g.x0 + g.span + g.r) break;
        arc(c, g, x, end, height(g, px, p.vel, p.gap), flown ? 1025 : flying ? (at.gap - at.wait) * 1024 / at.gap : 0, dabs, v >= kFloor && channelOf(i) == mine ? lane : 0);
        if (v < kFloor) break;
        landing(c, g, end, channelOf(i), chalkOf(lanes, channelOf(i), accent), flown ? 90 : 230);
        p.age = (uint16_t)(p.age + p.wait);
        x = end;
        if (!bounce(p, k, v, 0)) break;
    }

    for (const Pulse& b : s.p) {
        if (!b.wQ8 || !b.gap || rest >= kRestTicks) continue;
        const int since = b.wait > b.gap ? 0 : b.gap - b.wait, x = across(g, px, b.age), last = across(g, px, b.age - since);
        if (x < g.x0 || x > g.x0 + g.span + g.r) continue;
        const int ch = channelOf(b.bounce ? b.bounce - 1 : 0);
        if (since < kBurstTicks && (!b.bounce || s.quiet[ch] == since))   // the hit it heard, in plain chalk; then each echo that sounded
            burst(c, g, last, b.vel & 127, since, b.bounce ? chalkOf(lanes, ch, accent) : kChalk);
        ball(c, g, x, g.floor - lift(height(g, px, b.vel & 127, b.gap), since * 1024 / b.gap), chalkOf(lanes, channelOf(b.bounce), accent), 255 - 255 * rest / kRestTicks);
    }
}

// Milo's bat. The foreleg he bats with is the nearer one he sits on: while it is up, bare board stands where the backdrop has it, and it is drawn here from
// the shoulder, bent at the elbow, in the same slantwise chalk. In art pixels from kShoulder; it lifts, goes out over the ball's last landing, and comes down.
struct Leg { int ex, ey, px, py; };   // elbow and paw
constexpr int kShoulderX = 277, kShoulderY = 108, kLegTop = 116, kFoot = 132;
constexpr Leg kSat{-3, 11, -3, 22}, kUp{-6, 7, -9, -1}, kOut{-9, 4, -15, 10};
constexpr uint32_t kSide = 0xd6d6c6, kSlant = 0x8c8e7b, kSeam = 0x181008, kSlate = 0x212421, kSlateLit = 0x293129;   // the backdrop's own

Leg between(const Leg& a, const Leg& b, int t, int of) {   // in sixteenths, eased at both ends
    const int f = t * 1024 / of, e = (int)((int64_t)f * f * (3 * 1024 - 2 * f) >> 20);
    const auto at = [e](int from, int to) { return from * 16 + (to - from) * e / 64; };
    return {at(a.ex, b.ex), at(a.ey, b.ey), at(a.px, b.px), at(a.py, b.py)};
}

// One bone from (xa, ya) to (xb, yb), sixteenths of an art pixel, `r` thick: a run a row, `slanted` with the side of the chalk.
void bone(gfx::Canvas& c, int xa, int ya, int xb, int yb, int r, uint32_t col, bool slanted) {
    const int top = ((ya < yb ? ya : yb) - r) / 16, bottom = ((ya > yb ? ya : yb) + r) / 16;
    for (int y = top; y <= bottom; ++y) {
        int from = kShoulderX * 2, to = 0;
        for (int i = 0; i <= 16; ++i) {   // count-ok: places along the bone
            const int cx = xa + (xb - xa) * i / 16, dy = y * 16 + 8 - (ya + (yb - ya) * i / 16);
            for (int x = (cx - r) / 16; x <= (cx + r) / 16; ++x) {
                const int dx = x * 16 + 8 - cx;
                if (dx * dx + dy * dy > r * r) continue;
                if (x < from) from = x;
                if (x > to) to = x;
            }
        }
        if (to < from) continue;
        c.fill(from * A::kPx, y * A::kPx, (to - from + 1) * A::kPx, A::kPx, col);
        for (int x = from; slanted && x <= to; ++x)
            if ((x + y) % 4 == 0) c.fill(x * A::kPx, y * A::kPx, A::kPx, A::kPx, kSlant);
    }
}

void bat(gfx::Canvas& c, int since) {
    constexpr int kLifted = 10, kThere = 20, kStays = 32, kBack = 50;
    const Leg l = since < kLifted ? between(kSat, kUp, since, kLifted) : since < kThere ? between(kUp, kOut, since - kLifted, kThere - kLifted)
                : since < kStays ? between(kOut, kOut, 0, 1) : since < kBack ? between(kOut, kUp, since - kStays, kBack - kStays) : between(kUp, kSat, since - kBack, kBatTicks - kBack);
    for (int y = kLegTop; y < kFoot; ++y) {   // where it stood, up to a slant under his chest
        const int from = 272, to = y < kLegTop + 8 ? 273 + (y - kLegTop) / 2 : 277;
        c.fill(from * A::kPx, y * A::kPx, (to - from + 1) * A::kPx, A::kPx, kSlate);
        for (int x = from; x <= to; ++x) if ((x + y) % 2) c.fill(x * A::kPx, y * A::kPx, A::kPx, A::kPx, kSlateLit);
    }
    const int sx = kShoulderX * 16, sy = kShoulderY * 16, ex = sx + l.ex, ey = sy + l.ey, px = sx + l.px, py = sy + l.py;
    bone(c, sx + l.ex / 2, sy + l.ey / 2, ex, ey, 58, kSeam, false);   // the shoulder itself has no line round it
    bone(c, ex, ey, px, py, 50, kSeam, false);
    bone(c, sx, sy, ex, ey, 46, kSide, true);
    bone(c, ex, ey, px, py, 34, kSide, true);
    bone(c, px, py, px, py, 42, kSide, false);   // the paw
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    const State s = atRest<State>(in, kDesc);
    constexpr Stage kBoard{129, 645, 393, 270, 15, 11, true};   // render.py's X0 and BASE, up to the cat
    if (s.flared < kBatTicks) bat(c, s.flared);
    rolls(s, c, kBoard, in.accent, in.lane, in.channel, mineIn(in), in.rest);
}

}   // namespace aftershock
}   // namespace worlds
