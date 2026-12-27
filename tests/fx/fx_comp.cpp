// COMP (fx/FxComp.h) against the compressor it replaced (nemesis::dsp::CompEffect as its Bus voicing, a peak detector, the gain worked out every 8 samples),
// with MIX and MAKEUP blended here as they were: every corner of the knobs plays as it did, so no song that uses COMP moved.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <nemesis/dsp/CompEffect.h>

#include "fx/FxComp.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, kBlocks = 2756;   // count-ok: two seconds of the board's blocks

struct Knobs { const char* name; float thresh, ratio, attack, release, makeup, mix, hpf; };

float dbOf(double part, double whole) { return (float)(10.0 * std::log10((part + 1e-30) / (whole + 1e-30))); }

// a hit every eighth at 120 BPM over a bass note, wider than it is loud on one side
void sound(int at, float* l, float* r) {
    static uint32_t rng;
    static float env;
    if (at == 0) { rng = 7; env = 0.0f; }
    for (int i = 0; i < kBlock; ++i) {
        if ((at + i) % 5513 == 0) env = 0.8f;
        env *= 0.9996f;
        rng = rng * 1664525u + 1013904223u;
        const float x = env * (float)(int32_t)rng * 4.6e-10f, b = 0.25f * std::sin(6.2831853f * 55.0f * (float)(at + i) / kSr);
        l[i] = x + b;
        r[i] = 0.4f * x + b;
    }
}

constexpr float kAsSong = 0.35f;   // sound() at a whole song's level

bool asBefore(const Knobs& k) {
    nemesis::dsp::CompEffect was;
    was.prepare(kSr, kBlock);
    was.setType((int)nemesis::dsp::CompEffect::Type::Bus);
    was.setPeakDetector(5.0f);
    was.setAsAsked(true);
    was.setSaturationEnabled(false);
    was.setMixPercent(100.0f);
    was.setMakeupDb(0.0f);
    was.setKneeDb(6.0f);
    was.setControlStep(8);   // count-ok: the step it ran at
    was.setThresholdDb(k.thresh);
    was.setRatio(k.ratio);
    was.setAttackMs(k.attack);
    was.setReleaseMs(k.release);
    was.setSidechainHpHz(k.hpf);
    fx::FxComp now;
    now.prepare(kSr);
    now.set(true, k.thresh, k.ratio, k.attack, k.release, k.makeup, k.mix, k.hpf);
    const float g = fx::dbToLin(k.makeup);
    double apart = 0, loud = 0;
    for (int b = 0; b < kBlocks; ++b) {
        float dl[kBlock], dr[kBlock], wl[kBlock], wr[kBlock], l[kBlock], r[kBlock];
        sound(b * kBlock, dl, dr);
        for (int i = 0; i < kBlock; ++i) { wl[i] = l[i] = dl[i]; wr[i] = r[i] = dr[i]; }
        was.process(wl, wr, kBlock);
        now.process(l, r, kBlock);
        if (b < kBlocks / 8) continue;   // count-ok: ACTIVE has faded in
        for (int i = 0; i < kBlock; ++i) {
            const float a = dl[i] * (1.0f - k.mix) + wl[i] * g * k.mix, c = dr[i] * (1.0f - k.mix) + wr[i] * g * k.mix;
            apart += (l[i] - a) * (l[i] - a) + (r[i] - c) * (r[i] - c);
            loud += a * a + c * c;
        }
    }
    const float db = dbOf(apart, loud);
    constexpr float kSame = -75.0f;
    printf("%s %-30s %.1f dB under the sound\n", db < kSame ? "  " : "FAIL", k.name, db);
    return db < kSame;
}

