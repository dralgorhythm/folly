// STRING's scene: a washing line over the rooftops at dusk, and the bird that sits on it. The line is all that a hit moves at once; what stands on the
// line or hangs from it goes with it.
//   TUNE      how far off the right post stands: a low string is a long one. Milo sits on top of it
//   DECAY     how long the line swings, and how high the aerial stands
//   POSITION  where the bird sits: the middle of the line, to beside the post. There the line swings widest
//   DAMP      the washing: the more of it hangs there, and the larger, the duller the ring
//   TUBE      a pipe pushed along the line from the left, until it is all pipe
//   HARDNESS  the bird: plump and soft, to small and hard
//   NOISE     the feathers in the air, and BURST how far they drift before they are gone
//   NOISE TONE   the feathers again: dark to pale
//   BOUNCE    the smaller hops after the first, and the loose pegs beside the bird: each as much shorter and nearer to the last
//   RISE      how far the line sinks under the bird, and how slowly its swing comes up
//   SCATTER   the stretch of the line that is worn paler, round POSITION: the bird lands somewhere on it, every hit
//   LET GO    Milo's tail: how far it lies along the line. A hit lifts it off, and it comes down again when the note ends
//   WOOD      the nesting box on the left post, and how plainly it answers a hit; BOX its size
//   VEL HARD  its crest: the higher it stands, the plumper than a hard pluck a soft one finds the bird
// The bird stays where the line is plucked, and hops as it is. Tiny, on the wall, sleeps through all of it. The place and its figures: tools/art/rooftops.py.
#include "engines/String.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"

