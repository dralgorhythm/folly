// A tape loop with one moving head, from public technique: the head reads the ring at a speed; a head that leaves the
// spot it was set to is set again after a piece, across a short fade.
#include "engines/Live.h"

#include <math.h>
#include <string.h>

#include "audio/Strip.h"
#include "core/Cold.h"
#include "engines/EngineDsp.h"
#include "lean/LeanDsp.h"

namespace engines {
namespace live {
namespace {

constexpr int kSeg = 32;
constexpr int kFracBits = 12;   // of a sample: 0.4 cents
constexpr int32_t kOne = 1 << kFracBits;
constexpr float kLevel = 1.0f / 32768.0f;
constexpr int kNear = 3;   // samples: a head between two samples reads two ahead
constexpr int kFade = 128;   // a new spot
constexpr int kTurns = 1024;   // TUNE: two heads by turns, 23 ms each
constexpr float kMaxSpeed = 4.0f;
constexpr float kReach = (float)(1 << (31 - kFracBits)) - 512.0f;   // samples: how far behind the input a head may lie
constexpr int32_t kForGood = 1 << 30;

struct Patch {
    const audio::Strip* strip;
    float tune;   // octaves
    float attackN, decayK, releaseK, sus, tail;
    uint8_t always, reverse, when;
};
// Where the head reads: from a sound's own place on the strip, or behind the input, in 1 / kOne samples
struct Head {
    uint32_t mark;   // of a hit: the whole sample it is at
    int32_t at, step;   // from the mark onwards, or behind the input; a sample's change
    uint8_t hit, on;
};
enum Stage : uint8_t { kIdleStage, kAttack, kDecay, kRelease };
struct Voice {   // all-zero is idle
    Head now, old;
    int32_t left, fade, fadeN;   // samples to the next piece; of the crossfade
    float pitch, vel, env, speed, back;
    uint32_t until;   // where the sound ends on the strip (backwards: begins), once `ends`
    dsp::Level lv;
    uint8_t active, stage, oneShot, spot, moved, turning;
    uint8_t open, reverse;   // the lane's open sound, and its way
    uint8_t name;   // the mark a World asked for, 0: none
    uint8_t number;   // the mark that plays
    uint8_t ends;   // the next sound has begun, so this one's end is known
    // the search for the next piece's place: its window on the strip, how far behind that the piece would start, and
    // the best of the lags it has looked at
    uint8_t asked, lags;
    int16_t pick;
    uint32_t was;
    int32_t behind;
    float best;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes && sizeof(Voice) <= (size_t)cap::kVoiceBytes, "over the cap");

constexpr float kBars[] = {0.0f, 1.0f / 16.0f, 1.0f / 8.0f, 0.25f, 0.5f, 1.0f};
constexpr int kTimes = 6;
static_assert(kTimes == HIT1, "a time each");

float perSample(int16_t ms, float sr) {
    return lean::fastExp2(dsp::kLog2Of1e3 / ((float)(ms > 1 ? ms : 1) * 0.001f * sr));
}
extern const ParamDef kParamDefs[kParams];
int16_t asKnob(const int16_t* v, int i);

DBOY_COLD void compile(const int16_t* v, const HitCtx& ctx, void* out) {
    Patch& P = *static_cast<Patch*>(out);
    memset(&P, 0, sizeof P);
    P.strip = ctx.strip;
    P.always = asKnob(v, PLAYS) == ALWAYS;
    P.when = (uint8_t)asKnob(v, WHEN);
    P.reverse = asKnob(v, REVERSE) != 0;
    P.tune = (float)asKnob(v, TUNE) * (0.1f / 12.0f);
    P.attackN = 1.0f / ((float)asKnob(v, ATTACK) * 0.001f * ctx.sampleRate + 48.0f);
    P.decayK = perSample(asKnob(v, DECAY), ctx.sampleRate);
    P.releaseK = perSample(asKnob(v, RELEASE), ctx.sampleRate);
    P.sus = (float)asKnob(v, SUSTAIN) * 0.001f;
    P.tail = (float)(asKnob(v, ATTACK) + asKnob(v, DECAY)) * 0.001f;
}

float barOf(const ModIn& mod) { return mod.bar > 0.0f ? mod.bar : 88200.0f; }   // unknown: 120 BPM

// The sound a hit asks for, 0 the newest, or -1. One that began within half a step doesn't count as the last yet: a
// player on the beat with the step would else get this one or the one before by a hair.
int soundOf(const Voice& v, const audio::Strip& strip, const ModIn& mod, int ago) {
    if (v.name) {
        for (int i = 0; i < strip.marks(); ++i)
            if (strip.mark(i).number == v.name) return i;
        return -1;
    }
    const int32_t young = (int32_t)(barOf(mod) * (1.0f / 32.0f));
    const auto nth = [&](int spot, int n) {
        for (int i = 0; i < strip.marks(); ++i) {
            const audio::Strip::Mark& m = strip.mark(i);
            if ((int32_t)(mod.at - m.at) < young || (spot >= LOW && m.band != spot - LOW)) continue;
            if (n-- == 0) return i;
        }
        return -1;
    };
    const int i = nth(v.spot, v.spot >= LOW ? ago : v.spot - HIT1 + ago);
    return i < 0 && v.spot >= LOW ? nth(HIT1, 0) : i;   // none of that kind
}

// Where the next head goes, so that a turn doesn't jump in phase: how far behind the old one the strip is most like
// what that one reads. Both windows lie kSooner before the two heads, so the search can be over by the turn; it is
// shared out over the calls before it. kLook covers a period down to 86 Hz.
constexpr int kLook = 512, kLookBy = 8, kPoints = 16, kApart = 16, kLags = kLook / kLookBy;
constexpr int kSooner = 192, kShare = kSooner / kLags;   // samples; each kShare of them looks at one lag

void search(Voice& v, const audio::Strip& strip, uint32_t now, int upTo) {
    const int16_t* const ring = strip.ring();
    const uint32_t size = strip.size();
    // what the old head reads may not be in yet, or gone with the room the strip had; in an export the strip stands
    // still, and `now` goes on past its end
    const int32_t old = (int32_t)(now - v.was), next = old + v.behind, past = (int32_t)(now - strip.end()),
                  most = (int32_t)strip.held() + past - kApart * kPoints, least = past > 0 ? past : 0;
    if (old < least || next < least || old > most || next + kLook > most) return;
    float was[kPoints];
    uint32_t i = strip.index(v.was - (uint32_t)(kApart * kPoints));
    for (float& w : was) {
        w = ring[i];
        if ((i += kApart) >= size) i -= size;
    }
    for (; v.lags < upTo; ++v.lags) {
        const int32_t lag = v.lags * kLookBy;
        float sum = 0.0f;
        i = strip.index(v.was - (uint32_t)(v.behind + lag + kApart * kPoints));
        for (const float w : was) {
            sum += w * (float)ring[i];
            if ((i += kApart) >= size) i -= size;
        }
        if (sum > v.best) v.best = sum, v.pick = (int16_t)lag;
    }
}

void turnTo(Voice& v, int fade) {
    v.old = v.now;
    v.fade = v.fadeN = v.old.on ? fade : 0;
    v.now = Head();
    v.now.on = 1;
    v.asked = v.lags = 0;
}

// A sound's head goes on until the sound ends or, while it still comes in, until it has caught up with the input. Asked
// again whenever the speed or the end changes.
void lasts(Voice& v, const audio::Strip& strip, float speed) {
    const float pace = v.ends ? fabsf(speed) : speed - 1.0f;
    const int32_t way =
        speed < 0.0f ? (int32_t)(v.now.mark - v.until) : (int32_t)((v.ends ? v.until : strip.end()) - v.now.mark);
    const float left = (float)way - (float)(kFade * kMaxSpeed);
    v.left = pace <= 0.0f || left >= pace * (float)kForGood ? kForGood : left <= 0.0f ? 0 : (int32_t)(left / pace);
}

bool hitPiece(Voice& v, const Patch& P, const audio::Strip& strip, const ModIn& mod, float speed, int ago) {
    const int i = soundOf(v, strip, mod, ago);
    if (i < 0) return false;
    const audio::Strip::Mark& m = strip.mark(i);
    turnTo(v, kFade);
    v.number = m.number;
    v.ends = i > 0 || P.reverse;
    v.now.hit = 1;
    v.now.mark = m.at;
    v.now.step = (int32_t)(speed * (float)kOne);
    v.until = i > 0 ? strip.mark(i - 1).at : strip.end();
    if (P.reverse) {   // from the sound's end, a bar of it at most
        const uint32_t most = (uint32_t)barOf(mod), len = v.until - m.at;
        v.now.mark += (len < most ? len : most) - (uint32_t)kNear;
        v.until = m.at;
    }
    lasts(v, strip, speed);
    if (v.left < kFade) v.left = kFade;
    return true;
}

void endAtNext(Voice& v, const audio::Strip& strip, float speed) {
    if (!v.now.hit || v.ends || !strip.marks() || strip.mark(0).number == v.number) return;
    int i = 0;
    while (i + 1 < strip.marks() && strip.mark(i + 1).number != v.number) ++i;
    v.until = strip.mark(i).at;
    v.ends = 1;
    lasts(v, strip, speed);
}

// A tuned piece: its length, the crossfade at its end, and the least and the wanted distance behind the input. A piece
// the strip can't hold is halved, so it stays in time.
struct Piece {
    float len = (float)(2 * kTurns), back, need;
    int fade = kTurns;
};
float roomOf(const audio::Strip& strip) {
    return (float)strip.size() - 4.0f * kSeg - (float)(kSooner + kLook + kApart * kPoints);
}
Piece tunedPiece(float back, float speed, float most) {
    Piece p;
    const float apart = fabsf(1.0f - speed);
    while (p.len * apart + kNear + kSeg > most) {
        p.len *= 0.5f;
        p.fade /= 2;
    }
    while (back + p.len * apart > most) back *= 0.5f;
    p.need = speed > 1.0f ? p.len * apart + kNear + kSeg : (float)kNear;
    p.back = back < p.need ? p.need : back;
    return p;
}

// Before each call of a tuned piece reads: its share of the search. now: the strip's place of the call's first sample
void lookAhead(Voice& v, const audio::Strip& strip, uint32_t now, float speed, int n) {
    if (!v.turning || !v.now.on || v.now.hit || v.left > kSooner || v.lags >= kLags) return;
    if (!v.asked) {
        v.asked = 1;
        v.best = 0.0f;
        v.pick = 0;
        const int32_t then = (v.now.at + v.now.step * v.left) >> kFracBits;   // the old head's, at the turn
        v.was = now + (uint32_t)(v.left - then - kSooner);
        v.behind = (int32_t)tunedPiece(v.back, speed, roomOf(strip)).back - then;
    }
    const int upTo = (kSooner - v.left + n) / kShare;
    search(v, strip, now, upTo < kLags ? upTo : kLags);
}

// The next piece of the strip some time ago: where the head starts, how long it reads. i: the sample of the call
void piece(Voice& v, const Patch& P, const audio::Strip& strip, const ModIn& mod, float speed, int i) {
    const bool still = speed == 1.0f;
    float back = v.back, len = 0.0f;
    int fade = kFade;
    const float most = roomOf(strip), reach = most < kReach ? most : kReach;
    if (still)
        while (back > most) back *= 0.5f;
    else if (P.reverse) {
        len = back > 0.0f ? back : barOf(mod) * (1.0f / 16.0f);
        while ((len + (float)kFade) * fabsf(1.0f - speed) + kNear > reach) len *= 0.5f;
    } else {
        const Piece p = tunedPiece(back, speed, most);
        back = p.back, len = p.len, fade = p.fade;
        lookAhead(v, strip, mod.at + (uint32_t)i, speed, kSooner);   // what is left of it
        if (v.lags >= kLags) {
            // from where the old head came to: a bend has moved it since the search began
            const float to = (float)((v.now.at >> kFracBits) + v.behind + v.pick);
            if (to >= p.need && to <= back + (float)(2 * kLook)) back = to;
        }
    }
    turnTo(v, fade);
    v.now.at = P.reverse ? kNear * kOne : (int32_t)back * kOne;
    v.now.step = still ? 0 : (int32_t)((1.0f - speed) * (float)kOne);
    v.left = still ? kForGood : (int32_t)len - (P.reverse ? 0 : fade);
    // an open lane's backwards pieces turn on the beat
    if (P.reverse && v.open && mod.intoBar >= 0.0f) {
        const int32_t in = (int32_t)(mod.intoBar + (float)i) % v.left;
        if (v.left - in > 2 * kFade) v.left -= in;
    }
    v.turning = !still && !P.reverse;
}

Voice& struck(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (!v.active) {
        memset(&v, 0, sizeof v);
        v.active = 1;
    }
    v.stage = kAttack;
    return v;
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx& ctx) {
    const Patch& P = *static_cast<const Patch*>(patch);
    if (!P.strip) return;
    Voice& v = struck(voice);
    v.open = 0;
    v.name = ev.value;
    v.spot = v.name ? (uint8_t)HIT1 : P.when;
    // one of the last sounds follows the note, as a sample does. What comes in now doesn't, or a chord would shift a
    // voice
    v.pitch = v.spot >= HIT1 && !v.name && ev.note >= 0 ? (float)(ev.note - ctx.tonic) * (1.0f / 12.0f) : 0.0f;
    v.pitch += (float)ev.detune * (0.01f / 12.0f);
    v.oneShot = P.sus <= 0.0f || ev.gate == 0;
    v.vel = dsp::velGain(ev.vel);
    v.lv = dsp::Level{};
    v.moved = 1;
    v.turning = 0;
}

void open(void* voice, const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    if (!P.strip) return;
    Voice& v = struck(voice);
    const uint8_t spot = P.when < HIT1 ? P.when : (uint8_t)NOW;   // a last sound would end
    if (!v.open || v.spot != spot || v.reverse != P.reverse) {
        v.moved = 1;
        v.turning = 0;
    }
    v.open = 1;
    v.name = 0;
    v.spot = spot;
    v.reverse = P.reverse;
    v.pitch = 0.0f;
    v.vel = 1.0f;
}

Open opens(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    return !P.always ? Open::No : P.when < HIT1 ? Open::Moves : Open::Adds;
}

void release(void* voice) {
    Voice& v = *static_cast<Voice*>(voice);
    if (v.active && (v.open || !v.oneShot)) v.stage = kRelease;
}

// Adds the head's m samples from the place `now` on, times g and its slope. What isn't in yet (a voice the pool fades
// out is rendered ahead) holds the last sample.
void read(const audio::Strip& strip, uint32_t now, Head& h, float g, float dg, float* out, int m) {
    const int16_t* const ring = strip.ring();
    const uint32_t size = strip.size();
    // the place of the first sample, and the way from one to the next
    int32_t frac, step;
    uint32_t pos;
    if (h.hit) {
        pos = h.mark + (uint32_t)(h.at >> kFracBits);
        frac = h.at & (kOne - 1);
        step = h.step;
    } else {
        pos = now - (uint32_t)((h.at + kOne - 1) >> kFracBits);
        frac = -h.at & (kOne - 1);
        step = kOne - h.step;
    }
    h.at += m * h.step;
    // both ends and the two samples beyond them on the strip, or silence
    const int32_t last = (frac + (m - 1) * step) >> kFracBits;
    const int32_t lo = last < 0 ? last : 0, hi = last > 0 ? last : 0;
    const int32_t behind = (int32_t)(strip.end() - pos);
    if (behind - lo + 1 > (int32_t)strip.held()) return;
    const float whole = strip.whole(pos);
    g *= whole, dg *= whole;
    if (behind - hi < kNear && !(step == kOne && frac == 0 && behind > hi)) {
        const float x = behind > 0 ? (float)ring[strip.index(pos)] : 0.0f;
        for (int k = 0; k < m; ++k, g += dg) out[k] += g * x;
        return;
    }
    uint32_t i = strip.index(pos);
    if (step == kOne && frac == 0) {
        for (int k = 0; k < m;) {
            const int run = (uint32_t)(m - k) < size - i ? m - k : (int)(size - i);
            for (int j = 0; j < run; ++j, ++k) {
                out[k] += g * (float)ring[i + (uint32_t)j];
                g += dg;
            }
            i = 0;
        }
        return;
    }
    int32_t f = frac;
    const bool inside = (int32_t)i + lo >= 1 && (int32_t)i + hi + 2 < (int32_t)size;
    for (int k = 0; k < m; ++k, f += step, g += dg) {
        int32_t j = (int32_t)i + (f >> kFracBits) - 1;
        float a, b, c, d;
        if (inside) {
            const int16_t* const p = ring + j;
            a = p[0], b = p[1], c = p[2], d = p[3];
        } else {
            const auto wrap = [&](int32_t q) {
                return (float)ring[q < 0 ? q + (int32_t)size : q >= (int32_t)size ? q - (int32_t)size : q];
            };
            a = wrap(j), b = wrap(j + 1), c = wrap(j + 2), d = wrap(j + 3);
        }
        const float t = (float)(f & (kOne - 1)) * (1.0f / (float)kOne);
        const float s = 0.5f * (c - a), e = b - c, w = s + e, q = w + e + 0.5f * (d - b);
        out[k] += g * ((((q * t) - (w + q)) * t + s) * t + b);
    }
}

float envelope(Voice& v, const Patch& P, float* out, int n) {
    float peak = 0.0f, e = v.env;
    const float g = v.vel * kLevel;
    for (int i = 0; i < n; ++i) {
        if (v.stage == kAttack) {
            e += P.attackN;
            if (e >= 1.0f) {
                e = 1.0f;
                v.stage = kDecay;
            }
        } else if (v.stage == kDecay) {
            const float s = v.open ? 1.0f : v.oneShot ? 0.0f : P.sus;
            e = s + (e - s) * P.decayK;
        } else e *= P.releaseK;
        out[i] *= e * g;
        const float a = fabsf(out[i]);
        if (a > peak) peak = a;
    }
    v.env = e;
    if (v.stage != kAttack && e < dsp::kTailEnd) v.active = 0;
    return peak;
}

// The head from sample i of the call on.
void look(Voice& v, const Patch& P, const audio::Strip& strip, const ModIn& mod, float speed, int i) {
    v.moved = 0;
    if (v.spot < HIT1) {
        piece(v, P, strip, mod, speed, i);
        return;
    }
    const int ago = mod.listen[0] > 0.0f ? (int)(mod.listen[0] * 31.0f + 0.5f) : 0;
    if (hitPiece(v, P, strip, mod, speed, ago)) return;
    turnTo(v, kFade);
    v.now.on = 0;
    v.left = kForGood;
}

// Moves the head where the bar, WHEN's movers or the pitch have gone since the last call.
void follow(Voice& v, const Patch& P, const audio::Strip& strip, const ModIn& mod, float speed, int n) {
    if (v.spot >= HIT1) {
        if (!v.now.hit || v.moved) return;
        v.now.mark += (uint32_t)(v.now.at >> kFracBits);
        v.now.at &= kOne - 1;
        if (speed != v.speed) {
            v.now.step = (int32_t)(speed * (float)kOne);
            if ((speed < 0.0f) != (v.speed < 0.0f)) v.moved = 1;   // REVERSE turned: from its other end
            else lasts(v, strip, speed);
        }
        if (!P.reverse) endAtNext(v, strip, speed);
        return;
    }
    const float by = mod.listen[0] * (float)(kTimes - 1);
    int spot = v.spot + (int)(by < 0.0f ? by - 0.5f : by + 0.5f);
    spot = spot < 0 ? 0 : spot >= kTimes ? kTimes - 1 : spot;
    const float back = kBars[spot] * barOf(mod);
    if (fabsf(back - v.back) > 1.0f && !v.fade) v.moved = 1;   // once the last one is there
    if (v.moved) v.back = back;
    if ((speed == 1.0f) != (v.speed == 1.0f)) v.moved = 1;
    else if (speed != v.speed) v.now.step = (int32_t)((1.0f - speed) * (float)kOne);
    // a slide up may reach the input, a long one down the strip's end
    const int32_t next = (v.now.at >> kFracBits) + n * v.now.step / kOne;
    if (v.now.step && !v.fade && (next < kNear || next > (int32_t)strip.size() - 4 * kSeg)) v.moved = 1;
}

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float*, int n) {
    const Patch& P = *static_cast<const Patch*>(patch);
    uint32_t alive = 0;
    for (int vi = 0; vi < nv; ++vi) {
        Voice& v = *static_cast<Voice*>(voices[vi]);
        if (!v.active || !P.strip) continue;
        const audio::Strip& strip = *P.strip;
        const float oct = P.tune + v.pitch + mod.bend + mod.listen[1];
        float speed = oct == 0.0f ? 1.0f : lean::fastExp2(oct);
        if (speed > kMaxSpeed) speed = kMaxSpeed;
        if (P.reverse) speed = -speed;
        follow(v, P, strip, mod, speed, n);
        v.speed = speed;
        float out[kSeg] = {};
        for (int i = 0; i < n;) {
            if (v.moved) look(v, P, strip, mod, speed, i);
            else if (v.left <= 0) {
                if (v.now.hit) {   // the sound is over
                    turnTo(v, kFade);
                    v.now.on = 0;
                    v.left = kForGood;
                } else piece(v, P, strip, mod, speed, i);
            }
            int m = n - i;
            if (v.left < m) m = v.left;
            float g = 1.0f, dg = 0.0f;
            const uint32_t at = mod.at + (uint32_t)i;
            lookAhead(v, strip, at, speed, m);
            if (v.fade) {
                if (v.fade < m) m = v.fade;
                dg = 1.0f / (float)v.fadeN;
                const float was = (float)v.fade * dg;
                g = 1.0f - was;
                read(strip, at, v.old, was, -dg, out + i, m);
                v.fade -= m;
            }
            if (v.now.on) read(strip, at, v.now, g, dg, out + i, m);
            if (v.left != kForGood) v.left -= m;
            i += m;
        }
        v.lv.add(envelope(v, P, out, n), n);
        for (int i = 0; i < n; ++i) l[i] += out[i];
        if (!v.now.on && !v.fade && !v.open) v.active = 0;
        if (v.active) alive |= 1u << vi;
        else memset(&v, 0, sizeof v);
    }
    return alive;
}

float level(const void* voice) {
    const Voice& v = *static_cast<const Voice*>(voice);
    return !v.active ? 0.0f : v.open ? 1.0f : v.lv.rising(v.stage == kAttack, v.vel);
}
DBOY_COLD float cost(const void* patch) {
    const Patch& P = *static_cast<const Patch*>(patch);
    if (P.tune != 0.0f && !P.reverse && (P.when < HIT1 || P.always)) return 0.85f;   // it searches for its turns
    return P.tune != 0.0f || P.reverse ? 0.56f
        : P.when >= HIT1               ? 0.45f   // a last sound: between one as it is and one that a note turns
                                       : 0.36f;
}
void shed(void*, uint16_t) {}
DBOY_COLD float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }
void init(void*, const HitCtx&) {}

using core::Display;
constexpr uint8_t kLv = core::kLive;
constexpr const char* kPlays[] = {"ON STEPS", "ALWAYS", nullptr};
constexpr const char* kWhenNames[] = {"NOW",        "STEP AGO",   "2 STEPS AGO", "BEAT AGO",   "2 BEATS AGO",
                                      "BAR AGO",    "LAST HIT",   "2 HITS AGO",  "3 HITS AGO", "4 HITS AGO",
                                      "5 HITS AGO", "6 HITS AGO", "7 HITS AGO",  "8 HITS AGO", "LAST LOW",
                                      "LAST MID",   "LAST HIGH",  nullptr};
static_assert(sizeof kWhenNames / sizeof kWhenNames[0] == kWhens + 1, "a name each");
constexpr const char* kOffOn[] = {"OFF", "ON", nullptr};
const ParamDef kParamDefs[kParams] = {
    {"PLAYS", 0, 1, 0, Display::List, 0, kPlays},
    {"WHEN", 0, kWhens - 1, 0, Display::List, kLv, kWhenNames},
    {"REVERSE", 0, 1, 0, Display::List, kLv, kOffOn},
    {"TUNE", -240, 240, 0, Display::Semis, kLv, nullptr},
    {"ATTACK", 0, 8000, 0, Display::Ms, kLv, nullptr},
    {"DECAY", 5, 16000, 400, Display::Ms, kLv, nullptr},
    {"SUSTAIN", 0, 1000, 1000, Display::Permille, kLv | core::kLowFine, nullptr},
    {"RELEASE", 5, 16000, 60, Display::Ms, 0, nullptr},
};
int16_t asKnob(const int16_t* v, int i) { return dsp::held(kParamDefs[i], v[i]); }
constexpr PageDef kPages[] = {
    {"LIVE", Group::Excite, {PLAYS, WHEN, REVERSE, TUNE, ATTACK, DECAY, SUSTAIN, RELEASE}},
    // the page fills the first three: what it hears is the song's (app/modes/SoundMode.cpp)
    {"LIVE", Group::Body, {kNoParam, kNoParam, kNoParam, TUNE, ATTACK, DECAY, SUSTAIN, RELEASE}},
};

// An open lane holds at full until its note ends, whatever SUSTAIN says: compile and envelope().
DBOY_COLD const char* needs(const int16_t* v, int p) {
    if (v[PLAYS] && v[WHEN] < HIT1) return p == DECAY || p == SUSTAIN ? "PLAYS ON STEPS" : nullptr;
    if (p == DECAY) return dsp::decayNeeds(v[SUSTAIN]);
    return p == RELEASE ? dsp::releaseNeeds(v[SUSTAIN]) : nullptr;
}

}   // namespace