// Any block size plays the same, and a knob thrown across its travel moves no sample further than the sound itself does.
bool smooth() {
    fx::FxComp whole, bits;
    for (fx::FxComp* c : {&whole, &bits}) { c->prepare(kSr); c->set(true, -30.0f, 4.0f, 5.0f, 120.0f, 12.0f, 1.0f, 60.0f); }
    bool same = true;
    for (int b = 0; b < 200; ++b) {
        float l[kBlock], r[kBlock], x[kBlock], y[kBlock];
        sound(b * kBlock, l, r);
        for (int i = 0; i < kBlock; ++i) { x[i] = l[i]; y[i] = r[i]; }
        whole.process(l, r, kBlock);
        for (int i = 0; i < kBlock; i += 11) { const int n = kBlock - i < 11 ? kBlock - i : 11; bits.process(x + i, y + i, n); }   // count-ok: no step's multiple
        for (int i = 0; i < kBlock; ++i) same = same && l[i] == x[i] && r[i] == y[i];
    }
    float last = 0.0f, most = 0.0f;
    fx::FxComp c;
    c.prepare(kSr);
    for (int b = 0; b < 400; ++b) {   // on a steady level every jump is the gain's own
        c.set(b % 100 < 50, -30.0f, 4.0f, 5.0f, 120.0f, b % 40 < 20 ? 0.0f : 24.0f, b % 60 < 30 ? 0.0f : 1.0f, 20.0f);
        float l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.1f;
        c.process(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) { if (b) most = fmaxf(most, fabsf(l[i] - last)); last = l[i]; }
    }
    const bool ok = same && most < 0.01f;   // (the way from 0.1 to 0.8 at once is 0.7)
    printf("%s any block size plays the same; ACTIVE, MIX and MAKEUP thrown about step by %.4f at most\n", ok ? "  " : "FAIL", most);
    return ok;
}
// MOST from the top to the foot is about as loud, wherever THRESH stands: MAKEUP gives way by what MOST leaves in. At NO LIMIT it changes nothing.
bool steady() {
    bool ok = true;
    for (const float thresh : {-18.0f, -30.0f, -40.0f, -50.0f})
        for (const float ratio : {2.0f, 4.0f}) {
            float lo = 1e9f, hi = -1e9f;
            for (const float most : {1.0f, 3.0f, 6.0f, 12.0f, 18.0f, 1e9f}) {
                fx::FxComp c;
                c.prepare(kSr);
                c.set(true, thresh, ratio, 0.3f, 100.0f, 10.0f, 1.0f, 60.0f, most);
                double sum = 0;
                for (int b = 0; b < kBlocks; ++b) {
                    float l[kBlock], r[kBlock];
                    sound(b * kBlock, l, r);
                    for (int i = 0; i < kBlock; ++i) { l[i] *= kAsSong; r[i] *= kAsSong; }
                    c.process(l, r, kBlock);
                    if (b >= kBlocks / 8) for (int i = 0; i < kBlock; ++i) sum += l[i] * l[i] + r[i] * r[i];   // count-ok: ACTIVE has faded in
                }
                const float db = dbOf(sum, 1.0);
                lo = fminf(lo, db); hi = fmaxf(hi, db);
            }
            const bool fits = hi - lo < 2.5f;
            printf("%s MOST at THRESH %.0f, %.0f:1: %.1f dB from the quietest to the loudest\n", fits ? "  " : "FAIL", thresh, ratio, hi - lo);
            ok &= fits;
        }
    return ok;
}
}  // namespace

int main() {
    static const Knobs kKnobs[] = {
        {"as it comes", -18, 4, 0.3f, 100, 10, 1, 60},
        {"slow and gentle", -22, 1.5f, 30, 1000, 0, 1, 60},
        {"half mixed", -26, 4, 5, 120, 6, 0.5f, 100},
        {"everything held", -60, 100, 0.1f, 10, 24, 1, 20},
        {"deaf to the bass", -40, 20, 1, 50, 0, 1, 300},
    };
    bool ok = true;
    for (const Knobs& k : kKnobs) ok &= asBefore(k);
    ok &= smooth();
    ok &= steady();
    printf("%s fx_comp\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
