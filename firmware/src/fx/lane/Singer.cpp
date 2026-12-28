#include <string.h>

#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Match.h"
#include "fx/lane/Singer.h"
#include "fx/lane/Steps.h"
#include "lean/LeanDsp.h"

// SINGER: the lane's own sound, driven till it buzzes, and four voices on harmony notes go through the same three
// formants. VOICES goes from the one to the other. The voices follow the lane's notes in the song's scale; a drum gets
// the harmony of the key's own note, a chord its notes again, moved. VOWEL is the mouth, SAY how far a note moves it
// on, OPEN lets a bright sound open it.
namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { VOICES = kOwn, HARMONY, VOWEL, SAY, OPEN, HOLD, BREATH, kParams };
const char* const kModelNames[] = {"CHOIR"};
const char* const kHarmonyNames[] = {"OCTAVES", "THIRD", "FIFTH", "TRIAD", "SEVENTH", "BELOW"};
constexpr int kOct = 7;
// in steps of a seven-note scale, one a voice; and what each note of a chord moves by
constexpr int8_t kSteps[][kSingers] = {{0, -7, 7, 0},  {2, -5, 0, -7}, {4, -3, 0, -7},
                                       {0, 2, -3, -7}, {2, 4, 6, -7},  {-2, -5, -7, 0}};
constexpr int8_t kMoved[] = {7, 2, 4, 7, 6, -7};
constexpr int kHarmonies = (int)(sizeof(kSteps) / sizeof(kSteps[0]));
static_assert(kHarmonies == (int)(sizeof(kHarmonyNames) / sizeof(kHarmonyNames[0])) &&
                  kHarmonies == (int)sizeof(kMoved),
              "a name and a move for each");
static_assert(Place::kNotes == kSingers, "a voice for each note of a chord");
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 700, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"VOICES", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"HARMONY", 0, kHarmonies - 1, 3, core::Display::List, core::kLive, kHarmonyNames},
    {"VOWEL", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"SAY", 0, 1000, 0, core::Display::Permille, core::kLive, nullptr},
    {"OPEN", 0, 1000, 300, core::Display::Permille, core::kLive, nullptr},
    {"HOLD", 0, 1000, 400, core::Display::Permille, core::kLive, nullptr},
    {"BREATH", 0, 1000, 150, core::Display::Permille, 0, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{VOICES, HARMONY, VOWEL, SAY, OPEN, HOLD, BREATH, WET}};
constexpr int kFormants = 3, kVowels = 5, kStep = 4, kEars = 2;
// A E I O U: tenor to alto, Hz
constexpr float kAt[kVowels][kFormants] = {
    {800, 1150, 2900}, {400, 1700, 2600}, {350, 2200, 3000}, {450, 800, 2830}, {325, 700, 2530}};
constexpr float kLoud[kVowels][kFormants] = {
    {1.0f, 0.55f, 0.22f}, {1.0f, 0.35f, 0.25f}, {1.0f, 0.3f, 0.28f}, {1.0f, 0.45f, 0.12f}, {1.0f, 0.3f, 0.08f}};
struct Formant {
    float g, loud, a1, a2, a3, s1, s2;
};
struct State {
    float sr, phase[kSingers], inc[kSingers], incTo[kSingers];
    Formant f[kFormants];
    float vowel, say, open, fall, breath, said, loud, voice, high, bright, last[kEars];
    float voices, voicesTo, dc, tilt;
    Match match;
    Song song;
    uint8_t notes[Place::kNotes], harmony;
    uint32_t noise;
    bool set;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "SINGER's state");
