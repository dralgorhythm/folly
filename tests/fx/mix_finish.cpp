// The mix's own colour and the way from DELAY to REVERB (#1242): DRIVE, BITS and RATE (fx/MixGrit.h) off are bit for bit nothing, a knob turned fast
// never clicks and DRIVE keeps the level; INTO REVERB off changes nothing, up it feeds REVERB with what DELAY gives back, and with no echo it costs none.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "app/FxSettings.h"
#include "fx/FxSection.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, P = fx::FxSection::kSounds;
int fails = 0;
void ok(bool good, const char* what) {
    printf("%s %s\n", good ? "  " : "FAIL", what);
    fails += !good;
}

struct Rig {
    std::vector<uint32_t> lines = std::vector<uint32_t>(cap::kFxLineBytes / sizeof(uint32_t));
    std::unique_ptr<fx::FxSection> s = std::make_unique<fx::FxSection>();
    app::FxSettings f;
    float l[P][kBlock] = {}, r[P][kBlock] = {}, gain[P];
    int at = 0;
    explicit Rig(bool delay) {
        app::defaultFx(f);
        f.send[0][0] = delay ? 127 : 0;   // (send slot A holds DELAY)
        s->setLaneLines(lines.data(), 1);
        s->init(kSr);
        for (float& g : gain) g = 1.0f;
        s->apply(f, 120);
    }
    void turn(int i, int to) { f.punch[i] = (int16_t)to; s->apply(f, 120); }
    // a low tone (its own steps are small: a click stands out) for `sounding` seconds, then silence; both ears' samples one after the other
    template <class Each> std::vector<float> play(float sounding, float seconds, float amp, Each each) {
        std::vector<float> out;
        const int blocks = (int)(seconds * kSr) / kBlock;
        for (int b = 0; b < blocks; ++b, at += kBlock) {
            each(b);
            const bool on = (float)(b * kBlock) < sounding * kSr;
            float *pl[P], *pr[P], ol[kBlock] = {}, orr[kBlock] = {};
            for (int p = 0; p < P; ++p) { pl[p] = l[p]; pr[p] = r[p]; }
            for (int i = 0; i < kBlock; ++i) l[0][i] = r[0][i] = on ? amp * (float)std::sin(6.283185307 * 110.0 * (double)(at + i) / kSr) : 0.0f;
            s->process(pl, pr, gain, on ? 1u : 0u, ol, orr, kBlock);
            for (int i = 0; i < kBlock; ++i) { out.push_back(ol[i]); out.push_back(orr[i]); }
        }
        return out;
    }
    std::vector<float> play(float sounding, float seconds, float amp = 0.25f) { return play(sounding, seconds, amp, [](int) {}); }
};

float loud(const std::vector<float>& v, float from, float to) {
    double e = 0;
    const size_t a = (size_t)(from * kSr) * 2, b = (size_t)(to * kSr) * 2;
    for (size_t i = a; i < b && i < v.size(); ++i) e += (double)v[i] * v[i];
    return (float)(10.0 * std::log10(e / (double)(b - a) + 1e-20));
}
float step(const std::vector<float>& v) {
    float m = 0.0f;
    for (size_t i = 2; i < v.size(); i += 2) m = std::fmax(m, std::fabs(v[i] - v[i - 2]));
    return m;
}

void testGrit() {
    Rig plain(false), back(false);
    const auto a = plain.play(1.0f, 0.5f);
    back.turn(app::kPunchDrive, 90);
    back.turn(app::kPunchBits, 90);
    back.turn(app::kPunchRate, 90);
    const auto g = back.play(1.0f, 0.5f);
    ok(a != g, "DRIVE, BITS and RATE are heard");
    for (const int i : {app::kPunchDrive, app::kPunchBits, app::kPunchRate}) back.turn(i, 0);
    back.play(1.0f, 0.25f);
    plain.play(1.0f, 0.25f);
    ok(back.play(1.0f, 0.5f) == plain.play(1.0f, 0.5f), "turned back to 0 they are bit for bit nothing");

    Rig fast(false), top(false);
    top.turn(app::kPunchDrive, 127);
    const float most = step(top.play(1.0f, 0.5f));
    const float turned = step(fast.play(2.0f, 1.5f, 0.25f, [&](int b) { if (b % 7 == 0) fast.turn(app::kPunchDrive, b / 7 % 2 ? 127 : 0); }));
    printf("   DRIVE thrown between its ends: the biggest step %.4f, at its top %.4f\n", turned, most);
    ok(turned < 1.2f * most, "DRIVE thrown between its ends never clicks");
}

void testInto() {
    Rig off(true), on(true), dry(false);
    on.turn(app::kPunchInto, 127);
    dry.turn(app::kPunchInto, 127);
    const auto a = off.play(0.1f, 3.0f), b = on.play(0.1f, 3.0f);
    ok(off.s->asleep(fx::FxSection::REVERB), "INTO REVERB off: REVERB sleeps");
    ok(loud(b, 0.4f, 3.0f) > loud(a, 0.4f, 3.0f) + 0.5f, "INTO REVERB up: the echoes ring on in REVERB");
    const auto c = dry.play(0.1f, 1.0f);
    ok(dry.s->asleep(fx::FxSection::REVERB), "and with nothing sent to DELAY it wakes nothing");
    // thrown while the echoes sound: no step the echoes didn't have
    Rig fast(true), held(true);
    held.turn(app::kPunchInto, 127);
    const float most = step(held.play(1.5f, 1.5f));
    const float turned = step(fast.play(1.5f, 1.5f, 0.25f, [&](int k) { if (k % 40 == 0) fast.turn(app::kPunchInto, k / 40 % 2 ? 127 : 0); }));
    printf("   INTO REVERB thrown: the biggest step %.4f, held up %.4f\n", turned, most);
    ok(turned < 1.2f * most, "INTO REVERB thrown between its ends never clicks");
}
}  // namespace

int main() {
    testGrit();
    testInto();
    printf(fails ? "\n%d FAILED\n" : "\nall good\n", fails);
    return fails != 0;
}
