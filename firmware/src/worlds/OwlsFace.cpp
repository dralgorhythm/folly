// The Owls' face: a hay barn at dusk. The owl in the door has the colour of the lane the World hears, the four on the
// beam those of the lanes they play on. A mouse sits with whoever plays next.
//   TURN     how far along the beam they sit      WAIT   the evening in the door
//   MANNERS  wings out, at ease, or tall and thin   AWAKE  whose eyes are open
//   MISCHIEF wings up: it answers in another's way
// The barn is the backdrop, the owls its cast sheet (tools/art/owls.py).
#include <string.h>

#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Pets.h"
#include "worlds/Mine.h"
#include "worlds/Owls.h"

namespace worlds {
namespace owls {
namespace {

constexpr int kPx = gfx::Canvas::kPageArt;
constexpr uint32_t kBreathWhite = 0xfff6de, kPale = 0xf8ecd8, kStarBlue = 0x807888;
constexpr int kBeam = 106;   // art pixels, as in tools/art/owls.py
constexpr int kDoorX = 29, kDoorY = 36, kDoorW = 80, kDoorH = kBeam - kDoorY, kYouX = 72;
constexpr int kSits[] = {130, 146, 165, 186}, kApart[kChannels] = {0, 35, 69, 103};
constexpr int kFirstStop = 16, kStopWide = 32;   // the middles of a knob's settings

struct Pose {
    uint8_t x, y, w, h, fx, fy;
};   // its window of the sheet, and its feet in it
enum Look : uint8_t { kLeft, kHalf, kFront, kSing, kAsleep, kFlap, kSlim, kLooks };
// Printed by tools/art/owls.py
constexpr Pose kOwl[kChannels][kLooks] = {
    {{0, 0, 0, 0, 0, 0},
     {0, 54, 24, 49, 12, 42},
     {24, 54, 24, 49, 12, 42},
     {60, 1, 26, 51, 13, 44},
     {0, 0, 0, 0, 0, 0},
     {86, 1, 52, 51, 26, 44},
     {18, 1, 18, 52, 9, 45}},
    {{48, 54, 22, 49, 11, 42},
     {70, 54, 22, 49, 11, 42},
     {92, 54, 22, 49, 11, 42},
     {36, 1, 24, 52, 12, 45},
     {56, 103, 24, 41, 12, 34},
     {138, 1, 50, 51, 25, 44},
     {0, 1, 18, 53, 9, 46}},
    {{142, 54, 28, 48, 14, 41},
     {170, 54, 28, 48, 14, 41},
     {198, 54, 28, 48, 14, 41},
     {188, 1, 30, 51, 15, 44},
     {0, 103, 30, 42, 15, 35},
     {240, 1, 54, 50, 27, 43},
     {218, 1, 22, 51, 11, 44}},
    {{142, 103, 24, 39, 12, 32},
     {166, 103, 24, 39, 12, 32},
     {190, 103, 24, 39, 12, 32},
     {30, 103, 26, 42, 13, 35},
     {214, 103, 26, 34, 13, 27},
     {80, 103, 44, 41, 22, 34},
     {124, 103, 18, 41, 9, 34}},
};
constexpr int kBarnLeftX = 294, kBarnAsleepX = 278, kBarnAsleepY = 54;   // BARN's two windows that don't fit a byte
// looking out, looking at them, singing
constexpr gfx::Figure kYou[] = {{226, 54, 26, 45}, {252, 54, 26, 45}, {114, 54, 28, 48}};
constexpr int kYouFeet[][2] = {{13, 38}, {13, 38}, {14, 41}};
// its two strides, and sitting
constexpr gfx::Figure kBreath[] = {{304, 54, 7, 5}, {240, 103, 10, 7}, {250, 103, 11, 5}}, kMoon = {305, 103, 13, 13},
                      kMouse[] = {{261, 103, 16, 9}, {277, 103, 16, 9}, {293, 103, 12, 11}};
constexpr int kBreaths = sizeof kBreath / sizeof kBreath[0];
// a scarf without a lane: its own feathers
constexpr uint32_t kPlain[kChannels] = {0xb8a494, 0x5e3c2e, 0x5e3c2e, 0x56546c}, kYouPlain = 0x56546c;

uint32_t part(uint32_t c, int of256) {
    return ((c >> 8 & 0xff00ff) * (uint32_t)of256 & 0xff00ff00) | ((c & 0xff00ff) * (uint32_t)of256 >> 8 & 0xff00ff);
}
uint32_t lit(uint32_t c) { return gfx::mix(c, kBreathWhite, 140); }

// How far along its settings a gliding knob is, in 1/32
int along(uint8_t v) { return v < kFirstStop ? 0 : v > kFirstStop + 3 * kStopWide ? 3 * kStopWide : v - kFirstStop; }
int between(const int* at, int q) {
    const int i = q / kStopWide;
    return q % kStopWide ? at[i] * kPx + (at[i + 1] - at[i]) * kPx * (q % kStopWide) / kStopWide : at[i] * kPx;
}

// ---- the evening
constexpr int kSkies = 7, kHours = 4;   // sky, four bands under it, the far hills, the trees
constexpr uint32_t kHour[kHours][kSkies] = {{0x28345c, 0x4c4c78, 0x8c6484, 0xd08c7c, 0xecb484, 0x343c58, 0x1e2438},
                                            {0x1f2a52, 0x3b3f70, 0x6c5080, 0xa4688a, 0xd0907c, 0x2a304e, 0x191d30},
                                            {0x121a3a, 0x1c2850, 0x2b3a68, 0x42507e, 0x646c98, 0x1c2442, 0x12162a},
                                            {0x0a0f28, 0x10183a, 0x18244c, 0x22325e, 0x30446e, 0x141a34, 0x0c1020}};
constexpr uint8_t kStar[][2] = {{38, 44},  {58, 40}, {66, 52}, {84, 43}, {97, 49},
                                {102, 40}, {76, 61}, {35, 57}, {92, 63}, {60, 66}};
constexpr int kMoonY[kHours] = {77, 64, 50, 40}, kHill = 91, kTreesFrom = 85, kMoonX = 42;
constexpr int kEighth = kStopWide / 8;
gfx::Backdrop gEvening;   // static: the picture is drawn after evening() has returned

uint32_t skyAt(int i, int q) {
    const int h = q / kStopWide;
    return q % kStopWide ? gfx::mix(kHour[h][i], kHour[h + 1][i], q % kStopWide * 256 / kStopWide) : kHour[h][i];
}
void evening(gfx::Canvas& c, const FaceIn& in, int q) {
    q -= q % kEighth;   // eight pictures from one hour to the next
    if (in.still && q) {
        gEvening = *in.still;
        for (uint16_t& p : gEvening.pal)
            for (int i = 0; i < kSkies; ++i)
                if (p == gfx::rgb565(kHour[0][i])) {
                    p = gfx::rgb565(skyAt(i, q));
                    break;
                }
        gEvening.hash ^= (uint32_t)q * 0x01000193u;   // a new hash, so it is seen as another picture
        c.picture(kDoorX * kPx, kDoorY * kPx, kDoorW, kDoorH, gEvening, kDoorX, kDoorY, kPx);
    }
    constexpr int kFirstStar = kStopWide * 14 / 10, kNextStar = kStopWide / 8;
    for (int i = 0; i < (int)(sizeof kStar / sizeof kStar[0]); ++i)
        if (q > kFirstStar + i * kNextStar)
            c.fill(kStar[i][0] * kPx, kStar[i][1] * kPx, kPx, kPx, i % 3 ? kPale : kStarBlue);
    if (!in.cast) return;
    const int y = between(kMoonY, q) / kPx, h = kHill - y < kMoon.h ? kHill - y : kMoon.h;
    c.figure(kMoonX * kPx, y * kPx, kMoon.w, h, *in.cast, kMoon.x, kMoon.y, 0, 0);
    for (int r = kTreesFrom; r < y + h; ++r) {   // the tree in front of it
        const int wide = (r - kTreesFrom + 1) / 3;   // how a tree widens
        c.fill(kMoonX * kPx, r * kPx, (wide + 1) * kPx, kPx, skyAt(kSkies - 1, q));
    }
}

constexpr int kSingTicks = 20, kSingLoud = 32, kBreathTicks = 108, kFlapTicks = 40, kTurnHead = 10;

void breath(gfx::Canvas& c, const FaceIn& in, int x, int y, int age, uint32_t col, bool right) {
    if (age >= kBreathTicks || age < 4) return;
    const gfx::Figure& f = kBreath[age * kBreaths / kBreathTicks];
    const int out = 10 * kPx + 26 * kPx * age / kBreathTicks;
    c.figure(x + (right ? out : -out) - f.w * kPx / 2, y * kPx - 8 * kPx * age / kBreathTicks, f.w, f.h, *in.cast, f.x,
             f.y, gfx::mix(col, kBreathWhite, 64), gfx::mix(col, kBreathWhite, 176), right ? gfx::Canvas::kMirror : 0);
}

// The hits an owl has still to sing
int toSay(const State& s, int owl) {
    int n = 0;
    for (const uint8_t b : s.todo[owl]) n += __builtin_popcount(b);
    return n;
}

}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    const State& s = *static_cast<const State*>(in.st);
    const int x0 = between(kSits, along(in.knobs[kTurn])), manners = stopAt(kManners, in.knobs[kManners] & 127),
              awake = stopAt(kAwake, in.knobs[kAwake] & 127) + 1;
    const uint8_t set = s.set[(s.phase == kCall ? s.at : s.at ^ 1) & 1];
    const int turn = turnTicks(set & 3), at = s.now < 0 ? 0 : s.now;
    const bool answers = s.phase == kAnswer && at >= turn && at < 2 * turn, theirs = answers && !in.rest,
               yours = s.phase == kCall && at < turn;

