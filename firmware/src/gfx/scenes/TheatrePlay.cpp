#include "gfx/scenes/TheatrePlay.h"

#include <string.h>

namespace gfx {
namespace theatre {
namespace {

using scenes::nearest;
using spectrum::kPitches;
constexpr int kSpan = Heard::kSpan;
constexpr float kLowHz = 220.0f, kHighHz = 3200.0f;   // fx/FxTone.h's corners
constexpr float kMore = 0.45f;                         // a tone is seen this much more than it is heard

float within(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float unit(float v) { return within(v, 0.0f, 1.0f); }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
int whole(float v, int lo, int hi) { const int n = nearest(v); return n < lo ? lo : n > hi ? hi : n; }
float tall(float db) { return 60.0f * within((db + 66.0f) / 44.0f, 0.0f, 1.35f); }   // art pixels
int columnOf(float hz) { return whole((float)kAcross / 8.6179f * log2f(hz / spectrum::kFrom), 0, kAcross); }

// How far a tone lifts a pitch: each part has its share of it
float lift(const float db[Play::kParts], float hz) {
    const float a = hz / kLowHz, b = hz / kHighHz, low = 1.0f / sqrtf(1.0f + a * a), high = b / sqrtf(1.0f + b * b), mid = a * low / sqrtf(1.0f + b * b);
    return (db[0] * low + db[1] * mid + db[2] * high) / (low + mid + high);   // count-ok: the three parts
}

// What is kept from picture to picture, beside what was heard
struct {
    float tone[Play::kParts] = {};   // the tone the sound that stands there was taken with
    float room = 0.0f;               // how much still rings
} gKept;

void blur(float* a, int reach) {   // twice: near enough a bell
    float b[kSpan];
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < kSpan; ++i) {
            float sum = 0.0f;
            for (int k = -reach; k <= reach; ++k) sum += a[i + k < 0 ? 0 : i + k < kSpan ? i + k : kSpan - 1];
            b[i] = sum / (float)(2 * reach + 1);
        }
        memcpy(a, b, sizeof b);
    }
}

// The heights of a sheet from kSpan columns of them, `aside` art pixels to the right. What comes in at the side slopes down to the stage.
void across(const float* a, uint8_t* h, int aside = 0) {
    constexpr int kEach = kAcross / kSpan;
    constexpr float kFoot = 0.7f;
    for (int x = 0; x < kAcross; ++x) {
        const float at = ((float)(x - aside) - 1.5f) / (float)kEach;
        const int i = (int)floorf(at);
        const float u = at - (float)i, end = i < 0 ? a[0] : a[kSpan - 1];
        const float v = i < 0 ? end - kFoot * (float)kEach * -at : i + 1 < kSpan ? a[i] + (a[i + 1] - a[i]) * u : end - kFoot * (float)kEach * (at - (float)(kSpan - 1));
        h[x] = (uint8_t)whole(v, 0, kTallest);
    }
}

struct Scene {
    const Heard& heard;
    const Play& p;
    float more[Play::kParts];   // what the page adds to the tone the sound has
    bool leans = false;
    float bow, hot;
    float a[kSpan];
    uint8_t h[kAcross];

    float lean(float pitch) const { return leans ? lift(more, spectrum::pitchAt(pitch)) : 0.0f; }

