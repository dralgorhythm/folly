// The mix's own colour and the way from DELAY to REVERB (#1242): DRIVE, BITS and RATE (fx/MixGrit.h) off are bit for bit nothing, a knob turned fast
// never clicks and DRIVE keeps the level; INTO REVERB off changes nothing, up it feeds REVERB with what DELAY gives back, and with no echo it costs none.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "app/FxParams.h"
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

// The rest of EQ, and FILTER's KEEP LOW and GRIT MIX: each does what it says, at rest nothing runs, and none clicks however fast it is turned
struct Voice { float hz, side; };   // side: the right ear against the left, -1 all width
std::vector<float> ring(Rig& g, Voice v, float seconds, const std::function<void(int)>& each = {}) {
    std::vector<float> out;
    for (int b = 0, n = (int)(seconds * kSr) / kBlock; b < n; ++b, g.at += kBlock) {
        if (each) each(b);
        float *pl[P], *pr[P], ol[kBlock] = {}, orr[kBlock] = {};
        for (int p = 0; p < P; ++p) { pl[p] = g.l[p]; pr[p] = g.r[p]; }
        for (int i = 0; i < kBlock; ++i) { g.l[0][i] = 0.25f * (float)std::sin(6.283185307 * v.hz * (double)(g.at + i) / kSr); g.r[0][i] = v.side * g.l[0][i]; }
        g.s->process(pl, pr, g.gain, 1u, ol, orr, kBlock);
        for (int i = 0; i < kBlock; ++i) { out.push_back(ol[i]); out.push_back(orr[i]); }
    }
    return out;
}
float after(std::initializer_list<std::pair<int, int>> knobs, Voice v) {   // dB against the sound with nothing turned
    Rig a(false), b(false);
    for (const auto& [i, to] : knobs) b.turn(i, to);
    return loud(ring(b, v, 1.0f), 0.5f, 1.0f) - loud(ring(a, v, 1.0f), 0.5f, 1.0f);
}
void testLows() {
    using namespace app;
    constexpr int kTop = 127, kMid = 59;   // count-ok: LOW CUT at 123 Hz, MONO LOW and KEEP LOW at 89
    const float under = after({{kPunchLowCut, kMid}}, {40.0f, 1.0f}), over = after({{kPunchLowCut, kMid}}, {1000.0f, 1.0f});
    printf("   LOW CUT at 123 Hz: %.1f dB at 40 Hz, %.1f at 1 kHz\n", under, over);
    ok(under < -17.0f && over > -0.3f, "LOW CUT takes out what is under it, 12 dB an octave, and leaves the rest");
    const float wide = after({{kPunchMonoLow, kTop}}, {60.0f, -1.0f}), high = after({{kPunchMonoLow, kTop}}, {4000.0f, -1.0f}), middle = after({{kPunchMonoLow, kTop}}, {60.0f, 1.0f});
    ok(wide < -30.0f && high > -0.3f && middle == 0.0f, "MONO LOW: under it nothing stands apart, over it all does, and what is in the middle is not touched");
    const float lean = after({{kPunchTilt, kTop}}, {40.0f, 1.0f}), rise = after({{kPunchTilt, kTop}}, {12000.0f, 1.0f});
    printf("   TILT at the top: %.1f dB at 40 Hz, %.1f at 12 kHz\n", lean, rise);
    ok(lean < -4.0f && rise > 4.0f, "TILT takes from the low end what it gives the high one");
    const float shut = after({{kPunchAmount, kTop}}, {60.0f, 1.0f}), kept = after({{kPunchAmount, kTop}, {kPunchKeepLow, 90}}, {60.0f, 1.0f}), top = after({{kPunchAmount, 0}, {kPunchKeepLow, 90}}, {4000.0f, 1.0f});   // count-ok: 196 Hz
    printf("   FILTER at its top: %.1f dB at 60 Hz, with KEEP LOW at 196 Hz %.1f\n", shut, kept);
    ok(shut < -40.0f && kept > -1.5f && top < -40.0f, "KEEP LOW leads the low end round FILTER, and nothing else");
    ok(after({{kPunchKeepLow, 90}}, {60.0f, 1.0f}) == 0.0f, "and with FILTER off it is bit for bit nothing");
    {
        Rig dry(false), none(false), half(false), all(false);
        for (Rig* g : {&none, &half, &all}) g->turn(kPunchBits, 110);
        none.turn(kPunchGritMix, 0);
        half.turn(kPunchGritMix, 64);
        const auto a = ring(dry, {110.0f, 1.0f}, 1.0f), n = ring(none, {110.0f, 1.0f}, 1.0f), h = ring(half, {110.0f, 1.0f}, 1.0f), w = ring(all, {110.0f, 1.0f}, 1.0f);
        const size_t late = a.size() / 2;
        bool same = true, between = true;
        for (size_t i = late; i < a.size(); ++i) same &= n[i] == a[i], between &= std::fabs(h[i] - 0.5f * (a[i] + w[i])) < 0.004f;
        ok(same && between, "GRIT MIX at 0 is the sound without BITS, and half way is half of each");
    }
    {   // all of it back at rest: the section has nothing to do
        Rig g(false);
        for (const int i : {kPunchLowCut, kPunchTilt, kPunchMonoLow, kPunchKeepLow}) g.turn(i, kTop);
        ring(g, {110.0f, 0.5f}, 0.2f);
        for (const int i : {kPunchLowCut, kPunchTilt, kPunchMonoLow, kPunchKeepLow}) g.turn(i, fxDefault(FX_PUNCH, i));
        ring(g, {110.0f, 0.5f}, 0.4f);
        ok(!g.s->active(), "all of them back at rest: nothing runs");
    }
    for (const int i : {kPunchLowCut, kPunchTilt, kPunchMonoLow, kPunchKeepLow, kPunchGritMix}) {
        Rig fast(false), low(false), up(false);
        for (Rig* g : {&fast, &low, &up}) { if (i == kPunchKeepLow) g->turn(kPunchAmount, 100); if (i == kPunchGritMix) g->turn(kPunchDrive, 100); }
        up.turn(i, kTop);
        low.turn(i, 0);
        const Voice v = {60.0f, 0.3f};
        const float most = std::fmax(step(ring(low, v, 0.5f)), step(ring(up, v, 0.5f)));
        const float turned = step(ring(fast, v, 1.0f, [&](int b) { if (b % 24 == 0) fast.turn(i, b / 24 % 2 ? kTop : 0); }));
        printf("   %s thrown between its ends: the biggest step %.4f, at rest %.4f\n", fxDef(FX_PUNCH, i).name, turned, most);
        ok(turned < 1.6f * most, "and never clicks");
    }
}

