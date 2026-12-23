// FX: what the lane picked is put through, on the paper theatre's stage (gfx/scenes/Theatre.h). The front ridge is the lane's own sound, taken after its
// effects, so what they do to it is seen because it is heard. The page adds only what the ear has and the spectrum has not: a turn seen in the next
// picture, and a little more of it than there is.
#include "gfx/pages/LaneFx.h"

#include <string.h>

#include "engines/ColourParams.h"
#include "gfx/Heard.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Theatre.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
using scenes::nearest;
using spectrum::kPitches;
using theatre::kAcross;

enum { DRIVE, LOW, MID, HIGH, COMP, PUMP, SEND_A, SEND_B, KNOBS };   // the page's knobs, in order

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float within(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }

// LOW, MID and HIGH: how much of a pitch each has, as fx/FxTone.h splits it
struct Parts {
    float low, mid, high;
    explicit Parts(float hz) {
        const float a = hz / 220.0f, b = hz / 3200.0f;
        low = 1.0f / sqrtf(1.0f + a * a);
        high = b / sqrtf(1.0f + b * b);
        mid = a * low * high / b;   // both filters' slopes: what is over the one and under the other
        const float all = low + mid + high;
        low /= all; mid /= all; high /= all;
    }
};
struct Tone {
    float low = 0.0f, mid = 0.0f, high = 0.0f;   // dB
    float at(const Parts& p) const { return low * p.low + mid * p.mid + high * p.high; }
};

// What the page keeps from picture to picture, beside what it has heard
struct Kept {
    Tone heard;          // the tone the sound that stands there was taken with
    float room = 0.0f;   // how much of the lane still rings in REVERB
} gKept;

void blur(float* a, int n, int reach) {   // twice: near enough a bell
    float b[Heard::kSpan];
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < n; ++i) {
            float sum = 0.0f;
            for (int k = -reach; k <= reach; ++k) sum += a[clampi(i + k, 0, n - 1)];
            b[i] = sum / (float)(2 * reach + 1);
        }
        memcpy(a, b, sizeof(float) * (size_t)n);
    }
}

// The heights of a sheet from kSpan columns of them, `aside` art pixels to the right
void across(const float* a, uint8_t* h, int aside = 0) {
    constexpr int kEach = kAcross / Heard::kSpan;
    for (int x = 0; x < kAcross; ++x) {
        const float at = ((float)(x - aside) - 1.5f) / (float)kEach;
        const int i = (int)floorf(at);
        const float u = at - (float)i, p = i < 0 ? 0.0f : a[i < Heard::kSpan ? i : Heard::kSpan - 1], q = i + 1 < 0 ? 0.0f : a[i + 1 < Heard::kSpan ? i + 1 : Heard::kSpan - 1];
        h[x] = (uint8_t)clampi(nearest(p + (q - p) * u), 0, theatre::kTallest);
    }
}

float tall(float db) { return 60.0f * within((db + 66.0f) / 44.0f, 0.0f, 1.35f); }   // art pixels

}  // namespace

const Backdrop* laneFxBackdrop(const Ui& ui) { return theatre::inColour(views::backdropOf(core::unit::Theatre), kPartHex[ui.part()]); }

