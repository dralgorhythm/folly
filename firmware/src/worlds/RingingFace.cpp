// Ringing's face: the lead now ringing, row under row, pinned to a parchment, with the treble's path in red, the
// followed bell's in blue and the present row marked. A lead lasts 8 to 16 rows, so a frame redraws only the mark and
// the striking bell. The bells hang in the belfry, the clock shows PHASE (rounds at twelve), and a called lead end says
// so in a bubble.
#include "gfx/ArtPixel.h"
#include "gfx/Canvas.h"
#include "gfx/Pets.h"
#include "gfx/fonts/Fonts.h"
#include "worlds/Q15Sine.h"
#include "worlds/Ringing.h"

namespace worlds {
namespace ringing {
namespace {

constexpr int kMaxLead = 2 * kMaxBells;   // the longest lead (Plain Bob Major), in rows
static_assert(kMaxLead >= 12, "Stedman's lead is twelve rows");
const char* const kDigit[kMaxBells] = {"1", "2", "3", "4", "5", "6", "7", "8"};

// The copy, clamped: everything the drawings index with
struct Lead {
    uint8_t rows[kMaxLead][kMaxBells];
    int n, w, len, now;   // bells, working bells, rows in the lead, the row ringing
    // the place that just struck (-1: none) and its row: a row's last strike makes the next one `now`
    int struck, struckRow;
    uint8_t method;
};

void work(const State& s, Lead& d) {
    d.n = s.n < kMinBells ? kMinBells : s.n > kMaxBells ? kMaxBells : s.n;
    d.w = s.w < 2 ? 2 : s.w > d.n ? d.n : s.w;
    d.method = s.method < kMethods ? s.method : (uint8_t)kHunt;
    d.len = leadLength(d.method, (uint8_t)d.w);
    if (d.len > kMaxLead) d.len = kMaxLead;
    d.now = s.change < d.len ? s.change : 0;
    for (int p = 0; p < kMaxBells; ++p) d.rows[0][p] = s.leadHead[p] < kMaxBells ? s.leadHead[p] : (uint8_t)p;
    for (int r = 1; r < d.len; ++r) {
        for (int p = 0; p < kMaxBells; ++p) d.rows[r][p] = d.rows[r - 1][p];
        apply(d.rows[r], (uint8_t)d.w,
              placesMade(d.method, (uint8_t)d.w, (uint8_t)(r - 1), s.call <= kSingle ? s.call : (uint8_t)kPlain));
    }
    const bool last = !s.place && d.now > 0;   // a lead's last strike has no row left to show it on
    d.struck = s.age >= cap::kTicksPerStep ? -1 : last ? d.n - 1 : s.place > 0 && s.place <= d.n ? s.place - 1 : -1;
    d.struckRow = last ? d.now - 1 : d.now;
}

int placeOf(const Lead& d, int r, int bell) {
    for (int p = 0; p < d.n; ++p)
        if (d.rows[r][p] == bell) return p;
    return 0;
}

// The path of one bell down the lead, a dotted thread from row to row
void path(gfx::Canvas& c, const Lead& d, int bell, int x0, int px, int y0, int py, uint32_t col) {
    for (int r = 0; r + 1 < d.len; ++r)
        gfx::art::dots(c, x0 + placeOf(d, r, bell) * px, y0 + r * py, x0 + placeOf(d, r + 1, bell) * px,
                       y0 + (r + 1) * py, gfx::art::kPx, col);
}

}   // namespace

namespace {
namespace A = gfx::art;
// Where the backdrop puts things, in page pixels
constexpr int kSheetX = 660, kSheetW = 226, kSheetY = 132, kSheetH = 312;   // inside the pinned parchment
constexpr int kTitleY = 112;
// the belfry opening: two tiers of the frame
constexpr int kBayX = 192, kBayW = 126, kBeamY = 210, kTierH = 48, kTiers = 2;
constexpr int kClockX = 255, kClockY = 345, kHand = 18;   // the clock face
constexpr int kBubbleX = 336, kBubbleY = 141;
constexpr uint32_t kInk = 0x4a3a2a, kRed = 0xb83a32, kBlue = 0x3a5aa0, kMark = 0xe8d0a0, kRope = 0xd070a8;
constexpr uint32_t kBronze = 0xb8863a, kBronzeLit = 0xe8b860, kBronzeDk = 0x6a4a22, kBeam = 0x5a3c22, kPaper = 0xf7ebce;
const char* const kMethodName[kMethods] = {"PLAIN HUNT", "PLAIN BOB", "GRANDSIRE", "STEDMAN"};
const char* const kStage[kMaxBells + 1] = {"", "", "", "SINGLES", "MINIMUS", "DOUBLES", "MINOR", "TRIPLES", "MAJOR"};

// A bell `wa` art px wide, hanging under the beam. `up`: it has just struck and is mouth up, then on its side, with
// rings of sound in the colour of the lane that plays it (0: none).
constexpr int kSideTicks = 14;   // ticks until it is on its side again
void bell(gfx::Canvas& c, int cx, int beamY, int wa, bool up, int age, uint32_t sound) {
    const int x = A::snap(cx - wa * A::kPx / 2), y = beamY + A::kPx, h = (wa + 1) * A::kPx;
    const int crown = wa / 2 > 1 ? wa / 2 : 1, cxs = x + (wa - crown) / 2 * A::kPx;
    const bool side = up && age >= kSideTicks, over = up && !side;
    const int lipY = over ? y + A::kPx : y + h - A::kPx, crownY = over ? y + h - A::kPx : y + A::kPx;
    c.fill(x + A::kPx, y + 2 * A::kPx, (wa - 2) * A::kPx, h - 3 * A::kPx, up ? kBronzeLit : kBronze);
    // the light falls from the right
    c.fill(x + (wa - 2) * A::kPx, y + 2 * A::kPx, A::kPx, h - 3 * A::kPx, kBronzeLit);
    if (side) {   // its mouth to the right, on its way down
        c.fill(x, y + 3 * A::kPx, A::kPx, h - 5 * A::kPx, kBronzeDk);
        c.fill(x + (wa - 1) * A::kPx, y + A::kPx, A::kPx, h - A::kPx, kBronzeLit);
    } else {
        c.fill(cxs, crownY, crown * A::kPx, A::kPx, kBronzeDk);
        c.fill(x, lipY, wa * A::kPx, A::kPx, up ? kBronzeLit : kBronzeDk);
    }
    if (up) {
        c.fill(x - 2 * A::kPx, y + h / 2, A::kPx, A::kPx, kRope);
        c.fill(x + (wa + 1) * A::kPx, y + h / 2, A::kPx, A::kPx, kRope);
        constexpr int kRings = 2;
        const int rings = 1 + age * kRings / cap::kTicksPerStep, mid = y + h / 2;
        for (int k = 0; sound && k < rings && k < kRings; ++k) {
            const int off = (3 + 2 * k) * A::kPx, alpha = 230 - 70 * k;
            for (int way = -1; way <= 1; way += 2) {   // "(" on the left, ")" on the right
                const int edge = way < 0 ? x - off : x + wa * A::kPx + off - A::kPx;
                c.fill(edge, mid - A::kPx, A::kPx, 3 * A::kPx, sound, alpha);
                c.fill(edge - way * A::kPx, mid - 3 * A::kPx, A::kPx, 2 * A::kPx, sound, alpha);
                c.fill(edge - way * A::kPx, mid + 2 * A::kPx, A::kPx, 2 * A::kPx, sound, alpha);
            }
        }
    }
}
}   // namespace

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    State s = *static_cast<const State*>(in.st);
    s.age = aged(s.age, in.rest);   // after STOP the last bell swings down
    Lead d;
    work(s, d);

