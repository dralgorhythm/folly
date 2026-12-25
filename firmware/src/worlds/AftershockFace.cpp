// Aftershock's face (U04): the visual package's chalkboard (worlds/aftershock/render.py). A hit heard throws a ball in at the left, and it bounces
// away along the chalk floor: each landing is an echo, so where the arcs meet the floor is the rhythm. The kernel's future is known, so the newest
// roll's path is dotted ahead of its ball: WIDTH spaces the landings, POSITION makes them long and short, ABSORB flattens them, DRIFT closes them
// up or opens them out. With no roll live the path is the one a hit would take.
//   A ball wears the colour of the lane its next landing plays; the landing throws chalk in that colour, bigger the louder.
//   The first landing is ringed, the second underlined, the tail ticked: the three channels.
//   Mischief is the cat's: its paw bats out as an echo flares.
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
constexpr int kPawTicks = 30;      // and the cat's paw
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

// The chalk cat's arm, thrown out from the shoulder to bat at the ball: row by row, black board under a chalk edge, the toes marked.
void paw(gfx::Canvas& c, int since) {
    static constexpr uint8_t kRow[][2] = {{15, 21}, {12, 21}, {8, 20}, {2, 17}, {1, 14}, {0, 11}, {0, 8}, {0, 7}, {1, 6}};   // each row's first and last column
    constexpr int kRows = sizeof kRow / sizeof kRow[0], kToes = 5;
    const int back = since < 6 ? 6 - since : since > kPawTicks - 9 ? since - kPawTicks + 9 : 0, x = 768 + 5 * back, y = 327;
    for (int r = 0; r < kRows; ++r) {
        const int to = kRow[r][1] * A::kPx < 822 - x ? kRow[r][1] * A::kPx : 822 - x, from = kRow[r][0] * A::kPx;   // (drawn back, it goes in under his chest)
        c.fill(x + from, y + r * A::kPx, to - from, A::kPx, kChalk, 225);
        if (r >= kToes && r % 2) c.fill(x + from, y + r * A::kPx, 3 * A::kPx, A::kPx, kFaint);
    }
    for (int i = 0; i < 3; ++i) c.fill(x + 18 - 9 * i, y - 3 + 5 * i, 3 * A::kPx, A::kPx, kChalk, 200);   // count-ok: three strokes of its swing
}
}   // namespace

void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const int r = 6, pad = 12;
    if (a.w < 6 * pad || a.h < 4 * pad) return;
    const Stage g{a.x + 2 * pad, a.w - 5 * pad, a.y + a.h - 2 * pad, a.h - 4 * pad, r, 6, false};
    c.fill(a.x + pad, g.floor + A::kPx, a.w - 2 * pad, A::kPx, kFaint);
    rolls(*static_cast<const State*>(st), c, g, accent, nullptr);
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    const State s = atRest<State>(in, kDesc);
    constexpr Stage kBoard{129, 645, 393, 270, 15, 11, true};   // render.py's X0 and BASE, up to the cat
    if (s.flared < kPawTicks) paw(c, s.flared);
    rolls(s, c, kBoard, in.accent, in.lane, in.channel, mineIn(in), in.rest);
}

}   // namespace aftershock
}   // namespace worlds