namespace gfx {
namespace scenes {
namespace {

namespace st = engines::string;

// Where tools/art/rooftops.py paints the left post and the parapet, in page pixels.
constexpr int kPost = 108, kLineY = 222, kWall = 393, kShortest = 330, kLongest = 770;
constexpr uint32_t kWire = 0xe8cfae, kLit = 0xfff6e6, kDark = 0x1a1222, kPipe = 0x8c9a86, kPipeLit = 0xc4ceb4, kPipeDark = 0x4a5650;
constexpr uint32_t kWood = 0x5a4030, kWoodLit = 0xa07a50, kSky = 0x4a2c58, kFur = 0xf0e4d0, kPeg = 0xd8a868;
constexpr int kSwing = 15, kPipeR = 21, kFeathers = 14, kWashing = 6, kPegs = 6;   // px the line swings at the pluck; half the pipe's width
constexpr int kAerialX = 324;
constexpr Figure kPerched = {3, 5, 35, 26}, kWings[] = {{43, 1, 35, 26}, {83, 5, 35, 26}}, kMilo[] = {{197, 59, 22, 29}, {229, 59, 22, 29}, {257, 59, 26, 29}}, kTiny = {288, 65, 27, 20}, kAerial = {210, 94, 50, 15};
constexpr int kTail = 6;    // the last columns of Milo's figure: his tail
constexpr int kFeet = 25;   // the row of the bird's feet
struct Cloth { Figure f; int peg; };   // how far in from its left its first peg is
constexpr Cloth kCloths[kWashing] = {{{1, 58, 37, 43}, 9}, {{42, 60, 27, 47}, 4}, {{78, 60, 14, 28}, 4}, {{112, 60, 32, 50}, 3}, {{92, 60, 14, 28}, 4}, {{146, 60, 35, 45}, 12}};

// A bird with its feet at (x, y), `size` of 256; `pose` -1 perched, else 0 or 1: its wings up, down.
void bird(Canvas& cv, const Backdrop& cast, int x, int y, int size, int pose, uint32_t c, uint32_t lit, int flip, int alpha = 255) {
    const Figure& f = pose < 0 ? kPerched : kWings[pose];
    cv.figure(x - (f.w * size >> 8) * kPx / 2, y - (kFeet * size >> 8) * kPx, f.w, f.h, cast, f.x, f.y, c, lit, flip, alpha, 0, 0, size);
}

// The feathers on its crown, `up` of 1000: each in turn grows by a pixel, back and away from the beak.
void crest(Canvas& cv, int x, int y, int size, int up, uint32_t c, uint32_t lit, bool flip) {
    if (up == 0) return;
    constexpr int kPlumes = 3, kColumn[kPlumes] = {9, 11, 13}, kLean[kPlumes] = {2, 4, 7};   // where each stands on the bird, and how far it leans, of 8
    const int all = (up * (128 + size) / 384 * (3 * 50) + 999) / 1000, back = flip ? -1 : 1;
    for (int k = 0; k < kPlumes; ++k) {
        const int tall = 2 * kPx + (all + k) / kPlumes, foot = y - ((kFeet - 4) * size >> 8) * kPx, from = x + back * (((2 * kColumn[k] - kPerched.w) * size >> 9) * kPx);
        for (int row = 0; row < tall; row += kPx) {
            const int h = tall - row < kPx ? tall - row : kPx, thick = row * 3 < tall * 2 ? 2 * kPx : kPx;
            cv.fill(from + back * (row * kLean[k] / 8 / kPx * kPx) - (flip ? thick : 0), foot - row - h, thick, h, row * 3 < tall * 2 ? c : lit);
        }
    }
}

}  // namespace

void rooftops(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.cast) return;
    const Backdrop& cast = *in.cast;
    const int16_t* v = in.v;
    const uint32_t ms = in.moves.runMs;
    const float decay = (float)v[st::DECAY], hard = (float)v[st::HARDNESS] * 0.001f;
    const Turn turn{in.turnMs, in.turnWay};
    const int len = kLongest - (v[st::TUNE] - 240) * (kLongest - kShortest) / 840, right = kPost + len;
    const uint32_t hot = mix(lane, kLit, 190), lit = mix(lane, kLit, 120);
    const float e = ringing(in.moves, 50.0f, decay < 700.0f ? 140.0f : decay * 0.2f);   // how much of the ring is left
    const float rise = (float)v[st::RISE], sinks = root4(rise * 0.001f), paw = (float)v[st::LET_GO] * 0.001f;
    const float free = 1.0f - paw * (1.0f - in.moves.heard);   // what LET GO leaves of the swing once the note is over
    // the line: a slow swing standing for the fast one, quicker for a high string. Every hit adds its own; a knob's turn plucks it too
    const float quick = 2.0f * kPi * 0.001f * (2.0f + 1.2f * (float)(v[st::TUNE] - 240) / 840.0f);
    float wob = 14.0f * turn.spring() + (float)kSwing * shaken(in.moves, decay < 900.0f ? 900.0f : decay, quick) * free * (rise > (float)in.moves.past[0] ? (float)in.moves.past[0] / rise : 1.0f);
    if (wob > 2.0f * (float)kSwing) wob = 2.0f * (float)kSwing;
    wob += 30.0f * sinks;
    const int pipe = v[st::TUBE] * len / 1000, free0 = kPost + pipe, freeLen = right - free0;
    const float shrink = (float)freeLen / (float)len;
    const float wear = (float)v[st::SCATTER] * 0.0005f, pos = (float)v[st::POSITION] * 0.001f;
    const auto lineAt = [&](float p) { return (float)kPost + (float)len * (0.5f + 0.42f * (p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p)); };
    const float pickAt = lineAt(pos + wear * in.moves.place);
    const float peak = pickAt > (float)free0 + 12.0f ? pickAt : (float)free0 + 12.0f;
    auto bow = [&](float x) {   // 0..1: up to the pluck, down to the post
        if (x <= (float)free0 || x >= (float)right) return 0.0f;
        const float a = x < peak ? (x - (float)free0) / (peak - (float)free0) : ((float)right - x) / ((float)right - peak);
        return shrink * sinf(0.5f * kPi * (a > 1.0f ? 1.0f : a));
    };
    auto footing = [&](float x) { return kLineY + (x < (float)free0 ? -kPipeR : nearest(wob * bow(x))); };
    // the right post, and the cat that waits on it
    cv.fill(right - 6, kLineY - 48, 12, kWall - kLineY + 48, kWood);
    cv.fill(right - 6, kLineY - 48, 3, kWall - kLineY + 48, kWoodLit);
    cv.fill(right - 27, kLineY - 48, 54, 9, kWood);
    cv.fill(right - 27, kLineY - 48, 54, 3, kWoodLit);
    cv.fill(right - 15, kWall - 9, 30, 9, kWood);
    const Moves::Act& act = in.moves.slow;
    const int tail = act.ms < 1400u && act.n % 3 == 0 ? 2 : swaying(ms, 5200) > 0.6f;   // he bats at a bird now and then
    const int round_ = paw > 0.0f ? kTail : 0;   // (its columns of the figure: it hangs on the other side then)
    cv.figure(right - (tail == 2 ? 45 : 33), kLineY - 48 - kMilo[tail].h * kPx, kMilo[tail].w - round_, kMilo[tail].h, cast, kMilo[tail].x, kMilo[tail].y, lane, lit);
    if (paw > 0.0f) {   // round his feet, over the shelf's edge, and along the line
        const int edge = right - 27, on = edge - 15, out = 12 + nearest(114.0f * paw), ends = footing((float)on) - 4;
        cv.fill(edge - 6, kLineY - 54, 48, 6, kDark);
        for (int y = kLineY - 51; y < ends; y += 2 * kPx) { const float t = (float)(y - kLineY + 51) / (float)(ends - kLineY + 51); cv.fill(edge - 6 - nearest(9.0f * t * t), y, 6, 2 * kPx, kDark); }
        int16_t* const ys = gColumns.a;
        const float lifts = 27.0f * in.moves.heard;
        for (int i = 0; i < out; ++i) {   // from its tip
            const float u = 1.0f - (float)i / (float)out, tip = i < 12 ? (float)(12 - i) * 0.5f : 0.0f;
            ys[i] = (int16_t)(footing((float)(on - out + i)) - 4 - nearest(lifts * u * u + tip));
        }
        cv.curve(on - out, ys, out, 7, kDark);
        cv.curve(on - out, ys, 9, 7, kFur);
    }
    // the nesting box on the left post: its hole lights as it answers
    if (v[st::WOOD] > 0) {
        constexpr int kGrain = 12, kLong = 11;
        const float much = (float)v[st::WOOD] * 0.001f, size = 45.0f + 0.048f * (float)v[st::BOX];
        const int wide = nearest(size), tall = nearest(size - 0.4f), x0 = kPost - wide / 2, top = kLineY - 27 - tall, seen = 110 + nearest(145.0f * much);
        cv.fill(x0, top, wide, tall, kWood, seen);
        cv.fill(x0, top, kPx, tall, kWoodLit, seen);
        for (int i = 0; i < kGrain; ++i)   // the wood's grain: each click makes one of the strokes longer
            if (const int w = (v[st::WOOD] * kGrain * kLong / 1000 + i) / kGrain; w > 0) cv.fill(i & 1 ? kPost + wide / 2 - 3 - w : x0 + 6, top + 4 + i * (tall - 8) / kGrain, w, 2, kWoodLit);
        for (int k = 0; k < 3; ++k) { const int eaves = 3 - 6 * k + (v[st::BOX] * 36 / 1000 + k) / 3; cv.fill(x0 - eaves, top - 6 - 6 * k, wide + 2 * eaves, 6, kWoodLit, seen); }   // count-ok: its roof, each board in turn a pixel wider
        round(cv, kPost, top + nearest(0.45f * size), 0.19f * size, 0.19f * size, mix(kLit, kDark, nearest(255.0f * much * ringing(in.moves, 40.0f, 260.0f))), seen);
    }
    cv.figure(570, kWall - kTiny.h * kPx + 3, kTiny.w, kTiny.h, cast, kTiny.x, kTiny.y, lane, lit);
    // the aerial
    const int aerial = 252 - nearest(126.0f * root4(decay * 0.0001f));
    cv.fill(kAerialX - 1, aerial - 18, 2 * kPx, kWall - aerial + 18, kDark);
    cv.figure(kAerialX - kAerial.w * kPx / 2, aerial - 6, kAerial.w, kAerial.h, cast, kAerial.x, kAerial.y, lane, lit);
    for (int k = -1; k <= 1; k += 2) {   // count-ok: the two cups of the wind wheel on it, further round with a longer ring
        const float a = 5.0f * turns(decay) + 0.6f * swaying(ms, 5200);
        cv.fill(kAerialX + nearest(21.0f * (float)k * cosf(a)) - 4, aerial - 24 + nearest(5.0f * (float)k * sinf(a)), 9, 9, k > 0 ? lit : kDark);
    }
    // the washing, from the left post on, each piece pegged where the line is and blown to the side as it swings
    for (int k = kWashing - 1; k >= 0; --k) {
        const int grown = v[st::DAMP] * 5 * 20 / 1000 - ((k * 5) % kWashing) * 14;   // one after another, each growing on
        if (grown <= 0) continue;
        const Cloth& c = kCloths[k];
        const int size = 64 + (grown > 60 ? 60 : grown) * 128 / 60 + v[st::DAMP] * 52 / 1000;
        const float x = (float)kPost + 30.0f + (float)(len - 130) * (float)k / (float)kWashing;
        const int y = footing(x + 30.0f), blown = nearest(3.0f * swaying(ms, 3400, 0.8f * (float)k) + 9.0f * turn.spring() + 7.0f * shaken(in.moves, 900.0f, 0.007f, 60.0f + 45.0f * (float)k));   // the hems follow the line a moment later, one after another
        cv.figure(nearest(x), y - 2 * kPx, c.f.w, 8, cast, c.f.x, c.f.y, lane, lit, 0, 255, 0, 0, size);
        cv.figure(nearest(x) + blown, y - 2 * kPx + (8 * size >> 8) * kPx, c.f.w, c.f.h - 8, cast, c.f.x, c.f.y + 8, lane, lit, 0, 255, 0, 0, size);
    }
    if (freeLen > kPx) {
        int16_t* const ys = gColumns.a;
        for (int i = 0; i < freeLen; ++i) ys[i] = (int16_t)nearest((float)Canvas::kFine * ((float)kLineY + wob * bow((float)(free0 + i))));
        cv.line(free0, ys, freeLen, 2 * kPx, mix(hot, kWire, nearest(255.0f * e)));
        if (const int a = nearest(lineAt(pos - wear)), b = nearest(lineAt(pos + wear)); wear > 0.0f && b > free0) {   // where the bird may land
            const int from = a > free0 ? a : free0;
            cv.line(from, ys + from - free0, (b < right ? b : right) - from, 2 * kPx, mix(kLit, kWire, 150));
        }
    }
    // the pipe over the line, its holes lit while it sounds
    if (pipe > 0) {
        cv.fill(kPost, kLineY - kPipeR, pipe, 2 * kPipeR, kPipe);
        cv.fill(kPost, kLineY - kPipeR, pipe, 3 * kPx, kPipeLit);
        cv.fill(kPost, kLineY + kPipeR - 3 * kPx, pipe, 3 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 2 * kPipeR + 4 * kPx, kPipeDark);
        cv.fill(free0 - 4 * kPx, kLineY - kPipeR - 2 * kPx, 4 * kPx, 3 * kPx, kPipeLit);
        const uint32_t glow = mix(hot, kPipeDark, nearest(255.0f * e));
        for (int x = kPost + 48; x < free0 - 36; x += 60) round(cv, x, kLineY, 10.0f, 8.0f, glow);
    }
    // the bird: every hit makes it hop, a hard one has it beat its wings for balance, and now and then it turns to look the other way
    const float soft = hard * (1.0f - 0.8f * (float)v[st::VEL_HARD] * 0.001f), force = in.moves.force, kept = ringing(in.moves, 30.0f, 260.0f);
    const float struck = between(hard, soft, (1.0f - force) * kept);
    const auto sizeOf = [](float h) { return nearest(352.0f - 256.0f * h); };
    const bool beats = turn.live() || (force > 0.85f && in.moves.past[0] < 270u);
    const Hops hops(v[st::BOUNCE], force);
    const int x = nearest(pickAt), y = footing(pickAt) - nearest(12.0f * fabsf(turn.spring()) + 12.0f * force * ringing(in.moves, 60.0f, 60.0f) + 70.0f * hops.lift((float)in.moves.past[0] - rise - 60.0f));
    const int pose = beats ? (int)((turn.live() ? in.turnMs : in.moves.past[0]) / 90u) & 1 : -1, flip = act.n % 3 == 2 ? Canvas::kMirror : 0;
    // (with its wings up its head is four rows lower)
    const uint32_t bright = mix(kLit, lit, nearest(255.0f * e));
    crest(cv, x, y + (pose == 0 ? (4 * sizeOf(struck) >> 8) * kPx : 0), sizeOf(struck), v[st::VEL_HARD], mix(lane, kDark, 205), bright, flip != 0);
    bird(cv, cast, x, y, sizeOf(struck), pose, lane, bright, flip);
    if (const Hops all(v[st::BOUNCE]); all.keeps > 0.0f) {
        float far = 81.0f, size = 1.0f, at = pickAt - 18.0f - 48.0f * all.keeps;
        for (int i = 0; i < kPegs && size > 0.1f && at > (float)free0 + 6.0f; ++i, at -= far, far *= all.keeps, size *= all.keeps) {
            const int tall = 9 + nearest(42.0f * size), top = footing(at) - tall / 3;
            cv.fill(nearest(at) - 4, top, 8, tall, kPeg, 255, 2);
            cv.fill(nearest(at) - 1, top + tall / 2, 2, tall - tall / 2, kWood);
        }
    }
    // the feathers, each rocking its way down from the line and gone before the wall
    if (v[st::NOISE] > 0) {
        const float tone = (float)v[st::NOISE_TONE] * 0.001f;
        const uint32_t to = tone < 0.0f ? mix(lane, kDark, 130) : kLit;
        const int much = nearest(230.0f * fabsf(tone));
        const uint32_t vane[] = {mix(to, lane, much), mix(to, lit, much)}, quill = tone < 0.0f ? mix(mix(lane, kLit, 150), kLit, much) : kLit;
        const float reach = 48.0f + 150.0f * root4((float)v[st::BURST] * 0.002f), wind = (float)v[st::BURST] * 0.004f;
        for (int k = 0; k < kFeathers; ++k) {
            const int size = (v[st::NOISE] / 7 + k) / kFeathers;   // each click grows one of them
            if (size == 0) continue;
            const float way = (float)(ms % 6000u) / 6000.0f + (float)(k * 5 % kFeathers) / (float)kFeathers, down = way - floorf(way);
            const int fx = nearest(pickAt + (float)(k * 37 % 140 - 70) + 21.0f * sinf(wind + 12.0f * down + (float)k)), fy = kLineY + 2 * kPx + nearest(reach * down - 30.0f * tone * down);
            const int alpha = nearest(255.0f * sinf(kPi * down)), span = 4 * size + 6, wide = 2 * kPx + size / 2;   // its vane, and the quill it hangs from
            cv.fill(fx - span / 2, fy, span, wide, vane[k & 1], alpha, wide / 2);
            cv.fill(fx - span / 2 - 2 * kPx, fy + wide - kPx, span / 2 + 2 * kPx, kPx, quill, alpha);
        }
    }
}

}  // namespace scenes
}  // namespace gfx
