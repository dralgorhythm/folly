#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// EQ's place. The garden, its terrace and its pools are the backdrop; the two rows of jets are drawn here. A column of the picture belongs to one jet,
// the one it is nearest to, so a row is a few commands: a jet's mist, its pillar and the bow it falls in, the light that goes up
// in it, its foot, its crest and a few drops.
namespace gfx::scenes {
namespace {

using theatre::kTones;
constexpr int kLeft = 15, kRight = 305, kColumns = kRight - kLeft;   // between the curtain's sides
constexpr uint32_t kBrass = 0xffd860;

constexpr int kMostFar = 27, kMostNear = 20;   // jets in a row
struct Glide {
    float all[kTones], lane[kTones];
    float allCut, laneCut, allMono, laneWide;   // octaves over kFootHz; WIDTH
    float far[kMostFar], near[kMostNear];   // how high each jet stands
    uint32_t n;                             // pictures
    float runs;                             // 1 while it plays
};
Glide gGlide;

constexpr float kFootHz = 14.0f;            // LOW CUT and MONO LOW, off: under every jet
float octaves(float hz) { return hz > kFootHz ? log2f(hz * (1.0f / kFootHz)) : 0.0f; }
float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// Where a row stands: the pipe's upper edge, a jet's width at the left and how much less it is at the right, and the gap
constexpr struct Place { int base; float wide, narrower, gap; } kPlaces[] = {{108, 9.5f, 3.0f, 4.5f}, {143, 15.0f, 5.0f, 4.0f}};   // up on the terrace, and before it
float octaveOf(float x) { return log2f(spectrum::pitchAt(x * ((float)(2 * Heard::kSpan) / (float)(kWidth / kPx))) * (1.0f / kFootHz)); }   // the pitch of the jet that stands there
// A row of jets: low pitches wide, high ones narrow, and as many of them as there is room for, with the dark between one and the next
struct Row {
    int turned;             // the part whose knob is being turned, -1: none
    theatre::Corners meet;
    bool near;              // drops fly from its crest
    uint32_t dark, body, core, foam;
    float* high;            // its jets, in Glide
    float wide;             // how wide they fall, 1 as the place is made
    float mono;             // octaves over kFootHz: under it they fall straight
};
// The jet that begins at `x`, and how far off the next one does
struct Jet { float w, step, cx; };
Jet jetAt(const Row& r, float x) {
    const float q = x / (float)(kWidth / kPx), w = kPlaces[r.near].wide - kPlaces[r.near].narrower * q, gap = kPlaces[r.near].gap;
    return {w, w + gap - 0.25f * gap * q, floorf(x + 0.5f * w) + 0.5f};
}
float firstOf(const Row& r) { return (float)kLeft - (r.near ? 0.0f : 2.0f); }
// `move`(k, its middle, how high it stands): each jet on its way, once a picture
template <class Move>
void lift(const Row& r, const Move& move) {
    float x = firstOf(r);
    for (int k = 0;; ++k) {
        const Jet j = jetAt(r, x);
        if (j.cx >= (float)kRight) break;
        move(k, j.cx, r.high[k]);
        x += j.step;
    }
}
void row(Canvas& cv, const Row& r, const Moves& moves) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const int base = kPlaces[r.near].base;
    enum { Mist, Stem, Bow, Core, Foot, Crest, Drops, kLayers };
    for (int layer = 0; layer < (r.near && moves.running ? kLayers : Drops); ++layer) {
        if (layer == Core && !moves.running) continue;   // the water stands: no light on its way up, no drop in the air
        float x = firstOf(r);
        for (int k = 0;; ++k) {
            const auto [w, step, cx] = jetAt(r, x);
            if (cx >= (float)kRight) break;   // half a jet is none
            const float h = r.high[k], top = (float)base - h, from = x - 0.5f * (step - w);
            // WIDTH and MONO LOW: from a fall close along the stem to a bow that all but meets the next. It comes from as high and lands as wide
            const float wide = r.wide * unit(1.0f + 2.5f * (octaveOf(cx) - r.mono)), falls = wide < 1.0f ? w * (0.4f + 0.6f * wide) : between(w, step, wide - 1.0f);
            const float run = (float)(moves.runMs % 100000u) * 0.0021f + (float)k * 0.37f, on = run - floorf(run);
            for (int c = nearest(from); c < nearest(from + step); ++c) {
                if (c < kLeft || c >= kRight) continue;
                const float off = fabsf((float)c + 0.5f - cx), out = off / (0.5f * falls);
                float a = 0.0f, b = 0.0f;
                const float fall = fminf(0.42f * h, (r.near ? 1.5f : 0.6f) * falls), line = top + fall * out * out;   // the way the water comes down again
                if (layer == Mist) {            // under the bow, and a low mound where it lands
                    if (out < 0.80f) a = line, b = fminf(line + 0.55f * fall * (1.0f - out * out) + 1.0f, (float)base);
                    if (r.near && off < 0.10f * w + 1.7f) a = fminf(line, top + fall), b = (float)base;   // and an edge down the pillar, for a lane as pale as the house
                } else if (layer == Stem) {     // one strong pillar, a little wider at the foot
                    if (off < (r.near ? 0.10f * w + 0.7f : 0.9f)) a = fminf(line, top + fall), b = (float)base;
                } else if (layer == Bow) {      // over and down on both sides, thinner as it falls
                    if (out < 1.0f) a = line - 0.5f, b = fminf(line + 1.5f + 3.4f * fall * out / falls, (float)base);
                } else if (layer == Core) {     // light goes up the pillar
                    if (r.near && off < 0.8f && h > 5.0f) a = fmaxf((float)base - h * on - 0.34f * h, top + 1.0f), b = fmaxf((float)base - h * on, a);
                } else if (layer == Crest) {    // foam where it turns over
                    if (out < 0.42f) a = line - 1.0f, b = line + 1.0f;
                } else if (layer == Foot) {     // and where it lands
                    const float lands = off / (0.5f * fmaxf(falls, w)), rise = 1.0f - lands * lands * 0.8f;
                    if (rise > 0.0f && h > 4.0f) a = (float)base - 2.4f * rise, b = (float)base;
                } else {                        // a drop on each side goes on where the bow ends
                    const int side = c - nearest(cx - 0.5f), at = nearest(0.5f * falls);
                    const float t = side < 0 ? on : on < 0.5f ? on + 0.5f : on - 0.5f, y = top + fall + 1.0f + t * t * 14.0f;
                    if ((side == at || side == -at) && h > 14.0f && y < (float)base) a = y, b = fminf(y + 2.0f, (float)base);
                }
                lo[c - kLeft] = (int16_t)nearest(a * kPx);
                hi[c - kLeft] = (int16_t)nearest(fmaxf(a, b) * kPx);
                pick[c - kLeft] = 0;
            }
            x += step;
        }
        const uint32_t c = layer == Mist ? r.dark : layer == Stem || layer == Bow || layer == Foot ? r.body : layer == Core ? r.core : r.foam;
        cv.columns(kLeft * kPx, lo, hi, pick, kColumns, c, c, kPx);
    }
    // the part a knob moves: its valves are open
    if (r.turned < 0) return;
    constexpr int kLast = 14;   // the last jet is HIGH's, however high its corner
    const int high = theatre::columnOf(r.meet.high), edges[] = {kLeft, theatre::columnOf(r.meet.low), high < kRight - kLast ? high : kRight - kLast, kRight}, *const x = edges + r.turned;
    cv.fill(x[0] * kPx, base * kPx, (x[1] - x[0]) * kPx, 2 * kPx, kBrass);
}

}  // namespace

