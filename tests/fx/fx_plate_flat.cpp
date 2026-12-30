// FxPlate's flat path (no stream wraps the ring in the block) against the masked per-sample loop, bit for bit: PLATE,
// ROOM and CLOUD with modulation and early reflections, at the largest and smallest lines and through turns of SIZE,
// over block sizes that make many blocks straddle the ring's end.
#include <cstdio>
#include <cstring>
#include <vector>

#include "fx/FxPlate.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    std::printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

int main() {
    constexpr float kSr = 44100.0f;
    constexpr int kMax = 64;
    const int sizes[] = {32, 7, 64, 1, 33};
    const char* const names[] = {"PLATE", "ROOM", "CLOUD"};
    const fx::FxPlate::Layout layouts[] = {fx::FxPlate::PLATE, fx::FxPlate::ROOM, fx::FxPlate::CLOUD};
    for (int layout = 0; layout < 3; ++layout)
        for (float size : {0.8f, 0.0f}) {
            static fx::FxPlate a, b;
            static std::vector<float> lines[2];
            for (fx::FxPlate* p : {&a, &b}) {
                std::vector<float>& own = lines[p == &b];
                own.assign(p->prepare(kSr), 0.0f);
                p->useLines(own.data());
                p->reset();
                p->setLayout(layouts[layout]);
                p->set(size, size > 0.0f ? 3.0f : 1.0f, 6000.0f, 40.0f, 1.0f, 120.0f, 0.7f);
                p->applySize();
            }
            b.setFlat(false);
            unsigned seed = 7;
            bool same = true;
            long n = 0;
            for (int k = 0; n < (long)(6.0f * kSr); ++k) {   // past the 64K ring twice
                const int len = sizes[k % 5];
                if (k % 400 == 399)
                    for (fx::FxPlate* p : {&a, &b}) {
                        p->set(k / 400 % 2 ? size : 0.8f - size, size > 0.0f ? 3.0f : 1.0f, 6000.0f, 40.0f, 1.0f,
                               120.0f, 0.7f);
                        p->glideSize();
                    }
                float in[kMax], al[kMax], ar[kMax], bl[kMax], br[kMax];
                for (int i = 0; i < len; ++i) {
                    seed = seed * 1664525u + 1013904223u;
                    in[i] = (n + i) % 20000 < 3000 ? (float)(seed >> 9) / 8388608.0f - 1.0f : 0.0f;
                }
                a.process(in, al, ar, len);
                b.process(in, bl, br, len);
                same = same && std::memcmp(al, bl, sizeof(float) * len) == 0 &&
                    std::memcmp(ar, br, sizeof(float) * len) == 0;
                n += len;
            }
            char what[80];
            std::snprintf(what, sizeof what, "%s size %.1f: the staged loop is the masked loop, bit for bit",
                          names[layout], size);
            ok(same, what, 0.0);
        }
    std::printf("%s fx_plate_flat\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