    void echo(Stage& stage, const Back& b, int n, uint32_t far) {   // the n-th, from 1
        const float ms = b.ms * (float)n;
        if (ms > (float)Heard::kReachMs) return;
        float left = 1.0f, loudest = 0.0f;
        for (int i = 1; i < n; ++i) left *= b.again;
        const float size = unit(2.4f * b.amount) * unit(2.5f * left) * powf(0.8f, (float)n);
        heard.past((uint32_t)ms, a);
        for (int i = 0; i < kSpan; ++i) {
            const float up = 60.0f * within((a[i] + lean(2.0f * (float)i) + 60.0f) / 40.0f, 0.0f, 1.35f) * size;
            a[i] = (up + (7.0f + 13.0f * (float)n) * soft(up / 16.0f)) * bow;   // the later, the higher on the stage; it comes up from under it
            loudest = up > loudest ? up : loudest;
        }
        if (loudest < 1.0f) return;
        blur(a, n);
        across(a, h, 17 * n);   // count-ok: a step to the side, in art pixels
        const uint32_t e = mix(0xff7846, mix(0xfcbe88, far, n == 1 ? 0 : n == 2 ? 115 : 217), nearest(64.0f * hot));
        stage.ridge(h, {e, mix(0xfffce2, e, 90 + nearest(150.0f * unit(loudest / 36.0f))), loudest > 16.0f ? 2 : 1});
    }
    void mist(Stage& stage, const Back& b, int n) {
        const float shown = soft(6.0f * (b.amount - 0.1f * (float)(n - 1)) + 0.4f) * unit(4.0f * b.amount);
        for (int i = 0; i < kSpan; ++i) a[i] = heard.rest(2 * i);
        blur(a, 7);
        for (int i = 0; i < kSpan; ++i) a[i] = shown * (1.0f + (2.0f + 4.5f * gKept.room) * unit((a[i] + 72.0f) / 30.0f));
        across(a, h);
        stage.bank(h, kBase - 12 - 12 * n, n, p.moves.runMs, mix(0xecc4c8, 0xfce6d8, 41 * (n - 1)));   // count-ok: a step up the stage, in art pixels
    }
    void swim(Stage& stage, const Back& b, uint32_t far) {   // a chorus: two copies beside the sound, to and fro
        for (int n = 1; n <= 2; ++n) {
            heard.past(40u * (uint32_t)n, a);
            for (int i = 0; i < kSpan; ++i) a[i] = (tall(a[i] + lean(2.0f * (float)i)) * 0.9f + 9.0f * (float)n) * soft(2.0f * b.amount) * bow;
            blur(a, n);
            const float way = scenes::swaying(p.moves.runMs, (uint32_t)within(b.ms, 700.0f, 9000.0f), (float)n);
            across(a, h, nearest((n == 1 ? 10.0f : -10.0f) * way));
            const uint32_t e = mix(0xfcbe88, far, 115 * (n - 1));
            stage.ridge(h, {e, mix(kPaper, e, 130)});
        }
    }
    void body(Stage& stage, float room) {   // the sound itself, slow and soft, two sheets back. They sink when something else needs the place
        for (int n = 0; n < 2 && room > 0.02f; ++n) {   // count-ok: the two
            for (int i = 0; i < kSpan; ++i) a[i] = heard.rest(2 * i) + 4.0f + lean(2.0f * (float)i);
            blur(a, n ? 5 : 3);
            for (int i = 0; i < kSpan; ++i) a[i] = (tall(a[i]) * (n ? 0.62f : 0.8f) * bow + (n ? 17.0f : 9.0f)) * room;
            across(a, h);
            const uint32_t c = n ? mix(0xeeb096, p.c, 158) : mix(0x245470, p.c, 128);
            stage.ridge(h, {c, mix(0xffecd6, c, 107)});
        }
    }
};

}  // namespace

void play(Canvas& cv, const Heard& heard, const Play& p) {
    if (heard.opened()) gKept.room = 0.0f;
    const float follows = heard.opened() ? 1.0f : heard.loud() ? unit(heard.dtMs() / 90.0f) : 0.0f;   // the sound shown is about a tenth of a second long
    Scene s{heard, p, {}, false, 1.0f - 0.35f * p.dip, unit(p.heat), {}, {}};
    for (int i = 0; i < Play::kParts; ++i) {
        gKept.tone[i] += (p.tone[i] - gKept.tone[i]) * follows;
        s.more[i] = (1.0f + kMore) * p.tone[i] - gKept.tone[i];
        s.leans = s.leans || fabsf(s.more[i]) > 0.01f;
    }
    float echo = 0.0f, swim = 0.0f, room = 0.0f;
    const Back* rings = nullptr;
    for (const Back& b : p.back) {
        if (b.kind == Back::Echo) echo = fmaxf(echo, b.amount);
        if (b.kind == Back::Swim) swim = fmaxf(swim, b.amount);
        if (b.kind == Back::Room && b.amount > room) room = b.amount, rings = &b;
    }

    // ---- the front ridge: worked out first, as the rest goes behind it
    uint8_t h[kAcross];
    float peak = 0.0f, last = 0.0f;
    for (int i = 0; i < kPitches; ++i) {
        const float now = heard.now(i), rest = heard.rest(i), at = tall((now > rest ? now : rest) + s.lean((float)i)) * (1.0f - 0.2f * unit(2.0f * echo)) * s.bow;
        if (i) h[2 * i - 1] = (uint8_t)nearest(0.75f * last + 0.25f * at);   // two columns a pitch
        h[2 * i] = (uint8_t)nearest(i ? 0.25f * last + 0.75f * at : at);
        last = at;
        peak = at > peak ? at : peak;
    }
    h[kAcross - 1] = (uint8_t)nearest(last);
    int rail = 0;
    if (p.comp > 0.0f) {   // loud hits flatten against the bar, quiet ones come up to it
        const float top = 78.0f - 34.0f * p.comp, by = peak > 12.0f ? powf(top / peak, 0.92f * p.comp) : 1.0f;
        for (uint8_t& v : h) v = (uint8_t)nearest(fminf((float)v * by, top));
        rail = kBase - nearest(top);
    }
    const int step = p.step > 1 ? p.step : 1, block = p.block > 1 ? p.block : 1;
    for (int x = 0; x < kAcross; ++x) h[x] = (uint8_t)whole((float)((h[x - x % block] + step / 2) / step * step), 0, kTallest);

    sun(cv, p.dip, 1.6f * p.pump, p.pumps);
    Stage stage(cv);
    const uint32_t cool = mix(0x121a3a, p.c, 140), body = mix(0x5c1822, cool, nearest(255.0f * s.hot * sqrtf(s.hot)));
    const int lit0 = p.turned == 1 ? columnOf(kLowHz) : p.turned == 2 ? columnOf(kHighHz) : 0, lit1 = p.turned == 0 ? columnOf(kLowHz) : p.turned == 1 ? columnOf(kHighHz) : p.turned == 2 ? kAcross : 0;
    stage.front(h, {body, mix(0xffe88c, mix(kPaper, cool, 153), nearest(255.0f * s.hot)), s.hot > 0.4f ? 2 : 1}, s.hot, 54, lit0, lit1);   // count-ok: from where snow lies

    // ---- behind it, from the front to the back
    const uint32_t far = mix(0xd6ffaa, p.c, 97);
    if (rings) gKept.room = fmaxf(unit((peak - 14.0f) / 40.0f) * room, gKept.room * expf(-3.4f * heard.dtMs() / fmaxf(rings->ms, 200.0f)));   // (half its fall: what the eye takes for as loud)
    for (const Back& b : p.back) if (b.kind == Back::Swim && b.amount > 0.0f) s.swim(stage, b, far);
    constexpr int kRows = 3;
    for (int n = 1; n <= kRows; ++n) {
        for (const Back& b : p.back) if (b.kind == Back::Echo && b.amount > 0.0f && (n < kRows || !rings)) s.echo(stage, b, n, far);   // two effects share the room there is
        if (rings) s.mist(stage, *rings, n);
    }
    s.body(stage, 1.0f - unit(5.0f * (echo + swim)));

    // ---- over it
    sparks(cv, h, s.hot, p.moves.runMs);
    if (p.comp > 0.0f) bar(cv, rail, p.c, h);
}

}  // namespace theatre
}  // namespace gfx