void fountains(Canvas& cv, const Heard& heard, const Ensemble& ten, const Eq& to, const Moves& moves) {
    Glide& g = gGlide;
    const float way = heard.opened() ? 1.0f : 1.0f - powf(0.6f, heard.dtMs() * 0.03f);
    for (int i = 0; i < kTones; ++i) g.all[i] += (to.all[i] - g.all[i]) * way, g.lane[i] += (to.lane[i] - g.lane[i]) * way;
    const auto to0 = [&](float& v, float where) { v += (where - v) * way; };
    to0(g.allCut, octaves(to.allCut)), to0(g.laneCut, octaves(to.laneCut)), to0(g.allMono, octaves(to.allMono)), to0(g.laneWide, to.laneWide);
    // LOW CUT: a jet under it sinks to a wet pipe, over an octave and a half
    const auto left = [](float x, float cut) { return cut <= 0.0f ? 1.0f : unit(1.0f + (octaveOf(x) - cut) * (1.0f / 1.5f)); };
    g.runs += ((moves.running ? 1.0f : 0.0f) - g.runs) * way;   // a fountain nobody plays runs low, and a step dimmer; what a knob does to it stays as tall
    const float runs = 0.6f + 0.4f * g.runs;
    // a dB of a knob is seen more than one of the sound: the sound has it too, but it may be silent there
    const auto tall = [&](float db, float size, float tone, float each, float least, float most) { return fminf(fmaxf(least + runs * size * unit((db + 62.0f) * (1.0f / 46.0f)) + each * tone, 2.0f), most); };
    const auto pitchAt = [](float x) { return fminf(fmaxf(x * ((float)Heard::kSpan / (float)(kWidth / kPx)), 0.0f), (float)(Heard::kSpan - 1)); };
    const auto heardAt = [&](int i) { return fmaxf(fmaxf(heard.now(2 * i), heard.now(2 * i + 1)), fmaxf(heard.rest(2 * i), heard.rest(2 * i + 1))); };
    // everything's row is the pale one, up on the terrace behind the lane's; with no lane shown it stands in front, as big as theirs
    const int open = to.turned >= kTones ? to.turned - kTones : -1;
    // a hit lifts the near jets half of what is left a picture, and the far ones by turns, every other jet in one picture and the rest in the next
    const float rises = heard.opened() ? 1.0f : 1.0f - powf(0.5f, heard.dtMs() * 0.03f);
    ++g.n;
    const Row far = {open, to.allMeet, false, 0x5c6890, 0x8c9cbc, 0xc0cce0, 0xdce4ec, g.far, 1.0f, g.allMono};
    lift(far, [&](int k, float x, float& at) {
        if (!heard.opened() && !(((uint32_t)k + g.n) & 1)) return;
        const int i = (int)pitchAt(x);
        float db = -90.0f;
        for (int l = 0; l < cap::kLanes; ++l) db = fmaxf(db, ten.at(l, i) + to.lanes[l].gain);
        at = tall(db, 30.0f, theatre::lift(g.all, spectrum::pitchAt(2.0f * (float)i), to.allMeet), 1.8f, 8.0f, 66.0f) * left(x, g.allCut);
    });
    row(cv, far, moves);
    const uint32_t c = mix(to.lanes[to.shown].c, 0x101428, nearest(255.0f * (0.5f * runs + 0.5f))), foam = 210 - nearest(120.0f * g.runs);
    const Row near = {to.turned < kTones ? to.turned : -1, to.laneMeet, true, mix(c, 0x101428, 130), c, mix(c, 0xffffff, 140), mix(c, 0xffffff, foam), g.near, g.laneWide, 0.0f};
    lift(near, [&](int, float x, float& at) {
        const int i = (int)pitchAt(x);
        const float want = left(x, g.laneCut) * tall(heardAt(i), 41.0f, theatre::lift(g.lane, spectrum::pitchAt(2.0f * (float)i), to.laneMeet), 1.7f, 16.0f, 84.0f);
        at = want > at ? at + (want - at) * rises : want;
    });
    row(cv, near, moves);
}

}  // namespace gfx::scenes
