#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Match.h"
#include "fx/lane/Resonator.h"
#include "lean/LeanDsp.h"

// SINGER for one lane: four voices that sing a chord of the song's key as loud as the lane plays. VOWEL is their mouths, SAY how far a hit moves them on to the next vowel, so a beat
// says something; OPEN lets a bright sound open them. Four saws through three formants an ear shares; NOTE and CHORD are RESONATOR's.
namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { NOTE = kOwn, CHORD, VOWEL, SAY, OPEN, HOLD, BREATH, kParams };
const char* const kModelNames[] = {"CHOIR"};
const char* const kChordNames[] = {"UNISON", "OCTAVES", "FIFTHS", "SUS", "TRIAD", "SEVENTH", "NINTH", "WIDE"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 700, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"NOTE", -7, 14, 0, core::Display::Plain, core::kLive, nullptr},
    {"CHORD", 0, 7, 4, core::Display::List, core::kLive, kChordNames},
    {"VOWEL", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"SAY", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"OPEN", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"HOLD", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"BREATH", 0, 1000, 150, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{NOTE, CHORD, VOWEL, SAY, OPEN, HOLD, BREATH, WET}};
constexpr int kFormants = 3, kVowels = 5, kStep = 4, kEars = 2;
constexpr float kAt[kVowels][kFormants] = {{800, 1150, 2900}, {400, 1700, 2600}, {350, 2200, 3000}, {450, 800, 2830}, {325, 700, 2530}};    // A E I O U: tenor to alto, Hz
constexpr float kLoud[kVowels][kFormants] = {{1.0f, 0.55f, 0.22f}, {1.0f, 0.35f, 0.25f}, {1.0f, 0.3f, 0.28f}, {1.0f, 0.45f, 0.12f}, {1.0f, 0.3f, 0.08f}};
struct Formant { float g, loud, a1, a2, a3, s1, s2; };
struct State {
    float sr, phase[kStrings], inc[kStrings], incTo[kStrings];
    Formant f[kFormants];
    float vowel, say, open, fall, breath, said, loud, voice, high, bright, last[kEars];
    Match match;
    uint32_t noise;
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "SINGER's state");
DBOY_COLD void start(void* p, void*, float sr) { State& s = *(State*)p; s.sr = sr; s.noise = 22222; s.match.start(); for (int k = 0; k < kStrings; ++k) s.phase[k] = 0.23f * (float)k; }
DBOY_COLD Real real(const int16_t* v, int k) { return k == HOLD ? Real{expo(v[HOLD], 30.0f, 3000.0f), In::Ms} : Real{}; }
DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    uint8_t notes[kStrings];
    stringNotes(v, song, notes);
    for (int k = 0; k < kStrings; ++k) s.incTo[k] = 440.0f * lean::fastExp2(((float)notes[k] - 69.0f) * (1.0f / 12.0f)) * (1.0f + 0.0022f * (float)(k - 1)) * 2.0f / s.sr;   // (they sing at half the rate)
    s.vowel = (float)v[VOWEL] * 0.004f;
    s.say = (float)v[SAY] * 0.002f;
    s.open = (float)v[OPEN] * 0.001f;
    s.fall = 1.0f - lean::fastExp2(-1.4427f * (float)kStep * 1000.0f / (real(v, HOLD).x * s.sr));
    s.breath = (float)v[BREATH] * 0.0006f;
    if (s.set) return;
    s.set = true;
    for (int k = 0; k < kStrings; ++k) s.inc[k] = s.incTo[k];
}
inline float edge(float t, float dt, float inv) {   // what rounds a saw's corner
    if (t < dt) { t *= inv; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) * inv; return t * t + t + t + 1.0f; }
    return 0.0f;
}
float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    // The mouths, once a block
    float at = s.vowel + s.said;
    at -= (float)kVowels * (float)(int)(at * (1.0f / (float)kVowels));
    const int a = (int)at, b = a + 1 < kVowels ? a + 1 : 0;
    const float m = at - (float)a, open = 1.0f + s.open * (s.bright - 0.3f);
    for (int k = 0; k < kFormants; ++k) {
        Formant& f = s.f[k];
        const float hz = (kAt[a][k] + m * (kAt[b][k] - kAt[a][k])) * (k == 0 ? open : 1.0f), g = lean::fastTanPi(2.0f * hz / s.sr);
        f.g += 0.12f * (g - f.g);
        f.loud += 0.12f * (kLoud[a][k] + m * (kLoud[b][k] - kLoud[a][k]) - f.loud);
        const float q = k == 0 ? 0.14f : 0.09f;   // one over how sharp
        f.a1 = 1.0f / (1.0f + f.g * (f.g + q)); f.a2 = f.g * f.a1; f.a3 = q * f.loud;
    }
    float inv[kStrings];
    for (int k = 0; k < kStrings; ++k) { s.inc[k] += 0.04f * (s.incTo[k] - s.inc[k]); inv[k] = 1.0f / s.inc[k]; }
    const float g0 = s.match.gain;
    s.match.step(n);
    const float dg = (s.match.gain - g0) / (float)n;
    float pk = 0.0f, trim = g0;
    for (int i = 0; i < n; i += kStep) {
        float top = 0.0f, hi = 0.0f;
        for (int j = i; j < i + kStep; ++j) { const float x = 0.5f * (l[j] + r[j]); top = fmaxf(top, fabsf(x)); s.high += 0.15f * (x - s.high); hi = fmaxf(hi, fabsf(x - s.high)); }
        s.loud += (top > s.loud ? 0.05f : s.fall) * (top - s.loud);
        s.bright += 0.01f * (hi / (top + 0.002f) - s.bright);
        const float dv = (s.loud - s.voice) * (1.0f / (float)kStep);
        for (int j = i; j < i + kStep; j += 2) {
            float w[kEars] = {};
            for (int k = 0; k < kStrings; ++k) {
                float& ph = s.phase[k];
                ph += s.inc[k];
                if (ph >= 1.0f) ph -= 1.0f;
                w[k & 1] += 2.0f * ph - 1.0f - edge(ph, s.inc[k], inv[k]);
            }
            s.noise = s.noise * 1664525u + 1013904223u;
            const float air = (float)(int32_t)s.noise * (1.0f / 2147483648.0f) * s.breath * 4.0f;
            const float mid = 0.25f * (w[0] + w[1] + air);
            float y = 0.0f;
            for (int k = 0; k < kFormants; ++k) {
                Formant& f = s.f[k];
                const float v3 = mid - f.s2, v1 = f.a1 * f.s1 + f.a2 * v3, v2 = f.s2 + f.g * v1;
                f.s1 = 2.0f * v1 - f.s1; f.s2 = 2.0f * v2 - f.s2;
                y += f.a3 * v1 * (k == 1 ? 6.0f : 7.0f);
            }
            s.voice += 2.0f * dv;
            const float side = 0.06f * (w[0] - w[1]);
            trim += 2.0f * dg;
            const float v = s.voice * 0.95f;
            if (j == i) s.match.hear(0.5f * (l[j] + r[j]), y * v);
            const float ll = (y + side) * v * trim, rr = (y - side) * v * trim;
            pk = fmaxf(pk, fmaxf(fabsf(ll), fabsf(rr)));
            ol[j] = 0.5f * (ll + s.last[0]); or_[j] = 0.5f * (rr + s.last[1]);
            ol[j + 1] = s.last[0] = ll; or_[j + 1] = s.last[1] = rr;
        }
    }
    return pk + 0.0f * (s.f[0].s1 + s.f[1].s1 + s.f[2].s1 + s.high + s.match.in + s.match.out);
}
float cost(const int16_t*) { return 1.2f; }
void place(void* p, const Place& at) {
    State& s = *(State*)p;
    if (!at.hit) return;
    s.said += s.say;
    if (s.said >= (float)kVowels) s.said -= (float)kVowels;
}
float level(const void* p, int k) { return k < kStrings ? ((const State*)p)->voice : (((const State*)p)->vowel + ((const State*)p)->said) * 0.2f; }
const Preset kPresets[] = {
    {"EVENSONG", {700, 0, 0, 4, 0, 0, 300, 600, 200}},
    {"SAYS SOMETHING", {800, 0, 0, 2, 0, 500, 500, 250, 100}},
    {"GHOST CHOIR", {600, 0, 7, 7, 900, 150, 200, 850, 600}},
    {"TALKING BASS", {750, 0, -7, 0, 0, 375, 600, 350, 80}},
    {"ROUND", {650, 0, 0, 2, 0, 200, 400, 300, 150}},
};
}  // namespace
extern const EffectDesc kSinger;
constexpr EffectDesc kSinger = {core::unit::LaneSinger, "SINGER", kDefs, kParams, kPages, 1, Mix::Power, sizeof(State), 4, 0.2f,
    {{NOTE, 7}, {VOWEL, 1000}, {OPEN, 1000}, {HOLD, 1000}}, start, set, process, cost, kPresets, sizeof(kPresets) / sizeof(kPresets[0]),
    false, nullptr, nullptr, nullptr, nullptr, real, place, level};
}  // namespace lane
}  // namespace fx