// A lane's sample that is no sane number is left out of the mix, and only that one: the section asks four at a time.
void testBadSamples() {
    constexpr int kN = 32, kP = fx::FxSection::kSounds;
    auto s = std::make_unique<fx::FxSection>();
    s->init(44100.0f);
    app::FxSettings fx;
    app::defaultFx(fx);
    s->apply(fx, 120);
    std::vector<float> buf(2 * kP * kN, 0.0f), outL(kN, 0.0f), outR(kN, 0.0f);
    float *l[kP], *r[kP], gain[kP];
    for (int p = 0; p < kP; ++p) { l[p] = &buf[2 * p * kN]; r[p] = l[p] + kN; gain[p] = 0.5f; }
    for (int i = 0; i < kN; ++i) { l[0][i] = 0.25f; r[0][i] = -0.25f; l[3][i] = r[3][i] = 0.125f; }
    l[0][5] = NAN;
    r[0][9] = -INFINITY;
    l[0][14] = 17.0f;    // 8.5 after the fader: over
    r[0][15] = 15.0f;    // 7.5: loud, and kept
    s->process(l, r, gain, 1u << 0 | 1u << 3, outL.data(), outR.data(), kN);
    bool laneL = true, laneR = true;
    for (int i = 0; i < kN; ++i) {
        laneL &= l[0][i] == (i == 5 || i == 14 ? 0.0f : 0.125f);
        laneR &= r[0][i] == (i == 9 ? 0.0f : i == 15 ? 7.5f : -0.125f);
    }
    ok(laneL && laneR, "a bad sample becomes 0 in its lane and the others stay");
    bool kept = true;
    for (int i = 0; i < kN; ++i) kept &= l[3][i] == 0.0625f && std::isfinite(outL[i]) && std::isfinite(outR[i]);
    ok(kept, "and neither the other lanes nor the mix hear of it");
}
}  // namespace

int main() {
    testBadSamples();
    testGrit();
    testInto();
    testLows();
    printf(fails ? "\n%d FAILED\n" : "\nall good\n", fails);
    return fails != 0;
}
