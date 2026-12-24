// FxPlate's flat path (no stream wraps the ring in the block: the block a stage at a time, #361) against the masked per-sample loop: bit
// for bit the same output, for PLATE, ROOM and CLOUD with modulation and early reflections, at the largest lines the test reaches and the
// smallest and through turns of SIZE, over block sizes that make many blocks straddle the ring's end.
#include <cstdio>
#include <cstring>

#include "fx/FxPlate.h"
#if DBOY_PLATE_FETCH
#include "memory/LineFetch.h"
#endif

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    std::printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

int main() {
    constexpr float kSr = 44100.0f;
    constexpr int kMax = 64;   // count-ok: the section's chunk
    const int sizes[] = {32, 7, 64, 1, 33};   // count-ok: block lengths, cycled
    const char* const names[] = {"PLATE", "ROOM", "CLOUD"};
    const fx::FxPlate::Layout layouts[] = {fx::FxPlate::PLATE, fx::FxPlate::ROOM, fx::FxPlate::CLOUD};
    for (int layout = 0; layout < 3; ++layout)   // count-ok: the layouts above
      for (float size : {0.8f, 0.0f}) {   // count-ok: large lines, and the smallest (ROOM's shortest)
        static fx::FxPlate a, b;
        for (fx::FxPlate* p : {&b, &a}) {   // (a last: its long lines are the ones watched, memory/LineFetch.h)
            p->prepare(kSr);
            p->setLayout(layouts[layout]);
            p->set(size, size > 0.0f ? 3.0f : 1.0f, 6000.0f, 40.0f, 1.0f, 120.0f, 0.7f);
            p->applySize();
#if DBOY_PLATE_FETCH
            memory::lineFetch.found = memory::lineFetch.missed = 0;
#endif
        }
        b.setFlat(false);
        unsigned seed = 7;
        bool same = true;
        long n = 0;
        for (int k = 0; n < (long)(6.0f * kSr); ++k) {   // past the 64K ring twice
            const int len = sizes[k % 5];   // count-ok: the sizes above
            if (k % 400 == 399)   // count-ok: and SIZE turned to the other end and back: the fades are the same in both loops (#297)
                for (fx::FxPlate* p : {&a, &b}) {
                    p->set(k / 400 % 2 ? size : 0.8f - size, size > 0.0f ? 3.0f : 1.0f, 6000.0f, 40.0f, 1.0f, 120.0f, 0.7f);   // count-ok
                    p->glideSize();
                }
            float in[kMax], al[kMax], ar[kMax], bl[kMax], br[kMax];
            for (int i = 0; i < len; ++i) {
                seed = seed * 1664525u + 1013904223u;
                in[i] = (n + i) % 20000 < 3000 ? (float)(seed >> 9) / 8388608.0f - 1.0f : 0.0f;   // count-ok: bursts of noise
            }
            a.process(in, al, ar, len);
            b.process(in, bl, br, len);
            same = same && std::memcmp(al, bl, sizeof(float) * len) == 0 && std::memcmp(ar, br, sizeof(float) * len) == 0;
            n += len;
        }
        char what[80];
        std::snprintf(what, sizeof what, "%s size %.1f: the staged loop is the masked loop, bit for bit", names[layout], size);
        ok(same, what, 0.0);
#if DBOY_PLATE_FETCH
        // a block that starts where the one asked for did finds its own; the 64s read half of theirs from the ring; the first after a turn of SIZE has none
        ok(memory::lineFetch.found > 9 * memory::lineFetch.missed, "blocks that found their lines fetched, to one that did not", (double)memory::lineFetch.found / (double)(memory::lineFetch.missed + 1));   // count-ok
#endif
      }
    std::printf("%s fx_plate_flat\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