    evening(c, in, along(in.knobs[kWait]));

    if (in.channel < kChannels) {   // the selected lane's cushion
        const int x = x0 + (kApart[in.channel] - 11) * kPx, y = (kBeam - 2) * kPx;
        c.fill(x, y, 23 * kPx, 5 * kPx, part(mineIn(in), 150), 255, 2 * kPx);
        c.fill(x, y, 23 * kPx, 3 * kPx, mineIn(in), 255, kPx);
    }
    if (in.pets) {
        constexpr int kHayX = 196, kHayY = 138;
        in.pets->draw(c, gfx::pets::kMiloNaps, in.pets->wags() ? 1 : 0, kHayX * kPx, kHayY * kPx);
    }
    if (!in.cast) return;

    const uint32_t mine = in.hears ? in.hears : kYouPlain;
    const int you = s.heard + in.rest < kSingTicks ? 2 : theirs ? 1 : 0;
    c.figure((kYouX - kYouFeet[you][0]) * kPx, (kBeam - kYouFeet[you][1]) * kPx, kYou[you].w, kYou[you].h, *in.cast,
             kYou[you].x, kYou[you].y, mine, lit(mine));

    uint8_t look[kChannels];
    for (int i = 0; i < kChannels; ++i) {
        const int since = theirs ? at - startOf(set, i) : kFlapTicks;
        const bool sings = s.sung[i] + in.rest < (s.loud >> i & 1 ? kSingLoud : kSingTicks),
                   wings = (manners == kRowdy && !in.rest && !((i + toSay(s, i)) & 1)) ||
            ((s.odd >> i & 1) && since >= 0 && since < kFlapTicks);
        look[i] = i >= awake                                          ? kAsleep
            : wings && !(sings && manners == kRowdy)                  ? kFlap
            : sings                                                   ? kSing
            : manners == kPolite                                      ? kSlim
            : manners == kRowdy || (theirs && at - turn >= kTurnHead) ? kFront
            : theirs || (i & 1)                                       ? kHalf
                                                                      : kLeft;
    }
    constexpr int kPasses = 2;   // spread wings, then the rest in front of them
    for (int pass = 0; pass < kPasses; ++pass)
        for (int i = 0; i < kChannels; ++i) {
            if ((look[i] == kFlap) != !pass) continue;
            const Pose& p = kOwl[i][look[i]];
            gfx::Figure f = {p.x, p.y, p.w, p.h};
            int fx = p.fx, fy = p.fy;
            if (!p.w) {   // BARN's two past a byte
                f = look[i] == kLeft ? gfx::Figure{kBarnLeftX, 1, 24, 49}
                                     : gfx::Figure{kBarnAsleepX, kBarnAsleepY, 26, 43};
                fx = f.w / 2;
                fy = f.h - 7;
            }
            const uint32_t on = look[i] == kSing ? in.lane[i] : in.part[i], own = on ? on : kPlain[i],
                           col = look[i] == kAsleep && on ? part(own, 128) : own;
            c.figure(x0 + (kApart[i] - fx) * kPx, (kBeam - fy) * kPx, f.w, f.h, *in.cast, f.x, f.y, col, lit(col));
        }
    // The mouse shows whose turn it is and how much is left; it sits with you until you play.
    constexpr int kFrom = (kYouX + 20) * kPx, kStride = 5 * kPx, kStrides = 2;
    const int far = x0 - 20 * kPx - kFrom, home = in.rest < kRestTicks ? kRestTicks - in.rest : 0,
              // stopped, it comes home
        gone = (answers     ? 2 * turn - at
                    : yours ? at
                            : 0) *
        far / turn * home / kRestTicks;
    const gfx::Figure& m = kMouse[gone || (yours && !in.rest) ? gone / kStride % kStrides : kStrides];
    c.figure(kFrom + gone - m.w * kPx / 2, (kBeam + 1 - m.h) * kPx, m.w, m.h, *in.cast, m.x, m.y, mine, lit(mine),
             answers || in.rest ? gfx::Canvas::kMirror : 0);
    // A strong hit leaves as breath, toward the one it is for.
    constexpr int kBreathY = 48, kLittleY = 60, kYouY = 56, kLoudHit = 100;
    if (yours && s.n[s.at] && s.n[s.at] <= kMost && (s.hit[s.at][s.n[s.at] - 1] & 127) >= kLoudHit)
        breath(c, in, kYouX * kPx, kYouY, s.heard + in.rest, mine, true);
    for (int i = 0; i < awake; ++i)
        if (s.loud >> i & 1)
            breath(c, in, x0 + kApart[i] * kPx, i == kLittle ? kLittleY : kBreathY, s.sung[i] + in.rest,
                   in.lane[i] ? in.lane[i] : kPlain[i], false);
}

}   // namespace owls
}   // namespace worlds