    char title[32];
    {
        const char* parts[] = {kMethodName[d.method], " ", kStage[d.w]};
        int k = 0;
        for (const char* p : parts)
            for (; *p && k < (int)sizeof title - 1; ++p) title[k++] = *p;
        title[k] = 0;
    }
    c.text(gfx::fonts::kDisplay600_16, kSheetX + kSheetW / 2, kTitleY, title, kInk, gfx::Align::Center);
    const int px = kSheetW / kMaxBells, py = kSheetH / d.len > 24 ? 24 : kSheetH / d.len;
    const int x0 = kSheetX + (kSheetW - px * d.n) / 2 + px / 2, y0 = kSheetY + (kSheetH - py * d.len) / 2 + py / 2;
    const bool places = in.knobs && tapOf(in.knobs[kTap]) == kTapPlace;
    const int chan = places ? d.struck : s.lastBell;
    // the lane that plays the strike
    const uint32_t sound = chan >= 0 && chan < cap::kWorldChannels ? in.lane[chan] : 0;
    // The mark slides down to a new row once the last one's final strike is over.
    constexpr int kSlideTicks = 6;
    const int slid = s.place || s.age >= kSlideTicks || !d.now ? 0 : py - py * s.age / kSlideTicks;
    c.fill(A::snap(x0 - px / 2), A::snap(y0 - py / 2) + d.now * py - slid, px * d.n, py, kMark);
    path(c, d, 0, x0, px, y0, py, kRed);
    // The selected lane's tap: its bell's blue line on BELLS, its place's column on PLACES
    const int follow = !places && in.channel < d.n && in.channel > 0 ? in.channel : -1;
    if (follow > 0) path(c, d, follow, x0, px, y0, py, kBlue);
    if (places && in.channel < d.n)
        c.fill(A::snap(x0 + in.channel * px - px / 2 + 3), A::snap(y0 - py / 2), px - 6, py * d.len, kBlue, 48, 3);
    for (int r = 0; r < d.len; ++r)
        for (int p = 0; p < d.n; ++p) {
            const int b = d.rows[r][p], row = A::snap(y0 - py / 2) + r * py;   // as the mark over the row has it
            if (r == d.struckRow && p == d.struck)
                c.fill(A::snap(x0 + p * px - 9), row + (py - 18) / 2, 18, 18, sound ? sound : kBronzeLit,
                       sound ? 220 : 120, 3);
            c.text(gfx::fonts::kMono400_16, x0 + p * px, row + (py - 18) / 2 - 2, kDigit[b],
                   b == 0            ? kRed
                       : b == follow ? kBlue
                                     : kInk,
                   gfx::Align::Center);
        }

