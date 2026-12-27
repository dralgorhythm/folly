// DUCK (fx/Duck.h, through FxSection): the source pulls a ducked part down fast and smooth and lets it back over
// RELEASE; amount 0 is untouched bit for bit; at rest it costs nothing.
#include <cmath>
#include <cstdio>

#include "app/FxSettings.h"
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
    const int blocks = (int)(1.0f * sr) / kBlock, hitBlock = 10, hitAt = 17;
    float prev = 0.5f, maxStep = 0.0f, low = 1.0f, at10ms = 1.0f, at700ms = 0.0f;
    bool untouched = true;
    const uint32_t sounding = (1u << 1) | (1u << 2);
    for (int k = 0; k < blocks; ++k) {
        float oL[2][kBlock] = {}, oR[2][kBlock] = {};
        for (int v = 0; v < 2; ++v) {
            float* pl[kFeeds];
            float* pr[kFeeds];
            for (int p = 0; p < kFeeds; ++p) {
                for (int i = 0; i < kBlock; ++i)
                    bl[v][p][i] = br[v][p][i] = p == 1 ? 0.5f
                        : p == 2                       ? 0.25f * sinf(0.05f * (float)(k * kBlock + i))
                                                       : 0.0f;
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
    fx::Duck d;
    d.prepare(sr);
    float env[kBlock];
    ok(!d.render(env, 0, kBlock), "at rest the envelope does not run", 0.0);
    d.hit(5);
    const bool ran = d.render(env, 0, kBlock);
    d.endCall();
    ok(ran && env[4] == 0.0f && env[5] > 0.0f, "a start lands on its sample", env[5]);
    // DUCK DEPTH is COMP value 8
    for (int depth : {0, 50}) {
        static fx::FxSection c;
        c.init(sr);
        app::FxSettings fs;
        app::defaultFx(fs);
        fs.comp[app::kFxDuckDepth] = (int16_t)(depth * 127 / 100);
        c.apply(fs, 120);
        c.setDuckAmount(1, 1.0f);
        float least = 1.0f;
        for (int k = 0; k < 40; ++k) {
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
        ok(fabsf(least - want) < 0.01f,
           depth == 0 ? "DEPTH 0: the ducked part stays where it is" : "DEPTH 50%: the ducked part goes to half",
           least);
    }
    {   // ATTACK: how long it takes to go down; HOLD: how long it stays there; FOLLOW minds them too
        const auto bow = [&](float attackMs, float holdMs, float atMs, bool follow) {
            fx::Duck d;
            d.prepare(sr);
            d.set(160.0f, 1.0f, follow ? 1.0f : 0.0f);
            d.shape(attackMs, holdMs);
            float env[kBlock] = {}, key[kBlock], v = 0.0f;
            for (int k = 0; (float)(k * kBlock) < atMs * 0.001f * sr; ++k) {
                // (the source: 30 ms)
                for (int i = 0; i < kBlock; ++i) key[i] = k * kBlock + i < (int)(0.03f * sr) ? 0.8f : 0.0f;
                if (k == 0 && !follow) d.hit(0);
                v = d.render(env, 0, kBlock, follow ? key : nullptr, follow ? key : nullptr) ? env[kBlock - 1] : 0.0f;
                d.endCall();
            }
            return v;
        };
        ok(bow(4, 4, 8, false) > 0.99f && bow(80, 4, 8, false) < 0.4f && bow(80, 4, 80, false) > 0.95f,
           "ATTACK 80 ms: it goes down over that long", bow(80, 4, 8, false));
        ok(bow(4, 4, 200, false) < 0.4f && bow(4, 200, 200, false) > 0.99f && bow(4, 200, 600, false) < 0.1f,
           "HOLD 200 ms: it stays down that long, and then comes back", bow(4, 200, 600, false));
        ok(bow(4, 4, 230, true) < 0.5f && bow(4, 204, 200, true) > 0.9f, "and with FOLLOW, from where the source stops",
           bow(4, 204, 200, true));
    }
    {   // TAILS: DELAY's return goes down with the pump
        const auto back = [&](int tails) {
            static fx::FxSection c;
            c.init(sr);
            app::FxSettings fs;
            app::defaultFx(fs);
            fs.send[1][0] = 127;
            fs.comp[app::kFxDuckTails] = (int16_t)tails;
            c.setDuckSource(0);
            c.apply(fs, 120);
            float most = 0.0f;
            // a short sound on lane 2, and its echoes; the source strikes every 20 ms and is silent itself
            for (int k = 0; (float)(k * kBlock) < 0.9f * sr; ++k) {
                float *pl[kFeeds], *pr[kFeeds], oL[kBlock] = {}, oR[kBlock] = {};
                for (int p = 0; p < kFeeds; ++p) {
                    for (int i = 0; i < kBlock; ++i)
                        bl[0][p][i] = br[0][p][i] =
                            p == 1 && k * kBlock < 4000 ? 0.4f * sinf(0.06f * (float)(k * kBlock + i)) : 0.0f;
                    pl[p] = bl[0][p];
                    pr[p] = br[0][p];
                }
                if (k % 27 == 0) c.duckHit(0);
                c.process(pl, pr, gain, 2u, oL, oR, kBlock);
                if (k * kBlock > 6000)
                    for (int i = 0; i < kBlock; ++i) most = fmaxf(most, fabsf(oL[i]));
            }
            return most;
        };
        const float free = back(0), half = back(64), bowed = back(127);
        ok(free > 0.05f && half < 0.75f * free && bowed < 0.2f * free,
           "TAILS: the echoes go down with the pump, as far as it says", bowed / free);
    }
    {   // FOLLOW: the dip is the source as it sounds: a kick 12 dB softer dips half as far, a long one holds
        const auto dips = [&](float follow, float hard, float ringMs, bool stem, float& back, float& leak) {
            static fx::FxSection c;
            c.init(sr);
            app::FxSettings fs;
            app::defaultFx(fs);
            fs.comp[app::kFxFollow] = (int16_t)(follow * 127.0f);
            c.setDuckSource(0);
            c.setOnly(stem ? 1 : -1);
            c.apply(fs, 120);
            c.setDuckAmount(1, 1.0f);
            float low = 1.0f;
            leak = 0.0f;
            const int kSoft = (int)(sr / kBlock);   // the loud kick at 0, the one asked about a second later
            for (int k = 0; k < 2 * kSoft; ++k) {
                float* pl[kFeeds];
                float* pr[kFeeds];
                const float at = k < kSoft ? 0.5f : 0.5f * hard;
                for (int p = 0; p < kFeeds; ++p) {
                    for (int i = 0; i < kBlock; ++i) {
                        const float t = (float)((k % kSoft) * kBlock + i) / sr;
                        bl[0][p][i] = br[0][p][i] = p == 0
                            ? at * expf(-t * 1000.0f / ringMs) * sinf(6.2831853f * 60.0f * t)
                            : p == 1 ? 0.5f
                                     : 0.0f;
                    }
                    pl[p] = bl[0][p];
                    pr[p] = br[0][p];
                }
                float oL[kBlock] = {}, oR[kBlock] = {};
                if (k % kSoft == 0) c.duckHit(0);
                c.process(pl, pr, gain, 3u, oL, oR, kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    if (k > kSoft) low = fminf(low, bl[0][1][i]);
                    if (stem) leak = fmaxf(leak, fabsf(oL[i] - bl[0][1][i]));
                    if (k == kSoft + (int)(0.25f * sr) / kBlock) back = bl[0][1][i] * 2.0f;
                }
            }
            return 1.0f - 2.0f * low;
        };
        float back, longBack, leak;
        const float loud = dips(1, 1, 50, false, back, leak), soft = dips(1, 0.25f, 50, false, back, leak),
                    blind = dips(0, 0.25f, 50, false, back, leak);
        ok(loud > 0.9f, "FOLLOW: the loudest kick is the whole dip", loud);
        ok(soft > 0.35f && soft < 0.6f, "a kick 12 dB softer dips half as far", soft);
        ok(blind > 0.95f, "at FOLLOW 0 it dips like any other", blind);
        dips(1, 1, 50, false, back, leak);
        dips(1, 1, 300, false, longBack, leak);
        ok(longBack < back - 0.2f, "a long kick holds the others down longer: a quarter second on", back - longBack);
        const float stem = dips(1, 1, 50, true, back, leak);
        ok(fabsf(stem - loud) < 1e-6f && leak == 0.0f, "a stem dips as the mix does, and the source is not in it",
           leak);
    }
    std::printf("%s fx_duck\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