void drawLaneFx(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const int lane = ui.part(), source = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1);
    const uint32_t c = kPartHex[lane];
    int16_t v[col::kParams];
    for (int i = 0; i < col::kParams; ++i) v[i] = (int16_t)ui.fxLaneColour(i);
    if (!ui.lockOpen()) ui.easedColour(v);
    float k[KNOBS];
    for (int i = 0; i < KNOBS; ++i) k[i] = FxMode::kLane[i] < 0 ? 0.0f : (float)v[FxMode::kLane[i]] * 0.001f;
    if (lane == source) k[PUMP] = 0.0f;

    // ---- the sound
    uint8_t now[kPitches];
    if (f.scope) spectrum::of(f.scope, f.scopeHead, now);
    const Heard heard(0x7ea70000u | (uint32_t)lane, f.nowMs, f.scope ? now : nullptr);
    if (heard.opened()) gKept = Kept{};
    const Tone tone{15.0f * k[LOW], 15.0f * k[MID], 15.0f * k[HIGH]};
    if (heard.opened()) gKept.heard = tone;
    if (heard.loud()) {
        const float u = unit(heard.dtMs() / 90.0f);
        gKept.heard = {gKept.heard.low + (tone.low - gKept.heard.low) * u, gKept.heard.mid + (tone.mid - gKept.heard.mid) * u, gKept.heard.high + (tone.high - gKept.heard.high) * u};
    }
    const Tone more{1.45f * tone.low - gKept.heard.low, 1.45f * tone.mid - gKept.heard.mid, 1.45f * tone.high - gKept.heard.high};
    const bool leans = more.low != 0.0f || more.mid != 0.0f || more.high != 0.0f;
    const auto lean = [&](float at) { return leans ? more.at(Parts(spectrum::pitchAt(at))) : 0.0f; };
    const float dip = k[PUMP] * f.duck, hot = unit((k[DRIVE] - 0.2f) * 1.6f), bow = 1.0f - 0.35f * dip;

    float delay = 0.0f, reverb = 0.0f, chorus = 0.0f;
    for (int s = 0; s < cap::kSendSlots; ++s) {
        const int effect = clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1);
        float& to = effect == SLOT_DELAY ? delay : effect == SLOT_REVERB ? reverb : chorus;
        to = k[SEND_A + s];
    }

    // ---- the front ridge: worked out first, as the rest goes behind it
    uint8_t h[kAcross];
    float peak = 0.0f, last = 0.0f;
    for (int i = 0; i < kPitches; ++i) {
        const float a = heard.now(i), b = heard.rest(i), at = tall((a > b ? a : b) + lean((float)i)) * (1.0f - 0.2f * unit(2.0f * delay)) * bow;
        h[2 * i] = (uint8_t)nearest(i ? 0.25f * last + 0.75f * at : at);   // two columns a pitch
        if (i) h[2 * i - 1] = (uint8_t)nearest(0.75f * last + 0.25f * at);
        last = at;
        peak = at > peak ? at : peak;
    }
    h[kAcross - 1] = (uint8_t)nearest(last);
    int rail = 0;
    if (k[COMP] > 0.0f) {   // loud hits flatten against the bar, quiet ones come up to it
        const float top = 78.0f - 34.0f * k[COMP], lift = peak > 12.0f ? powf(top / peak, 0.92f * k[COMP]) : 1.0f;
        for (int x = 0; x < kAcross; ++x) h[x] = (uint8_t)nearest(fminf((float)h[x] * lift, top));
        rail = theatre::kBase - nearest(top);
    }
    for (int x = 0; x < kAcross; ++x) h[x] = h[x] < theatre::kTallest ? h[x] : (uint8_t)theatre::kTallest;

    theatre::sun(cv, dip, 1.6f * k[PUMP], kPartHex[source]);
    theatre::Stage stage(cv);
    const uint32_t cool = mix(0x121a3a, c, 140), body = mix(0x5c1822, cool, nearest(255.0f * hot * sqrtf(hot)));
    int lit0 = 0, lit1 = 0;
    if (f.active >= LOW && f.active <= HIGH && f.turnMs < 900) {   // the part of the range the knob moves
        const auto column = [](float hz) { return clampi(nearest(2.0f * (float)kPitches / 8.6179f * log2f(hz / spectrum::kFrom)), 0, kAcross); };
        lit0 = f.active == LOW ? 0 : column(f.active == MID ? 220.0f : 3200.0f);
        lit1 = f.active == HIGH ? kAcross : column(f.active == LOW ? 220.0f : 3200.0f);
    }
    stage.front(h, {body, mix(0xffe88c, mix(theatre::kPaper, cool, 153), nearest(255.0f * hot)), hot > 0.4f ? 2 : 1}, hot, 54, lit0, lit1);

    // ---- behind it: echoes and mist, and the lane's own slow body where they leave room
    float a[Heard::kSpan];
    uint8_t back[kAcross];
    const uint32_t far = mix(0xd6ffaa, c, 97);
    const float in = unit((peak - 14.0f) / 40.0f) * reverb;
    const float decay = (float)fxReal(fxDef(FX_REVERB, 1), pj.fx.reverb[1]) * 1000.0f;   // count-ok: DECAY
    gKept.room = fmaxf(in, gKept.room * expf(-3.4f * heard.dtMs() / fmaxf(decay, 200.0f)));   // (half its fall: what the eye takes for as loud)
    const auto mist = [&](int n) {
        if (reverb <= 0.0f) return;
        const float shown = soft(6.0f * (reverb - 0.1f * (float)(n - 1)) + 0.4f) * unit(4.0f * reverb);
        for (int i = 0; i < Heard::kSpan; ++i) a[i] = heard.rest(2 * i);
        blur(a, Heard::kSpan, 7);
        for (int i = 0; i < Heard::kSpan; ++i) a[i] = shown * (1.0f + (2.0f + 4.5f * gKept.room) * unit((a[i] + 72.0f) / 30.0f));
        across(a, back);
        stage.bank(back, theatre::kBase - 12 - 12 * n, n, f.moves.runMs, mix(0xecc4c8, 0xfce6d8, 41 * (n - 1)));
    };
    const int most = reverb > 0.0f ? 2 : 3;   // two effects share the room there is
    if (chorus > 0.0f)   // its copies swim beside the sound
        for (int n = 1; n <= 2; ++n) {
            heard.past(40u * (uint32_t)n, a);
            for (int i = 0; i < Heard::kSpan; ++i) a[i] = (tall(a[i] + lean(2.0f * (float)i)) * 0.9f + 9.0f * (float)n) * soft(2.0f * chorus) * bow;
            blur(a, Heard::kSpan, n);
            across(a, back, nearest((n == 1 ? 9.0f : -9.0f) * scenes::swaying(f.moves.runMs, 2300, (float)n)));
            const uint32_t e = mix(0xfcbe88, far, 115 * (n - 1));
            stage.ridge(back, {e, mix(theatre::kPaper, e, 130)});
        }
    const uint32_t apart = (uint32_t)nearest((float)delayMs(pj.fx.delay[0], pj.fx.delay[1], f.tp.bpm ? f.tp.bpm : 120));   // count-ok: MODE and TIME
    const float again = 0.3f + 0.6f * (float)pj.fx.delay[2] / 127.0f;                                                      // count-ok: FEEDBACK
    float left = 1.0f;
    for (int n = 1; n <= 3; ++n) {   // count-ok: as many as can be told apart
        if (delay > 0.0f && n <= most && apart * (uint32_t)n <= Heard::kReachMs) {
            heard.past(apart * (uint32_t)n, a);
            float loudest = 0.0f;
            const float size = unit(2.4f * delay) * unit(2.5f * left) * powf(0.8f, (float)n);
            for (int i = 0; i < Heard::kSpan; ++i) {
                const float up = 60.0f * within((a[i] + lean(2.0f * (float)i) + 57.0f) / 31.0f, 0.0f, 1.2f) * size;
                a[i] = (up + (7.0f + 13.0f * (float)n) * soft(up / 16.0f)) * bow;   // the further back, the higher on the stage; it comes up from under it
                loudest = up > loudest ? up : loudest;
            }
            blur(a, Heard::kSpan, n);
            across(a, back, 17 * n);
            const uint32_t e = mix(0xff7846, mix(0xfcbe88, far, n == 1 ? 0 : n == 2 ? 115 : 217), nearest(64.0f * hot));
            stage.ridge(back, {e, mix(0xfffce2, e, 90 + nearest(150.0f * unit(loudest / 36.0f))), loudest > 16.0f ? 2 : 1});
        }
        left *= again;
        mist(n);
    }
    if (const float alone = 1.0f - unit(5.0f * (delay + chorus)); alone > 0.02f)
        for (int n = 0; n < 2; ++n) {   // count-ok: two slow sheets
            for (int i = 0; i < Heard::kSpan; ++i) a[i] = heard.rest(2 * i) + 4.0f + lean(2.0f * (float)i);
            blur(a, Heard::kSpan, n ? 5 : 3);
            for (int i = 0; i < Heard::kSpan; ++i) a[i] = (tall(a[i]) * (n ? 0.62f : 0.8f) * bow + (n ? 17.0f : 9.0f)) * alone;
            across(a, back);
            const uint32_t s = n ? mix(0xeeb096, c, 158) : mix(0x245470, c, 128);
            stage.ridge(back, {s, mix(0xffecd6, s, 107)});
        }

    // ---- over it
    theatre::sparks(cv, h, hot, f.moves.runMs);
    if (k[COMP] > 0.0f) theatre::bar(cv, rail, c, h);
    if (f.active == PUMP && lane == source) says(cv, "THIS IS THE KICK");
    else if (f.active == PUMP && !lanePlaysOn(pj, ui.pattern(), source)) says(cv, "NO KICK YET");
}

}  // namespace gfx::page
