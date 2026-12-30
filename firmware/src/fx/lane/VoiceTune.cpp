#include <math.h>
#include <string.h>

#include "app/Theory.h"
#include "core/Cold.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/VoiceTune.h"
#include "lean/LeanDsp.h"

// VOICE TUNE: a voice pulled onto notes, and two more made of it. Pieces of the voice itself, a period apart, are set
// down at another period, so the mouth stays and the pitch moves (PSOLA, from the papers). A sound without a pitch
// passes as it is. The voice is late by one period at most.

namespace fx {
namespace lane {
namespace {
enum Param : uint8_t { TUNES = kOwn, SPEED, MOUTH, HARMONY, LEVEL, WIDTH, kParams };
enum Follow : uint8_t { OfScale, OfChord, OfLane };
const char* const kModelNames[] = {"SET"};
const char* const kFollowNames[] = {"SCALE", "CHORD", "THIS LANE"};
const char* const kHarmonyNames[] = {"OFF", "ABOVE", "BELOW", "EACH SIDE", "TWO ABOVE", "OCTAVE UP", "OCTAVE DOWN"};
const ParamDef kDefs[kParams] = {
    {"WET", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MODEL", 0, 0, 0, core::Display::List, 0, kModelNames},
    {"TUNES TO", 0, 2, 0, core::Display::List, core::kLive, kFollowNames},
    {"SPEED", 0, 1000, 1000, core::Display::Permille, core::kLive, nullptr},
    {"MOUTH", -100, 100, 0, core::Display::Plain, core::kLive, nullptr},
    {"HARMONY", 0, 6, 0, core::Display::List, core::kLive, kHarmonyNames},
    {"LEVEL", 0, 1000, 500, core::Display::Permille, core::kLive, nullptr},
    {"WIDTH", 0, 1000, 600, core::Display::Permille, core::kLive, nullptr},
};
const uint8_t kPages[1][cap::kPageKnobs] = {{TUNES, SPEED, MOUTH, HARMONY, WIDTH, LEVEL, kNoValue, WET}};
// where the two others sing: +-1 a chord note over or under the lead, 2 the next one over the first; +-12 an octave
constexpr int8_t kWays[][2] = {{0, 0}, {1, 0}, {-1, 0}, {1, -1}, {1, 2}, {12, 0}, {-12, 0}};

constexpr int kPiece = 32;   // samples: it thinks this often whatever a block is, so every host sings the same
constexpr float kPieceMs = (float)kPiece / 44.1f;
constexpr int kShift = 20;
constexpr uint32_t kOnce = 1u << kShift;   // a sample of the ring, in a place on it: 2^32 a round
constexpr float kPlace = (float)kOnce, kPart = 1 / kPlace;
constexpr int kRing = 1 << (32 - kShift), kDown = 8;   // the ear hears at 5.5 kHz
constexpr int kLagLo = 6, kTop = 92, kHist = kTop + 4;   // 61 to 930 Hz
struct Line {
    int16_t ring[kRing + kPiece];   // its first piece lies behind its end again
    float hist[2 * kHist];   // what the ear heard, twice, so that every lag lies in one row
    float was[2 * kHist];   // the energy there was then, as well
    float sum[kTop], lead[64];
};
struct Grain {
    uint32_t at, by;
};
struct Voice {
    Grain now, old;
    float t, hop, len;   // 0 to 1 through the hop, samples; how long a grain fades, in hops
    float ratio, late;   // of the pitch; samples
    float l, r, toL, toR;   // how loud on each side
    bool on;   // its grains keep step already
};
struct State {
    Voice v[3];
    const float* lead;
    float lp1, lp2, dc, energy;   // the ear
    float heard, slow, period, sure, may, top;
    float bend, glide, pull, mouth, turned, level, width, mid, tune;   // the aim: semitones, shares
    uint32_t n, topAt;
    uint16_t mask, rest;
    uint8_t follow, way, hist, same, wait, notes[4], chord[4];
    int8_t want, off;
    bool lite, placed, began;
};
static_assert(sizeof(State) <= cap::kFxStateBytes, "state");

DBOY_COLD void start(void* p, void*, float) {
    State& s = *(State*)p;
    s.want = -1;
    for (Voice& v : s.v) v.now.by = v.old.by = kOnce, v.hop = 96, v.len = v.ratio = 1;
}
// SPEED: how long it takes for half of the way. A singer hears it from about 50 ms down, so that is half of the travel
DBOY_COLD Real real(const int16_t* v, int k) {
    const float slow = 0.001f * (float)(1000 - v[SPEED]);
    return k == SPEED ? Real{400.0f * slow * slow * slow, In::Ms} : Real{};
}
DBOY_COLD void set(void* p, const int16_t* v, const Song& g) {
    State& s = *(State*)p;
    if (s.follow != v[TUNES]) s.placed = false;
    s.follow = (uint8_t)v[TUNES];
    s.way = (uint8_t)v[HARMONY];
    const float ms = real(v, SPEED).x;
    s.glide = ms > 0.27f ? 1.0f - lean::fastExp2(-kPieceMs / ms) : 1.0f;
    s.pull = 0.001f * (float)v[WET];
    s.mouth = v[MOUTH] ? lean::fastExp2((float)v[MOUTH] * 0.005f) : 1.0f;
    s.level = 0.001f * (float)v[LEVEL];
    s.width = 0.001f * (float)v[WIDTH];
    uint32_t m = 0;
    const int row = g.scale < app::kScaleCount ? g.scale : 0;
    for (int i = 0; i < app::kScales[row].count; ++i) m |= 1u << (app::kScales[row].deg[i] + g.key) % 12;
    s.mask = m ? (uint16_t)m : 0xFFF;   // no scale: the nearest semitone
}
void place(void* p, const Place& at) {
    State& s = *(State*)p;
    memcpy(s.notes, at.notes, 4);
    memcpy(s.chord, at.chord, 4);
}
void lite(void* p, bool on) { ((State*)p)->lite = on; }

// How like itself the sound is, a lag ago. It forgets in 10 ms, so it needs no window
__attribute__((noinline)) void hear(State& s, Line& L, const float* x) {
    constexpr float k1 = 0.98f, k2 = k1 * k1, k3 = k2 * k1, k4 = k2 * k2;
    float a = s.lp1, b = s.lp2, y[4], e = s.energy, dc = s.dc;
    int h = s.hist;
    for (float& z : y) {
        float acc = 0;
        for (int i = 0; i < kDown; ++i) a += 0.13f * (*x++ - a), b += 0.13f * (a - b), acc += b;
        acc *= 1.0f / kDown;
        dc += 0.045f * (acc - dc);
        z = acc - dc;
        h = h + 1 < kHist ? h + 1 : 0;
        L.hist[h] = L.hist[h + kHist] = z;
        L.was[h] = L.was[h + kHist] = e = e * k1 + z * z;
    }
    s.lp1 = a;
    s.lp2 = b;
    s.dc = dc;
    s.energy = e;
    s.hist = (uint8_t)h;
    // the four at once: four taps slide along what came before, one load a lag
    const float c0 = y[3], c1 = k1 * y[2], c2 = k2 * y[1], c3 = k3 * y[0];
    const float* q = &L.hist[h + kHist - (kLagLo - 2)];
    float p0 = q[0], p1 = q[-1], p2 = q[-2];
    q -= 3;
    for (float *t = L.sum + kLagLo - 2, *const end = L.sum + kTop; t < end; t += 4, q -= 4) {
        const float n0 = q[0], n1 = q[-1], n2 = q[-2], n3 = q[-3];
        t[0] = t[0] * k4 + c0 * p0 + c1 * p1 + c2 * p2 + c3 * n0;
        t[1] = t[1] * k4 + c0 * p1 + c1 * p2 + c2 * n0 + c3 * n1;
        t[2] = t[2] * k4 + c0 * p2 + c1 * n0 + c2 * n1 + c3 * n2;
        t[3] = t[3] * k4 + c0 * n0 + c1 * n1 + c2 * n2 + c3 * n3;
        p0 = n1;
        p1 = n2;
        p2 = n3;
    }
}
// The first lag at which it is nearly as like itself as anywhere, or 0. Then how sure that is
__attribute__((noinline)) void judge(State& s, const Line& L) {
    // kDeep: under 73 Hz the strings of a chord share a period too
    constexpr float kHold = 0.7f, kFresh = 0.82f, kDeep = 0.92f, kNear = 0.88f, kStay = 0.75f;
    const float e = s.energy + 1e-7f, held = s.period > 0 ? s.heard * (1.0f / kDown) : -9.0f,
                wide = 0.06f * held + 1.0f;
    const float* const was = &L.was[s.hist + kHist];
    // a peak is where S / D is over both neighbours, and only the peaks are divided
    struct {
        float r;
        int k;
    } peak[kTop / 2];
    int n = 0;
    float best = 0, s0 = L.sum[kLagLo - 1], d0 = e + was[-(kLagLo - 1)];
    bool rises = false;
    for (int k = kLagLo; k < kTop; ++k) {
        const float s1 = L.sum[k], d1 = e + was[-k];
        const bool up = s1 * d0 > s0 * d1;
        if (rises && !up && s0 > 0) {
            const float r = 2 * s0 / d0;
            peak[n++] = {r, k - 1};
            if (r > best) best = r;
        }
        rises = up;
        s0 = s1;
        d0 = d1;
    }
    int at = 0;
    float r = 0;
    for (int i = 0; i < n && !at; ++i)
        if (peak[i].r > (fabsf((float)peak[i].k - held) < wide ? kStay : kNear) * best) at = peak[i].k, r = peak[i].r;
    const auto lost = [&](float keep) {
        s.sure *= keep;
        if (s.sure < 0.2f) s.period = 0;
    };
    const bool near =
        s.period > 0 && fabsf((float)at - held) < 0.12f * held + 1.0f;   // a far jump has to be as sure as a new word
    if (!at || r < (near ? kHold : at > 74 ? kDeep : kFresh) || s.energy < 2e-5f) {
        s.same = 0;
        return lost(0.7f);
    }
    const float lo = 2 * L.sum[at - 1] / (e + was[1 - at]), hi = 2 * L.sum[at + 1] / (e + was[-at - 1]);
    // between two lags by a parabola, which leans to the middle where a wave is a few lags long: up to 3 cents
    const float d = 0.5f * (lo - hi) / (lo - 2 * r + hi), k = (float)at,
                p = (k + d * (1 + (3.3f - 13.2f * d * d) / (k * k))) * kDown;
    if (!(p > (kLagLo - 1) * kDown && p < kTop * kDown)) return lost(0.7f);   // no number, too: a hop must be one
    const bool on = s.period > 0 && fabsf(p - s.heard) < 0.06f * s.heard;
    if (!on) {   // a new pitch has to be heard a few times running
        s.same = fabsf(p - s.may) < 0.03f * p ? (uint8_t)(s.same + 1) : 0;
        s.may = p;
        if (s.same < 2) return lost(0.8f);
    }
    s.same = 0;
    s.heard = on ? s.heard + 0.5f * (p - s.heard) : p;
    // what it hears is some 12 ms old: it leans the way the pitch goes, or a vibrato is always answered late
    s.slow = on ? s.slow + 0.09f * (s.heard - s.slow) : p;
    s.sure = 1;
    s.period = s.heard + lean::fclamp(s.heard - s.slow, -0.04f * p, 0.04f * p);
}
// The nearest note the mask has. The last one holds on: past a quarter of a tone it lets go at once, a little past the
// middle after 90 ms, so a singer on the edge does not chatter, and one who came in from below is not kept on the wrong
// side
int nearest(State& s, uint32_t mask, float note) {
    int best = -1;
    float far = 99, was = 99;
    const int m = (int)(note + 0.5f);
    for (int k = m - 6; k <= m + 6; ++k)
        if (mask >> ((k + 120) % 12) & 1) {
            const float d = fabsf(note - (float)k);
            if (d < far) far = d, best = k;
            if (k == s.want) was = d;
        }
    const float gain = was - far;
    s.wait = gain > 0.15f ? (uint8_t)(s.wait + 1) : 0;
    if (gain <= 0.5f && s.wait <= 120) return s.want;
    s.wait = 0;
    return best;
}
// The lane's own tune, moved by whole octaves to where the voice is: which ones is chosen as a word begins, or a flat
// voice would break the tune
int tune(State& s, float note, bool fresh) {
    const float n = (float)s.notes[0];
    s.tune = s.tune == 0 ? n : s.tune + 0.0005f * (n - s.tune);   // about the last 1.5 s
    const float o = (s.mid - s.tune) * (1 / 12.0f);
    if (!s.placed || (fresh && fabsf(o - (float)s.off) > 0.8f))
        s.off = (int8_t)lean::floorInt(o + 0.5f), s.placed = true;
    return s.notes[0] + 12 * s.off;
}
DBOY_COLD uint32_t chordOf(const State& s) {
    uint32_t m = 0;
    for (const uint8_t c : s.chord)
        if (c) m |= 1u << c % 12;
    return m ? m : s.mask;
}
// once a piece, so built for size: 0.3 KB for 0.02 units
DBOY_COLD void aim(State& s) {
    const int8_t* const way = kWays[s.way];
    const float e = s.lite ? 0
        : way[1]           ? 0.8f * s.level
                           : s.level,
                all = 1 - 0.2f * e * (float)((way[0] != 0) + (way[1] != 0));
    for (int i = 0; i < 3; ++i) {
        Voice& v = s.v[i];
        const float g = (i == 0           ? 1.0f
                             : way[i - 1] ? 0.7071f * e
                                          : 0.0f) *
            all * (1 / 32768.0f),
                    w = i == 0 ? 0
            : i == 1           ? 0.6f * s.width
                               : -0.6f * s.width;
        v.toL = g * (1 + w);
        v.toR = g * (1 - w);
        v.late = i == 0 ? 0 : (i == 1 ? 480.0f : 750.0f) * s.width;
    }
    if (s.period <= 0) {
        if (s.rest < 28) ++s.rest;
        else s.want = -1;   // 20 ms: a t is not the end of a word
        for (Voice& v : s.v) v.ratio = 1;
        return;
    }
    s.rest = 0;
    const auto midi = [](float period) { return 69.0f + 12.0f * lean::fastLog2(44100.0f / 440.0f / period); };
    const float note = midi(s.period), plain = midi(s.heard);   // the note is chosen without the lean
    const bool fresh = s.want < 0;
    s.mid = s.mid == 0 ? plain : s.mid + 0.0005f * (plain - s.mid);
    const uint32_t chord = chordOf(s);
    const int w = s.follow == OfLane && s.notes[0] ? tune(s, plain, fresh)
                                                   : nearest(s, s.follow == OfChord ? chord : s.mask, plain);
    s.want = (int8_t)w;
    const float need = s.pull * ((float)w - note);
    s.bend = s.glide >= 1 ? need
        : fresh           ? 0.0f
                          : s.bend + s.glide * (need - s.bend);   // the pull is slow, not the note: a vibrato lives
    int far[3] = {};
    tuneOthers(s.way, w, chord, far + 1);
    for (int i = 0; i < 3; ++i) {
        const float off = i == 0 ? 0 : i == 1 ? 0.07f * s.width : -0.07f * s.width;
        const float x = s.v[i].ratio = lean::fastExp2(lean::fclamp(s.bend + (float)far[i] + off, -18, 24) *
                                                      (1 / 12.0f));   // the ring's length, a hop of 12
        if (x < 1)
            s.v[i].toL *= 0.5f + 0.5f / x, s.v[i].toR *= 0.5f + 0.5f / x;   // grains wide apart are a quieter voice
    }
}
// The next grain: whole periods from the last one's middle, so the two add up in step, and as late as it can be. A
// word's first has a pulse in its middle. into: how far past its start it is already, for the hops are not whole
// samples
void next(State& s, Voice& v, uint32_t now, float into) {
    v.old = v.now;
    const uint32_t here = now << kShift;
    const float behind = (float)(here - v.old.at) * kPart;
    v.hop = 96;
    v.len = 1;
    if (s.period <= 0) v.now = {here - (uint32_t)(int32_t)v.late * kOnce, kOnce}, v.on = false;
    else {
        const float p = s.period, sp = s.mouth, hop = p / v.ratio;
        const float last = sp > 1 ? (sp - 1) * 2 * hop : 0;   // a grain read fast must not catch up with what is in
        float lag =
            (v.on ? behind + (float)v.old.by * kPart * into : (float)((int)((now - s.topAt + 64) & (kRing - 1)) - 64)) +
            sp * (hop - into) - last;
        v.on = true;
        lag = last + lag - p * (float)lean::floorInt(lag / p);
        if (v.late > 0) lag += p * (float)lean::floorInt(v.late / p + 0.5f);
        v.now = {here - (uint32_t)(lag * kPlace), sp == 1 ? kOnce : (uint32_t)(sp * kPlace)};
        v.hop = hop;
        if (v.ratio < 1)
            v.len = v.ratio;   // set down wide apart, a grain must still hold one pulse, not two, or nothing moves
    }
    if (v.old.by > kOnce) {   // nor must the old one, that reads on through this hop, however long
        const uint32_t most = (uint32_t)((1.0f + fmaxf(behind - 1.0f, 0.0f) / v.hop) * kPlace);
        if (v.old.by > most) v.old.by = most;
    }
}
// Both grains over m samples. Each fades over the hop times `len`: the new one ends its way up as the hop ends, the old
// one begins its way down as the hop starts. kWhole: read at the speed they came in, each stays between the same two
// samples
template <bool kWhole>
__attribute__((always_inline)) inline float* lay(const int16_t* ring, Voice& v, float* out, int m) {
    uint32_t a = v.now.at, b = v.old.at;
    const uint32_t da = v.now.by, db = v.old.by;
    const float per = 1 / v.len, dt = per / v.hop;
    float up = 1 - (1 - v.t) * per, down = 1 - v.t * per;
    v.t += (float)m / v.hop;
    v.now.at += da * (uint32_t)m;
    v.old.at += db * (uint32_t)m;
    const int16_t *pa = ring + (a >> kShift), *pb = ring + (b >> kShift);
    float fa = (float)(int32_t)(a & (kOnce - 1)) * kPart, fb = (float)(int32_t)(b & (kOnce - 1)) * kPart, a0 = pa[0],
          b0 = pb[0];
    do {
        const float a1 = *++pa, b1 = *++pb, u = fmaxf(up, 0), d = fmaxf(down, 0);
        *out++ = u * u * (3 - 2 * u) * (a0 + fa * (a1 - a0)) + d * d * (3 - 2 * d) * (b0 + fb * (b1 - b0));
        up += dt;
        down -= dt;
        if (kWhole) a0 = a1, b0 = b1;
        else {
            a += da;
            b += db;
            pa = ring + (a >> kShift);
            pb = ring + (b >> kShift);
            fa = (float)(int32_t)(a & (kOnce - 1)) * kPart;
            fb = (float)(int32_t)(b & (kOnce - 1)) * kPart;
            a0 = pa[0];
            b0 = pb[0];
        }
    } while (--m);
    return out;
}
__attribute__((noinline)) void sing(State& s, const int16_t* ring, Voice& v, uint32_t now, float* out) {
    for (int i = 0; i < kPiece;) {
        if (v.t >= 1.0f) {
            const float into = (v.t - 1.0f) * v.hop;
            next(s, v, now + (uint32_t)i, into);
            v.t = into / v.hop;
        }
        int m = (int)((1.0f - v.t) * v.hop) + 1;
        if (m > kPiece - i) m = kPiece - i;
        i += m;
        out = v.now.by == kOnce && v.old.by == kOnce ? lay<true>(ring, v, out, m) : lay<false>(ring, v, out, m);
    }
}
float piece(State& s, Line& L, const float* l, const float* r, float* ol, float* orr, float* lead) {
    float x[kPiece], out[kPiece];
    const uint32_t w = s.n;
    int16_t* const ring = L.ring + w;
    float top = s.top * 0.97f;   // the last pulse, about: where a word's first grain is laid
    for (int i = 0; i < kPiece; ++i) {
        const float v = x[i] = 0.5f * (l[i] + r[i]), a = fabsf(v);
        if (a > top) top = a, s.topAt = w + (uint32_t)i;
        ring[i] = (int16_t)(lean::fclamp(v, -1, 1) * 32767.0f);
    }
    s.top = top;
    if (!w) memcpy(ring + kRing, ring, sizeof(int16_t) * kPiece);
    hear(s, L, x);
    judge(s, L);
    aim(s);
    float pk = 0;
    for (int k = 0; k < 3; ++k) {
        Voice& v = s.v[k];
        if (k && v.l + v.r + v.toL + v.toR < 1e-9f) {
            v.on = false;   // and when it comes back, it comes from what is in then
            v.t = 1;
            v.now = {(w + kPiece) << kShift, kOnce};
            continue;
        }
        if (!k && !s.began) v.l = v.toL, v.r = v.toR, s.began = true;
        sing(s, L.ring, v, w, out);
        // a gain goes a quarter of its way a piece: a knob, a lock or a mover does not click
        const float dl = (v.toL - v.l) * (0.25f / kPiece), dr = (v.toR - v.r) * (0.25f / kPiece);
        float gl = v.l, gr = v.r;
        if (k == 0)
            for (int i = 0; i < kPiece; ++i) {
                const float y = out[i];
                lead[i] = y * (1 / 32768.0f);
                gl += dl;
                gr += dr;
                ol[i] = gl * y;
                orr[i] = gr * y;
                pk = fmaxf(pk, fabsf(ol[i]));
            }
        else
            for (int i = 0; i < kPiece; ++i) gl += dl, gr += dr, ol[i] += gl * out[i], orr[i] += gr * out[i];
        v.l += 0.25f * (v.toL - v.l);
        v.r += 0.25f * (v.toR - v.r);
        if (fabsf(v.l) + fabsf(v.r) < 1e-8f && v.toL == 0) v.l = v.r = 0;
    }
    s.n = (w + kPiece) & (kRing - 1);
    return pk + 0.0f * s.energy;   // not a number once the ear is, so that the host starts it afresh
}
float process(void* p, void* line, const float* l, const float* r, float* ol, float* orr, int n) {
    State& s = *(State*)p;
    Line& L = *(Line*)line;
    float pk = 0;
    for (int i = 0; i < n; i += kPiece) {
        const float k = piece(s, L, l + i, r + i, ol + i, orr + i, L.lead + i);
        if (!(k <= pk)) pk = k;
    }
    s.lead = L.lead;
    return pk;
}
// What WET mixes with is the lead, not the sound that came in: that one is up to a period early and combs with it. So
// WET is how far the voice is pulled, and how loud the others are
void turn(void* p, float* l, float* r, int n, float wet) {
    State& s = *(State*)p;
    constexpr float kMs = 1 / 441.0f;   // it takes 10
    const float most = kMs * (float)n,
                to = s.turned + lean::fclamp((wet < 0.1f ? 10.0f * wet : 1.0f) - s.turned, -most, most),
                d = (to - s.turned) / (float)n;
    float g = s.turned;
    const float* q = s.lead;
    for (int i = 0; i < n; ++i) g += d, l[i] += g * (q[i] - l[i]), r[i] += g * (q[i] - r[i]);
    s.turned = to;
}
DBOY_COLD float level(const void* p, int k) {
    const State& s = *(const State*)p;
    const float period = s.period;
    if (k == kTuneMay) return (float)(s.follow == OfChord ? chordOf(s) : s.mask) * (1 / 4096.0f);
    if (k == kTuneLoud) return s.top;
    if (period <= 0) return 0;
    if (k == kTuneTo) return s.want > 0 ? (float)s.want * (1 / 128.0f) : 0;
    const float in = 69.0f + 12.0f * lean::fastLog2(44100.0f / 440.0f / period);
    if (k == kTuneHeard) return in * (1 / 128.0f);
    if (k < kTuneLead || k > kTuneOther2) return 0;   // another effect's page asked
    const Voice& v = s.v[k - kTuneLead];
    return v.toL + v.toR > 1e-9f ? (in + 12.0f * lean::fastLog2(v.ratio)) * (1 / 128.0f) : 0;
}
const Preset kPresets[] = {
    // WET, MODEL, TUNES TO, SPEED, MOUTH, HARMONY, LEVEL, WIDTH
    {"HARD AND FAST", {1000, 0, OfScale, 1000, 0, 0, 500, 600}},
    {"NOBODY WILL KNOW", {1000, 0, OfScale, 700, 0, 0, 500, 600}},
    {"TWO SISTERS", {1000, 0, OfScale, 800, 0, 1, 700, 500}},
    {"HARBOR CHOIR", {1000, 0, OfScale, 750, -15, 3, 900, 1000}},
    {"SMALL AND BRIGHT", {1000, 0, OfChord, 1000, 70, 5, 350, 300}},
    {"OLD BEAR", {1000, 0, OfScale, 1000, -80, 6, 500, 200}},
    {"SING MY TUNE", {1000, 0, OfLane, 1000, 0, 0, 500, 600}},
};
// counted on a sung note: a voice more, and what MOUTH takes of each
float costOf(const int16_t* v, int others) {
    return (v[WET] < 1000 ? 1.4f : 1.26f) + 0.27f * (float)others + (v[MOUTH] ? 0.11f * (float)(1 + others) : 0.0f);
}
DBOY_COLD float liteCost(const int16_t* v) { return costOf(v, 0); }
DBOY_COLD float cost(const int16_t* v) {
    const int8_t* const way = kWays[v[HARMONY]];
    return costOf(v, !v[LEVEL] ? 0 : (way[0] != 0) + (way[1] != 0));
}
DBOY_COLD const char* needs(const int16_t* v, int k) {
    if ((k == LEVEL || k == WIDTH) && !v[HARMONY]) return "HARMONY";
    return (k == HARMONY || k == WIDTH) && v[HARMONY] && !v[LEVEL] ? "LEVEL" : nullptr;
}
}   // namespace
DBOY_COLD void tuneOthers(int harmony, int note, uint32_t chord, int far[2]) {
    for (int i = 0, from = 0; i < 2; ++i, from = far[0]) {
        const int d = kWays[harmony][i], step = d < 0 ? -1 : 1;
        far[i] = d;
        if (!d || d == 12 || d == -12) continue;
        int k = (d == 2 ? from : 0) + 3 * step;   // the chord's next note, a third away at least
        while (!(chord >> ((note + k + 120) % 12) & 1)) k += step;
        far[i] = k;
    }
}
extern const EffectDesc kVoiceTune;
constexpr EffectDesc kVoiceTune = {core::unit::LaneVoiceTune,
                                   "VOICE TUNE",
                                   kDefs,
                                   kParams,
                                   kPages,
                                   1,
                                   Mix::Blend,
                                   sizeof(State),
                                   sizeof(Line),
                                   0.05f,
                                   {{SPEED, 1000}, {MOUTH, 100}, {HARMONY, 6}, {LEVEL, 1000}, {WIDTH, 1000}},
                                   start,
                                   set,
                                   process,
                                   cost,
                                   kPresets,
                                   sizeof(kPresets) / sizeof(kPresets[0]),
                                   false,
                                   lite,
                                   liteCost,
                                   turn,
                                   nullptr,
                                   real,
                                   place,
                                   level,
                                   true,
                                   needs,
                                   kTuneHeard};
static_assert(fitsCaps(kVoiceTune), "VOICE TUNE fits its unit");
}   // namespace lane
}   // namespace fx
