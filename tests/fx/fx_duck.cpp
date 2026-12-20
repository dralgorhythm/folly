// DUCK (fx/Duck.h, through FxSection): a start of the source pulls a ducked part down fast and smooth and lets it back over RELEASE; a part
// with amount 0 is untouched bit for bit; at rest the envelope costs nothing.
#include <cmath>
#include <cstdio>

#include "app/FxParams.h"
#include "fx/FxSection.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    std::printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

int main() {
    const float sr = 44100.0f;
    constexpr int kBlock = fx::FxSection::kChunk, kFeeds = fx::FxSection::kSounds;
    static fx::FxSection a, b;   // a ducks part 1; b is the same without starts
    for (fx::FxSection* s : {&a, &b}) {
        s->init(sr);
        app::FxSettings fs;
        app::defaultFx(fs);   // (no sends: the dry mix shows the fader)
        s->apply(fs, 120);
        s->setDuckAmount(1, 1.0f);
        s->setDuckAmount(2, 0.0f);
    }
    static float bl[2][kFeeds][kBlock], br[2][kFeeds][kBlock];
    float gain[kFeeds];
    for (int p = 0; p < kFeeds; ++p) gain[p] = 1.0f;
    const int blocks = (int)(1.0f * sr) / kBlock, hitBlock = 10, hitAt = 17;   // count-ok: one second, a start in block 10 at sample 17
    float prev = 0.5f, maxStep = 0.0f, low = 1.0f, at10ms = 1.0f, at700ms = 0.0f;
    bool untouched = true;
    const uint32_t sounding = (1u << 1) | (1u << 2);
    for (int k = 0; k < blocks; ++k) {
        float oL[2][kBlock] = {}, oR[2][kBlock] = {};
        for (int v = 0; v < 2; ++v) {
            float* pl[kFeeds];
            float* pr[kFeeds];
            for (int p = 0; p < kFeeds; ++p) {
                for (int i = 0; i < kBlock; ++i) bl[v][p][i] = br[v][p][i] = p == 1 ? 0.5f : p == 2 ? 0.25f * sinf(0.05f * (float)(k * kBlock + i)) : 0.0f;
                pl[p] = bl[v][p];
                pr[p] = br[v][p];
            }
            fx::FxSection& s = v == 0 ? a : b;
            if (v == 0 && k == hitBlock) s.duckHit(hitAt);
            s.process(pl, pr, gain, sounding, oL[v], oR[v], kBlock);
        }
        for (int i = 0; i < kBlock; ++i) {
            const long n = (long)k * kBlock + i, since = n - (long)hitBlock * kBlock - hitAt;
            const float duckedPart = bl[0][1][i];   // part 1 after its fader: 0.5 x (1 - envelope)
            maxStep = fmaxf(maxStep, fabsf(duckedPart - prev));
            prev = duckedPart;
            low = fminf(low, duckedPart);
            if (since == (long)(0.010f * sr)) at10ms = duckedPart;
            if (since == (long)(0.700f * sr)) at700ms = duckedPart;
            untouched = untouched && bl[0][2][i] == bl[1][2][i];
        }
    }
    ok(low < 0.005f, "a start pulls the ducked part to silence (depth 1, amount 1)", low);
    ok(at10ms < 0.05f, "10 ms after the start it is down", at10ms);
    ok(at700ms > 0.45f, "700 ms after the start it is back (RELEASE 160 ms)", at700ms);
    ok(maxStep < 0.02f, "no click: the largest sample step of a 0.5 DC part", maxStep);
    ok(untouched, "a part with amount 0 is untouched bit for bit", 0.0);
    // at rest: no start, nothing renders
    fx::Duck d;
    d.prepare(sr);
    float env[kBlock];
    ok(!d.render(env, 0, kBlock), "at rest the envelope does not run", 0.0);
    d.hit(5);
    const bool ran = d.render(env, 0, kBlock);
    d.endCall();
    ok(ran && env[4] == 0.0f && env[5] > 0.0f, "a start lands on its sample", env[5]);
    // DUCK DEPTH (COMP value 8) through apply: 0 leaves a ducked part alone, half pulls it to half
    for (int depth : {0, 50}) {   // count-ok: DEPTH 0 % and 50 %
        static fx::FxSection c;
        c.init(sr);
        app::FxSettings fs;
        app::defaultFx(fs);
        fs.comp[app::kFxDuckDepth] = (int16_t)(depth * 127 / 100);
        c.apply(fs, 120);
        c.setDuckAmount(1, 1.0f);
        float least = 1.0f;
        for (int k = 0; k < 40; ++k) {   // count-ok: about 30 ms, past the attack and the hold
            float* pl[kFeeds];
            float* pr[kFeeds];
            for (int p = 0; p < kFeeds; ++p) {
                for (int i = 0; i < kBlock; ++i) bl[0][p][i] = br[0][p][i] = p == 1 ? 0.5f : 0.0f;
                pl[p] = bl[0][p];
                pr[p] = br[0][p];
            }
            float oL[kBlock], oR[kBlock];
            if (k == 2) c.duckHit(0);
            c.process(pl, pr, gain, 1u << 1, oL, oR, kBlock);
            for (int i = 0; i < kBlock; ++i) least = fminf(least, bl[0][1][i]);
        }
        const float want = 0.5f * (1.0f - (float)(depth * 127 / 100) / 127.0f);
        ok(fabsf(least - want) < 0.01f, depth == 0 ? "DEPTH 0: the ducked part stays where it is" : "DEPTH 50%: the ducked part goes to half", least);
    }
    std::printf("%s fx_duck\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