    // Two tiers, as towers hang a ring: the lighter half above
    const int upper = (d.n + 1) / 2;
    for (int tier = 0; tier < kTiers; ++tier) {
        const int beamY = kBeamY + tier * kTierH, first = tier ? upper : 0, count = tier ? d.n - upper : upper;
        if (count <= 0) continue;
        c.fill(kBayX, beamY, kBayW, A::kPx, kBeam);
        const int slot = kBayW / count;
        for (int i = 0; i < count; ++i) {
            const int b = first + i;
            bell(c, kBayX + slot * i + slot / 2, beamY, 5 + b * 3 / (d.n - 1),
                 b == s.lastBell && s.age < cap::kTicksPerStep, s.age, sound);
        }
    }

    // The clock: PHASE, rounds at twelve
    const uint32_t ph = (uint32_t)in.readings[1] << 16;
    A::dots(c, kClockX, kClockY, kClockX + (int)(wmath::sinQ15(ph) * kHand >> 15),
            kClockY - (int)(wmath::cosQ15(ph) * kHand >> 15), A::kPx, kInk);

    if (in.pets) in.pets->draw(c, gfx::pets::kMiloFar, in.pets->wags(), 420, 348);

    if (in.pets) {   // the postie walks the treble's path, and waves when it stands still
        // kPlace: art px a place; kStride: art px a step
        constexpr int kGateX = 36, kPlace = 4, kFeetY = 432, kStride = 2;
        uint8_t next[kMaxBells];
        for (int p = 0; p < kMaxBells; ++p) next[p] = d.rows[d.now][p];
        apply(next, (uint8_t)d.w,
              placesMade(d.method, (uint8_t)d.w, d.now, s.call <= kSingle ? s.call : (uint8_t)kPlain));
        int to = 0;
        while (to < d.n - 1 && next[to]) ++to;
        // the row's strikes carry them over
        const int from = placeOf(d, d.now, 0), age = s.age < cap::kTicksPerStep ? s.age : cap::kTicksPerStep;
        const int gone =
            kPlace * ((s.place < d.n ? s.place : d.n - 1) * cap::kTicksPerStep + age) / (d.n * cap::kTicksPerStep);
        const int at = from * kPlace + (to - from) * gone, foot = at / kStride % 4;
        const bool walks = to != from;
        const int pose = in.rest >= cap::kTicksPerStep ? 0
            : !walks                                   ? 3 + (int)(in.pets->moves.runMs / 260u % 2)
            : foot & 1                                 ? 0
                                                       : 1 + foot / 2;
        in.pets->draw(c, gfx::pets::kPostie, pose, kGateX + at * A::kPx, kFeetY, walks && to < from);
    }

    constexpr int kBubbleRows = 4;
    if (s.lastCall && s.lastCall <= kSingle && d.now < kBubbleRows) {
        const char* say = s.lastCall == kBobCall ? "BOB!" : "SINGLE!";
        const int w = gfx::Canvas::measure(gfx::fonts::kDisplay600_16, say) + 18;
        c.fill(kBubbleX, kBubbleY, w, 27, kPaper, 255, 6);
        c.stroke(kBubbleX, kBubbleY, w, 27, 2, kInk, false, 255, 6);
        c.fill(kBubbleX - 6, kBubbleY + 21, 9, 6, kPaper);
        c.text(gfx::fonts::kDisplay600_16, kBubbleX + w / 2, kBubbleY + 5, say, kInk, gfx::Align::Center);
    }
}

}   // namespace ringing
}   // namespace worlds
