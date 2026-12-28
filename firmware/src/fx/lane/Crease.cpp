#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Match.h"
#include "lean/LeanDsp.h"

// CREASE: a wavefolder. The sound is brought to one loudness, folded and given its own loudness back, so a soft note is
// as creased as a hard one. UNFOLD right: a hit lands crumpled and smooths out over TIME; left: it starts smooth. HALF
// turns every other wave over first: an octave down. Against aliasing each sample is the fold's mean from the last
// sample to this one.
namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { FOLD = kOwn, UNFOLD, TIME, LEAN, EDGE, KEEP_LOW, TONE, kParams };
enum Model { PAPER, HALF, kModels };
const char* const kModelNames[] = {"PAPER", "HALF"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, kModels - 1, PAPER, core::Display::List, 0, kModelNames},
    {"FOLD", 0, 1000, 450, core::Display::Permille, core::kLive, nullptr},
    {"UNFOLD", -1000, 1000, 800, core::Display::Bipolar, core::kLive, nullptr},
    {"TIME", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"LEAN", -1000, 1000, 0, core::Display::Bipolar, core::kLive, nullptr},
    {"EDGE", 0, 1000, 150, core::Display::Permille, 0, nullptr},
    {"KEEP LOW", 0, 1000, 0, core::Display::Permille, 0, nullptr},
    {"TONE", 0, 1000, 800, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[kModels][cap::kPageKnobs] = {{FOLD, UNFOLD, TIME, LEAN, EDGE, TONE, KEEP_LOW, WET},
                                                  {FOLD, UNFOLD, TIME, LEAN, EDGE, TONE, KEEP_LOW, WET}};
constexpr int kStep = 4;
constexpr float kMostFolds = 8.0f, kQuiet = 0.002f, kSteep = 0.26f;
struct State {
    float sr, fold, unfold, fall, lean, edge, keep, tone, half;
    float loud, ride, gain, at, low, side, lp, dc, steep, sub, flip, turned, in;
    float leanTo, edgeTo, keepTo, toneTo, halfTo;
    Match match;
    bool up, set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "CREASE's state");
DBOY_COLD void start(void* p, void*, float sr) {
    State& s = *(State*)p;
    s.sr = sr;
    s.flip = s.turned = 1.0f;
    s.gain = 0.25f;
    s.match.start();
}
DBOY_COLD Real real(const int16_t* v, int k) {
    switch (k) {
        case TIME: return {expo(v[TIME], 30.0f, 3000.0f), In::Ms};
        case KEEP_LOW: return {expo(v[KEEP_LOW], 20.0f, 800.0f), In::Hz};
        case TONE: return {expo(v[TONE], 500.0f, 16000.0f), In::Hz};
        default: return {};
    }
}
DBOY_COLD void set(void* p, const int16_t* v, const Song&) {
    State& s = *(State*)p;
    s.fold = (float)v[FOLD] * 0.001f * kMostFolds;
    s.unfold = (float)v[UNFOLD] * 0.001f;
    s.fall = 1.0f - lean::fastExp2(-1.4427f * (float)kStep * 1000.0f / (real(v, TIME).x * s.sr));
    s.leanTo = (float)v[LEAN] * 0.00025f;
    s.edgeTo = (float)v[EDGE] * 0.001f;
    s.keepTo = v[KEEP_LOW] == 0 ? 0.0f : corner(real(v, KEEP_LOW).x, s.sr);
    s.toneTo = corner(real(v, TONE).x, s.sr);
    s.halfTo = v[MODEL] == HALF ? 1.0f : 0.0f;
    if (s.set) return;
    s.set = true;
    s.half = s.halfTo;
    s.lean = s.leanTo;
    s.edge = s.edgeTo;
    s.keep = s.keepTo;
    s.tone = s.toneTo;
}
// Places are in rounds: 0 at 0, up to 1 at a quarter. A fold is `edge` of a triangle and `soft` of a sine.
// its antiderivative, whose mean over a round is 0, so whole rounds add nothing
inline float overFold(float q, float edge, float soft) {
    // w: the triangle's. The sine's, -cos / 2 pi, is a polynomial in it (error 1e-8)
    const float c = q + 0.25f, r = c - __builtin_floorf(c) - 0.5f, w = r - 2.0f * r * fabsf(r), a = fabsf(w);
    return w * (edge + soft * (0.999997914f + a * (2.00016308f + a * (1.41634631f + a * 0.558482766f))));
}
inline float foldAt(float q, float edge, float soft) {
    // the sine of its quarter round, as lean::fastSinCycles
    const float c = q + 0.25f, w = 1.0f - 4.0f * fabsf(c - __builtin_floorf(c) - 0.5f), a = w * w;
    return w *
        (edge +
         soft *
             (1.57079633f + a * (-0.645963828f + a * (0.0796902012f + a * (-0.00467455237f + a * 0.000151862663f)))));
}
float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    float pk = 0.0f, at = s.at, low = s.low, lp = s.lp, dc = s.dc, sub = s.sub, turned = s.turned, gain = s.gain,
          in = s.in;
    float tone = s.tone, keep = s.keep;
    s.keep += 0.02f * (s.keepTo - s.keep);
    s.tone += 0.02f * (s.toneTo - s.tone);
    const float dTone = (s.tone - tone) * (float)kStep / (float)n, dKeep = (s.keep - keep) * (float)kStep / (float)n;
    const float trim0 = s.match.gain;
    s.match.step(n);
    const float dTrim = (s.match.gain - trim0) / (float)n;
    float trim = trim0;
    float edge = s.edge, soft = 1.0f - edge, overA = overFold(at, edge, soft);
    for (int i = 0; i < n; i += kStep) {
        constexpr float kEase = 0.012f;
        if (fabsf(s.edgeTo - s.edge) > 1e-4f) {
            s.edge += kEase * (s.edgeTo - s.edge);
            edge = s.edge;
            soft = 1.0f - edge;
            overA = overFold(at, edge, soft);
        }
        tone += dTone;
        keep += dKeep;
        const float dLean = kEase * 0.25f * (s.leanTo - s.lean);
        float lean = s.lean;
        s.half += s.halfTo > s.half ? fminf(0.002f, s.halfTo - s.half) : fmaxf(-0.002f, s.halfTo - s.half);
        s.lean += 4.0f * dLean;
        const bool halves = s.half > 0.0f;
        float top = 0.0f;
        for (int j = i; j < i + kStep; ++j) top = fmaxf(top, fabsf(l[j] + r[j]));
        top *= 0.5f;
        const float was = s.loud;
        s.loud += (top > s.loud ? 0.3f : 0.0012f) * (top - s.loud);
        s.ride -= s.fall * s.ride;
        const float way = s.unfold >= 0.0f ? s.ride : 1.0f - s.ride, much = fabsf(s.unfold);
        const float folds = s.fold * (1.0f - much + much * way);
        // a high note takes fewer: a fold needs a few samples
        const float most = fminf(0.25f + 0.5f * folds, kSteep / (s.steep + 0.001f));
        s.steep *= 0.994f;
        // a quarter of a round: the wave's top is the fold's
        const float gainTo = gain + 0.02f * (most - gain), dg = (gainTo - gain) * (1.0f / (float)kStep);
        const float dl = (s.loud - was) * (0.8f / (float)kStep);
        float loud = 0.8f * was, steep = 0.0f;
        const float even = 1.0f / (s.loud + kQuiet);
        for (int j = i; j < i + kStep; ++j) {
            in = 0.55f * in + 0.225f * (l[j] + r[j]);   // the very top would fold into false tones
            const float x = in;
            low += keep * (x - low);
            float u = (x - low) * even;
            if (halves) {
                sub += 0.02f * (u - sub);
                if (sub > 0.04f) {
                    if (!s.up) {
                        s.up = true;
                        s.flip = -s.flip;
                    }
                } else if (sub < -0.04f) s.up = false;
                turned += 0.02f * (s.flip - turned);
                u += s.half * ((1.6f * fabsf(sub) + 0.4f * u) * turned - u);
            }
            gain += dg;
            loud += dl;
            lean += dLean;
            const float to = gain * u + lean, d = to - at;
            steep = fmaxf(steep, fabsf(d));
            const float over = overFold(to, edge, soft);
            float y;
            if (fabsf(d) > 0.004f) y = (over - overA) / d;
            else y = foldAt(0.5f * (to + at), edge, soft);
            at = to;
            overA = over;
            dc += 0.001f * (y - dc);
            lp += tone * ((y - dc) * loud - lp);
            trim += dTrim;
            const float o = lp * trim + low;
            pk = fmaxf(pk, fabsf(o));
            // a little under: what it shares with the lane adds up at half WET
            if (j == i) s.match.hear(0.92f * (x - low), lp);
            const float side = 0.5f * (l[j] - r[j]);
            ol[j] = o + side;
            or_[j] = o - side;
        }
        s.steep = fmaxf(s.steep, steep / (gain + 0.01f));
    }
    s.at = at;
    s.low = low;
    s.lp = lp;
    s.dc = dc;
    s.sub = sub;
    s.turned = turned;
    s.gain = gain;
    s.in = in;
    return pk + 0.0f * (s.at + low + lp + dc + sub + s.match.in + s.match.out);
}
// estimated: 1.02 and 0.85 counted, scaled by what the board timed of an earlier loop
float cost(const int16_t* v) { return v[MODEL] == HALF ? 1.53f : 1.27f; }
void place(void* p, const Place& at) {
    if (at.hit) ((State*)p)->ride = 1.0f;
}
float level(const void* p, int k) { return k == 0 ? (((const State*)p)->gain - 0.25f) * (2.0f / kMostFolds) : 0.0f; }
const Preset kPresets[] = {
    {"PAPER PLANE", {1000, PAPER, 500, 1000, 480, 0, 150, 0, 800}},
    {"BUD", {1000, PAPER, 600, -1000, 520, 0, 150, 0, 800}},
    {"HALF THE SHEET", {1000, HALF, 300, 1000, 560, 0, 100, 0, 650}},
    {"TIN", {700, PAPER, 700, 700, 300, 300, 900, 300, 850}},
    {"CRANE", {800, PAPER, 360, -1000, 430, 0, 100, 0, 750}},
    {"CRUSHED CAN", {1000, PAPER, 620, -1000, 350, 0, 250, 250, 700}},
};
}   // namespace
extern const EffectDesc kCrease;
constexpr EffectDesc kCrease = {core::unit::LaneCrease,
                                "CREASE",
                                kDefs,
                                kParams,
                                kPages,
                                kModels,
                                Mix::Power,
                                sizeof(State),
                                4,
                                0.1f,
                                {{FOLD, 1000}, {UNFOLD, 1000}, {LEAN, 1000}, {TIME, 1000}},
                                start,
                                set,
                                process,
                                cost,
                                kPresets,
                                sizeof(kPresets) / sizeof(kPresets[0]),
                                false,
                                nullptr,
                                nullptr,
                                nullptr,
                                nullptr,
                                real,
                                place,
                                level};
}   // namespace lane
}   // namespace fx