DBOY_COLD void start(void* p, void*, float sr) {
    State& s = *(State*)p;
    s.sr = sr;
    s.noise = 22222;
    s.match.start();
    for (int k = 0; k < kSingers; ++k) s.phase[k] = 0.23f * (float)k;
}
DBOY_COLD Real real(const int16_t* v, int k) {
    return k == HOLD ? Real{expo(v[HOLD], 30.0f, 3000.0f), In::Ms} : Real{};
}
int stepped(int note, int steps, const Song& song) {   // a note between two steps stays as far over the lower
    // semitones, ten octaves
    const int row = scaleRow(song), pc = (note + 120 - song.key) % 12,
              by = chordStep(row, steps < 0 ? steps + 2 * kOct : steps);
    int at = 0;
    while (at < kOct - 1 && semis(row, at + 1) <= pc) ++at;
    return note + semis(row, at + by) - semis(row, at) - (steps < 0 ? 24 : 0);   // the two octaves again
}
int sung(int k, int harmony, const uint8_t* played, const Song& song) {
    int n = 0;
    while (n < Place::kNotes && played[n]) ++n;
    int note = n > 1 ? stepped(played[k % n], kMoved[harmony], song)
                     : stepped(n ? played[0] : kRootNote + 12 + song.key, kSteps[harmony][k], song);
    while (note > 84) note -= 12;   // a soprano's C, an octave
    return note;
}
void tune(State& s) {
    for (int k = 0; k < kSingers; ++k)
        // they sing at half the rate
        s.incTo[k] = 440.0f * lean::fastExp2(((float)sung(k, s.harmony, s.notes, s.song) - 69.0f) * (1.0f / 12.0f)) *
            (1.0f + 0.0022f * (float)(k - 1)) * 2.0f / s.sr;
}
DBOY_COLD void set(void* p, const int16_t* v, const Song& song) {
    State& s = *(State*)p;
    s.song = song;
    s.harmony = (uint8_t)v[HARMONY];
    s.voicesTo = (float)v[VOICES] * 0.001f;
    tune(s);
    s.vowel = (float)v[VOWEL] * 0.004f;
    s.say = (float)v[SAY] * 0.002f;
    s.open = (float)v[OPEN] * 0.001f;
    s.fall = 1.0f - lean::fastExp2(-1.4427f * (float)kStep * 1000.0f / (real(v, HOLD).x * s.sr));
    s.breath = (float)v[BREATH] * 0.0006f;
    if (s.set) return;
    s.set = true;
    s.voices = s.voicesTo;
    for (int k = 0; k < kSingers; ++k) s.inc[k] = s.incTo[k];
}
// a saw, its corner rounded over the step after it
inline __attribute__((always_inline)) float saw(float& phase, float inc, float inv, float before) {
    float t = phase + inc;
    if (t >= 1.0f) {
        phase = t -= 1.0f;
        const float x = t * inv;
        return 2.0f * t - (x + x - x * x);
    }
    phase = t;
    if (t <= before) return 2.0f * t - 1.0f;
    const float x = (t - 1.0f) * inv;
    return 2.0f * (t - 1.0f) - x * (x + 2.0f);
}
inline __attribute__((always_inline)) float bent(float x) {   // lean::tanhFast, which is a call in code built for size
    x = fmaxf(-3.0f, fminf(x, 3.0f));
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
float process(void* p, void*, const float* l, const float* r, float* ol, float* or_, int n) {
    State& s = *(State*)p;
    // nothing said: back to VOWEL's own, the short way round
    if (s.say == 0.0f) s.said += 0.02f * ((s.said > 0.5f * (float)kVowels ? (float)kVowels : 0.0f) - s.said);
    s.voices += 0.03f * (s.voicesTo - s.voices);
    const float choir = 0.5f * s.voices, own = 0.8f * (1.0f - s.voices);
    float at = s.vowel + s.said;
    at -= (float)kVowels * (float)(int)(at * (1.0f / (float)kVowels));
    const int a = (int)at, b = a + 1 < kVowels ? a + 1 : 0;
    const float m = at - (float)a, open = 1.0f + s.open * (s.bright - 0.3f);
    for (int k = 0; k < kFormants; ++k) {
        Formant& f = s.f[k];
        const float hz = (kAt[a][k] + m * (kAt[b][k] - kAt[a][k])) * (k == 0 ? open : 1.0f),
                    g = lean::fastTanPi(2.0f * hz / s.sr);
        f.g += 0.12f * (g - f.g);
        f.loud += 0.12f * (kLoud[a][k] + m * (kLoud[b][k] - kLoud[a][k]) - f.loud);
        const float q = k == 0 ? 0.14f : 0.09f;
        f.a1 = 1.0f / (1.0f + f.g * (f.g + q));
        f.a2 = f.g * f.a1;
        f.a3 = (k == 1 ? 6.0f : 7.0f) * q * f.loud;
    }
    float inv[kSingers], before[kSingers];
    for (int k = 0; k < kSingers; ++k) {
        s.inc[k] += 0.04f * (s.incTo[k] - s.inc[k]);
        inv[k] = 1.0f / s.inc[k];
        before[k] = 1.0f - s.inc[k];
    }
    const float g0 = s.match.gain;
    s.match.step(n);
    const float dg = (s.match.gain - g0) / (float)n;
    // locals: the output could alias the state
    float pk = 0.0f, trim = g0, high = s.high, dc = s.dc, tilt = s.tilt, voice = s.voice, lastL = s.last[0],
          lastR = s.last[1];
    uint32_t noise = s.noise;
    const float breath = s.breath * (4.0f / 2147483648.0f), wide = 0.12f * s.voices;
    for (int i = 0; i < n; i += kStep) {
        float top = 0.0f, hi = 0.0f;
        for (int j = i; j < i + kStep; ++j) {
            const float x = 0.5f * (l[j] + r[j]);
            top = fmaxf(top, fabsf(x));
            high += 0.15f * (x - high);
            hi = fmaxf(hi, fabsf(x - high));
        }
        s.loud += (top > s.loud ? 0.05f : s.fall) * (top - s.loud);
        s.bright += 0.01f * (hi / (top + 0.002f) - s.bright);
        const float dv = (s.loud - voice) * (2.0f / (float)kStep), even = 0.25f / (s.loud + 0.003f);
        for (int j = i; j < i + kStep; j += 2) {
            float w0 = 0.0f, w1 = 0.0f;
            for (int k = 0; k < kSingers; k += kEars) {
                w0 += saw(s.phase[k], s.inc[k], inv[k], before[k]);
                w1 += saw(s.phase[k + 1], s.inc[k + 1], inv[k + 1], before[k + 1]);
            }
            noise = noise * 1664525u + 1013904223u;
            const float air = (float)(int32_t)noise * breath;
            // its low end down: a mouth shapes harmonics, and a round sound has few
            const float u = (l[j] + r[j] + l[j + 1] + r[j + 1]) * even, buzz = bent(3.0f * u + 0.5f);
            dc += 0.004f * (buzz - dc);
            tilt += 0.18f * (buzz - dc - tilt);
            const float mid = own * (3.0f * (buzz - dc) - 2.0f * tilt) + choir * (w0 + w1) + 0.25f * air;
            float y = 0.0f;
            for (int k = 0; k < kFormants; ++k) {
                Formant& f = s.f[k];
                const float v3 = mid - f.s2, v1 = f.a1 * f.s1 + f.a2 * v3, v2 = f.s2 + f.g * v1;
                f.s1 = 2.0f * v1 - f.s1;
                f.s2 = 2.0f * v2 - f.s2;
                y += f.a3 * v1;
            }
            y = bent(y);
            voice += dv;
            const float side = wide * (w0 - w1);
            trim += 2.0f * dg;
            const float v = voice * 0.95f;
            if (j == i) s.match.hear(0.5f * (l[j] + r[j]), y * v);
            const float ll = (y + side) * v * trim, rr = (y - side) * v * trim;
            pk = fmaxf(pk, fmaxf(fabsf(ll), fabsf(rr)));
            ol[j] = 0.5f * (ll + lastL);
            or_[j] = 0.5f * (rr + lastR);
            ol[j + 1] = lastL = ll;
            or_[j + 1] = lastR = rr;
        }
    }
    s.high = high;
    s.dc = dc;
    s.tilt = tilt;
    s.voice = voice;
    s.last[0] = lastL;
    s.last[1] = lastR;
    s.noise = noise;
    return pk + 0.0f * (s.f[0].s1 + s.f[1].s1 + s.f[2].s1 + s.high + s.dc + s.tilt + s.match.in + s.match.out);
}
// estimated: 1.13 counted, scaled by what the board timed of an earlier loop
float cost(const int16_t*) { return 1.36f; }
void place(void* p, const Place& at) {
    State& s = *(State*)p;
    if (memcmp(s.notes, at.notes, sizeof s.notes)) {
        memcpy(s.notes, at.notes, sizeof s.notes);
        tune(s);
    }
    if (!at.hit) return;
    s.said += s.say;
    if (s.said >= (float)kVowels) s.said -= (float)kVowels;
}
// k: the four voices; the vowel, 0 to 1; the lane's own voice; then the notes played over 128
float level(const void* p, int k) {
    const State& s = *(const State*)p;
    if (k < kSingers) return s.voice * s.voices;
    if (k > kSingers + 1) return (float)s.notes[(k - kSingers - 2) % Place::kNotes] * (1.0f / 128.0f);
    if (k > kSingers) return s.voice * (1.0f - s.voices);
    const float at = (s.vowel + s.said) * (1.0f / (float)kVowels);
    return at - (float)(int)at;
}
const Preset kPresets[] = {
    // WET, MODEL, VOICES, HARMONY, VOWEL, SAY, OPEN, HOLD, BREATH
    {"SING ALONG", {900, 0, 600, 3, 0, 400, 400, 350, 120}},
    {"TALKING BASS", {900, 0, 0, 0, 0, 375, 600, 250, 0}},
    {"EVENSONG", {550, 0, 1000, 4, 0, 0, 300, 650, 250}},
    {"SAYS SOMETHING", {900, 0, 350, 3, 0, 500, 500, 250, 100}},
    {"BASEMENT CHOIR", {750, 0, 850, 5, 600, 150, 200, 600, 200}},
    {"GHOST CHOIR", {500, 0, 1000, 0, 900, 150, 200, 800, 600}},
};
}   // namespace
DBOY_COLD void singerNotes(const int16_t* v, const Song& song, const uint8_t* played, uint8_t* notes) {
    for (int k = 0; k < kSingers; ++k) notes[k] = (uint8_t)sung(k, v[HARMONY], played, song);
}
extern const EffectDesc kSinger;
constexpr EffectDesc kSinger = {core::unit::LaneSinger,
                                "SINGER",
                                kDefs,
                                kParams,
                                kPages,
                                1,
                                Mix::Power,
                                sizeof(State),
                                4,
                                0.2f,
                                {{VOICES, 1000}, {VOWEL, 1000}, {OPEN, 1000}, {HOLD, 1000}},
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
