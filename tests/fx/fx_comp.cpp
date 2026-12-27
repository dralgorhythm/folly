// COMP (fx/FxComp.h) held to what its knobs say: the curve, the two times, the detector's high pass, and that a throw of a knob makes no click.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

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
constexpr float kNoHpf = 20.0f, kKneeDb = 7.5f;   // HPF at its foot; how wide the knee is

// What the curve takes off a level, in dB: nothing under the knee, 1 - 1/ratio of what is over the threshold above it, a parabola between.
float lawDb(float db, float thresh, float ratio) {
    const float over = db - thresh, slope = 1.0f - 1.0f / ratio;
    if (over <= -0.5f * kKneeDb) return 0.0f;
    return over >= 0.5f * kKneeDb ? -slope * over : -slope * (over + 0.5f * kKneeDb) * (over + 0.5f * kKneeDb) / (2.0f * kKneeDb);
}

// The factor a steady level comes out at: a tone of `hz`, or 0 for one that stands still. Louder on the left, and both sides must be turned down alike.
struct Out { float l, r; };
Out steadyAt(const Knobs& k, float level, float hz) {
    fx::FxComp c;
    c.prepare(kSr);
    c.set(true, k.thresh, k.ratio, k.attack, k.release, k.makeup, k.mix, k.hpf);
    double in = 0, l2 = 0, r2 = 0;
    for (int b = 0; b < kBlocks; ++b) {
        float x[kBlock], l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; ++i) {
            x[i] = level * (hz > 0.0f ? (float)std::sin(6.283185307179586 * hz * (b * kBlock + i) / kSr) : 1.0f);
            l[i] = x[i];
            r[i] = 0.25f * x[i];
        }
        c.process(l, r, kBlock);
        if (b < kBlocks * 3 / 4) continue;   // count-ok: the slowest release has settled
        for (int i = 0; i < kBlock; ++i) { in += x[i] * x[i]; l2 += l[i] * l[i]; r2 += r[i] * r[i]; }
    }
    return {(float)std::sqrt(l2 / in), 4.0f * (float)std::sqrt(r2 / in)};
}

bool near(float a, float b, float db) { return std::fabs(20.0f * std::log10(a / b)) < db; }

// THRESH, RATIO, MAKEUP and MIX, on levels from under the knee to full scale
bool curve(Knobs k) {
    k.hpf = kNoHpf;
    bool ok = true;
    float worst = 0.0f;
    for (float over = -9.0f; over <= 40.0f; over += 1.0f) {
        const float db = k.thresh + over;
        if (db > 0.0f) break;
        const float want = 1.0f - k.mix + k.mix * fx::dbToLin(lawDb(db, k.thresh, k.ratio) + k.makeup);
        const Out got = steadyAt(k, fx::dbToLin(db), 0.0f);
        worst = fmaxf(worst, fabsf(20.0f * std::log10(got.l / want)));
        ok = ok && near(got.l, want, 0.02f) && near(got.r, got.l, 0.001f);
    }
    printf("%s %-20s within %.4f dB of its curve\n", ok ? "  " : "FAIL", k.name, worst);
    return ok;
}

// HPF: a tone under it reaches the detector as much quieter as a second-order high pass makes it, and no more of the sound is changed
bool deaf() {
    bool ok = true;
    for (const float hpf : {100.0f, 300.0f, 1000.0f}) {
        constexpr float kLevel = 0.5f;
        const float hz = 0.5f * hpf, w = std::tan(3.1415927f * hz / kSr) / std::tan(3.1415927f * hpf / kSr), let = w * w / std::sqrt(1.0f + w * w * w * w);
        Knobs k = {"", -40, 4, 30, 30, 0, 1, hpf};
        const float got = steadyAt(k, kLevel, hz).l;
        k.hpf = kNoHpf;
        const float want = steadyAt(k, kLevel * let, hz).l, all = steadyAt(k, kLevel, hz).l;
        const bool fits = near(got, want, 0.05f) && !near(got, all, 3.0f);
        printf("%s HPF %.0f: a tone an octave under it is turned down %.2f dB, %.2f by the filter's own curve, %.2f with none\n", fits ? "  " : "FAIL", hpf,
               -20.0f * std::log10(got), -20.0f * std::log10(want), -20.0f * std::log10(all));
        ok &= fits;
    }
    return ok;
}

// ATTACK and RELEASE: the time to 63 % of the way, in dB, when the level steps up and when it falls (which the detector hears a little late)
bool times() {
    bool ok = true;
    for (const float ms : {10.0f, 30.0f, 100.0f, 250.0f}) {
        fx::FxComp c;
        c.prepare(kSr);
        c.set(true, -40.0f, 4.0f, ms, ms, 0.0f, 1.0f, kNoHpf);
        constexpr float kLow = 0.001f, kHigh = 0.5f;
        const float most = lawDb(20.0f * std::log10(kHigh), -40.0f, 4.0f);
        const auto until = [&](float level, bool down, float mark, int n) {   // samples until the gain has passed `mark` dB; n in all
            int at = -1;
            for (int i = 0; i < n; ++i) {
                float l = level, r = level;
                c.process(&l, &r, 1);
                const float db = 20.0f * std::log10(l / level);
                if (at < 0 && (down ? db <= mark : db >= mark)) at = i;
            }
            return (float)at * 1000.0f / kSr;
        };
        const int settled = (int)(kSr * (ms * 0.012f + 0.1f));
        until(kLow, true, 0.0f, settled);
        const float up = until(kHigh, true, most * 0.632f, settled), back = until(kLow, false, most * 0.368f, settled);
        const bool fits = std::fabs(up - ms) < 0.03f * ms + 0.4f && back > ms + 8.0f && back < ms + 14.0f;
        printf("%s %.0f ms: down in %.1f, back in %.1f\n", fits ? "  " : "FAIL", ms, up, back);
        ok &= fits;
    }
    return ok;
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
    for (const Knobs& k : kKnobs) ok &= curve(k);
    ok &= deaf();
    ok &= times();
    ok &= smooth();
    ok &= steady();
    printf("%s fx_comp\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
