#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "lean/LeanDsp.h"

// PHASER for one lane, each side for itself: STAGES all-passes in a row, six of them or fewer, all at one corner that a slow sine moves, added to what went into them. Where the
// row turns a pitch over, once for every two of them on the way up, nothing is left of it: the notches. FEEDBACK puts the row's end back in at its start and leaves the notches where
// they are, so what stands between them grows. It is less for the bass, by just as much as keeps the lane's bottom as loud as it was.
//
// The all-passes keep a one-pole's own state (topology-preserving), so a corner that moves makes them neither ring nor click.
namespace fx {
namespace lane {
namespace {

enum Param : uint8_t { RATE = kOwn, DEPTH, CENTRE, FEEDBACK, WIDTH, TONE, STAGES, kParams };
const char* const kModelNames[] = {"PHASER"};
const char* const kStageNames[] = {"2", "4", "6"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"RATE", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"DEPTH", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
    {"CENTRE", 0, 1000, 460, core::Display::Permille, core::kLive, nullptr},
    {"FEEDBACK", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"WIDTH", 0, 1000, 300, core::Display::Permille, 0, nullptr},
    {"TONE", 0, 1000, 1000, core::Display::Permille, 0, nullptr},
    {"STAGES", 0, 2, 2, core::Display::List, 0, kStageNames},   // count-ok: rows of the list
};
const uint8_t kPages[1][cap::kPageKnobs] = {{RATE, DEPTH, CENTRE, FEEDBACK, WIDTH, TONE, STAGES, WET}};

constexpr int kSides = 2, kStages = 6;
constexpr float kOctaves = 1.6f;     // DEPTH at full takes the corner this far either way
constexpr float kMost = 0.88f;       // FEEDBACK at full
constexpr float kTurn = 1.0f / 1024.0f;   // STAGES: a pair more or less, in this many samples
constexpr float kBassHz = 140.0f;

struct Side { float z[kStages], low, tone, end, g; };   // g: the corner, where the last block left it
struct State {
    Side side[kSides];
    float sr, phase, inc;
    float centre, centreTo, depth, depthTo, fb, fbTo, width, widthTo, tone, toneTo;   // the centre: octaves over 1 Hz
    float bass, level;
    float stages;                // pairs of all-passes: between two numbers while it turns
    int32_t stagesTo;
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "PHASER's state");

void start(void* p, void*, float sr) {
    State& s = *(State*)p;
    s.sr = sr;
    s.bass = corner(kBassHz, sr);
}

DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case RATE: return {expo(v[RATE], 0.05f, 6.0f), In::Hz};
        case CENTRE: return {expo(v[CENTRE], 200.0f, 4000.0f), In::Hz};
        case TONE: return {expo(v[TONE], 700.0f, 20000.0f), In::Hz};
        default: return {};
    }
}

DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    s.inc = real(v, RATE).x / s.sr;
    s.centreTo = lean::fastLog2(real(v, CENTRE).x);
    s.depthTo = (float)v[DEPTH] * 0.001f * kOctaves;
    s.fbTo = (float)v[FEEDBACK] * 0.001f * kMost;
    s.widthTo = (float)v[WIDTH] * 0.0005f;
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.stagesTo = v[STAGES] + 1;
    if (s.set) return;
    s.stages = (float)s.stagesTo;
    s.centre = s.centreTo; s.depth = s.depthTo; s.fb = s.fbTo; s.width = s.widthTo; s.tone = s.toneTo;
}

// The one-pole's gain with its corner where the sweep is at `phase`
float gainAt(const State& s, float phase) {
    const float hz = lean::fastExp2(s.centre + s.depth * lean::fastSinCycles(phase)), g = lean::fastTanPi(fminf(hz / s.sr, 0.3f));
    return g / (1.0f + g);
}