const Preset kPresets[] = {
    {"OPEN", {ALWAYS, NOW, 0, 0, 0, 400, 1000, 60}},        {"CHOPPED", {ON_STEPS, NOW, 0, 0, 0, 400, 1000, 60}},
    {"PLUCKED", {ON_STEPS, NOW, 0, 0, 0, 450, 0, 120}},     {"BACKWARDS", {ON_STEPS, BEAT, 1, 0, 40, 400, 1000, 200}},
    {"LAST BAR", {ON_STEPS, BAR, 0, 0, 0, 400, 1000, 60}},  {"CELLAR", {ON_STEPS, LOW, 0, -120, 0, 700, 200, 300}},
    {"BIRDCAGE", {ON_STEPS, HIGH, 0, 120, 0, 700, 0, 250}}, {"SWELL", {ON_STEPS, TWO_BEATS, 0, 0, 350, 400, 1000, 900}},
};
const int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);

const EngineDesc kDesc = {
    core::unit::Live,
    "LIVE",
    kParamDefs,
    kParams,
    kPages,
    (uint8_t)(sizeof kPages / sizeof kPages[0]),
    sizeof(Patch),
    sizeof(Voice),
    sizeof(Voice),   // the open one
    kOneObject | kMono | kBends | kReadsStrip,
    {{"WHEN", kPerHit | kPerBar, {WHEN, kNoParam}, ListenLaw::Steps, kTimes - 1},
     {"TUNE", kSmooth | kPerHit | kPerBar, {TUNE, kNoParam}, ListenLaw::Add, 120}},
    init,
    compile,
    start,
    release,
    render,
    cost,
    shed,
    tail,
    level,
    presetRows(kPresets),
    needs,
    nullptr,
    {},
    opens,
    open,
};

}   // namespace live
}   // namespace engines