struct Line { float at, by; };   // a value over the block, a sample at a time
// One side; returns its peak. PAIRS of all-passes, or kBetween: on the way from one count to another, `many` of them
constexpr int kBetween = 0;
template <int PAIRS>
float run(Side& s, const float* in, float* out, int n, float to, float bass, float tone, Line fb, Line level, Line many) {
    const float dg = (to - s.g) / (float)n;
    float a = s.z[0], b = s.z[1], c = s.z[2], d = s.z[3], e = s.z[4], f = s.z[5], low = s.low, t = s.tone, y = s.end, g = s.g, pk = 0.0f;
    const auto pass = [&g](float x, float& z) {
        const float v = (x - z) * g, lp = v + z;
        z = lp + v;
        return 2.0f * lp - x;
    };
    for (int i = 0; i < n; ++i) {
        g += dg;
        low += bass * (y - low);
        const float back = fb.at += fb.by, loud = level.at += level.by;
        const float u = in[i] + back * (y - low) + (1.0f - 2.0f * loud) * low;   // (a row that turns nothing gives 2 x loud / (2 x loud): the bass as it was)
        y = pass(pass(u, a), b);
        if (PAIRS == kBetween) {
            const float at = many.at += many.by, two = pass(pass(y, c), d), three = pass(pass(two, e), f);
            y = at < 2.0f ? y + (at - 1.0f) * (two - y) : two + (at - 2.0f) * (three - two);
        }
        if (PAIRS > 1) y = pass(pass(y, c), d);
        if (PAIRS > 2) y = pass(pass(y, e), f);
        t += tone * (loud * (u + y) - t);
        pk = fmaxf(pk, fabsf(t));
        out[i] = t;
    }
    s.z[0] = a; s.z[1] = b; s.z[2] = c; s.z[3] = d; s.z[4] = e; s.z[5] = f;
    s.low = low; s.tone = t; s.end = y; s.g = g;
    return pk + 0.0f * (y + low);   // (fmaxf drops what is not a number: this shows it)
}

float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    const float ease = (float)n * (1.0f / 1024.0f);
    s.centre += ease * (s.centreTo - s.centre);
    s.depth += ease * (s.depthTo - s.depth);
    const float inv = 1.0f / (float)n;
    const Line fb = {s.fb, ease * (s.fbTo - s.fb) * inv};
    s.fb += ease * (s.fbTo - s.fb);
    s.width += ease * (s.widthTo - s.width);
    s.tone += ease * (s.toneTo - s.tone);
    s.phase += s.inc * (float)n;
    if (s.phase >= 1.0f) s.phase -= 1.0f;
    const float a = gainAt(s, s.phase), b = gainAt(s, s.phase + s.width);
    const float was = s.stages, step = kTurn * (float)n;
    s.stages += lean::fclamp((float)s.stagesTo - was, -step, step);
    const float to = (0.5f + 0.07f * s.stages) * lean::fastExp2(0.4f * lean::fastLog2(1.0f - s.fb));   // (FEEDBACK makes the peaks, and each pair a notch more: about as loud on the whole as without)
    if (!s.set) { s.set = true; s.level = to; s.side[0].g = a; s.side[1].g = b; }
    const Line level = {s.level, (to - s.level) * inv};
    s.level = to;
    const Line many = {was, (s.stages - was) * inv};
    const auto side = many.by != 0.0f ? run<kBetween> : s.stagesTo == 3 ? run<3> : s.stagesTo == 2 ? run<2> : run<1>;   // count-ok: pairs
    const float pl = side(s.side[0], l, ol, n, a, s.bass, s.tone, fb, level, many), pr = side(s.side[1], r, or_, n, b, s.bass, s.tone, fb, level, many);
    return fmaxf(pl, pr) + 0.0f * (pl + pr);   // (a side that is not a number shows here too, or the chain would keep it for good)
}

float sweep(const void* p) { return 0.5f + 0.5f * lean::fastSinCycles(((const State*)p)->phase); }

float cost(const int16_t*) { return 1.45f; }   // measured on the board (card K16); 0.83 counted

const Preset kPresets[] = {
    // WET, MODEL, RATE, DEPTH, CENTRE, FEEDBACK, WIDTH, TONE, STAGES
    {"SLOW CLOUDS", {1000, 0, 170, 750, 480, 350, 350, 1000, 2}},   // count-ok: values, as the rows below
    {"SOUL KEYS", {850, 0, 560, 450, 420, 150, 150, 900, 2}},
    {"JET STREAM", {1000, 0, 90, 1000, 560, 900, 500, 1000, 2}},
    {"UNDER WATER", {1000, 0, 700, 600, 250, 600, 1000, 580, 2}},
    {"ONE CLOUD", {1000, 0, 480, 800, 500, 450, 250, 1000, 0}},
};

}  // namespace

extern const EffectDesc kPhaser;
constexpr EffectDesc kPhaser = {
    core::unit::LanePhaser, "PHASER", kDefs, kParams, kPages, 1, Mix::Blend, sizeof(State), 0, 0.1f,
    {{RATE, 1000}, {DEPTH, 1000}, {CENTRE, 1000}, {FEEDBACK, 1000}},   // count-ok: how far a mover takes each
    start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, sweep, real};
static_assert(fitsCaps(kPhaser), "PHASER fits its unit");

}  // namespace lane
}  // namespace fx
