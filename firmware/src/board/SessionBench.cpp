#include "board/SessionBench.h"

#include "perf/CycleCounter.h"

namespace board {
namespace {

struct Seg { float y1 = 0.0f, y2 = 0.0f; };
// a two-pole resonator over a 16-sample segment: the shape of a voice's inner loop, small enough to sit in one cache line or two
#define DBOY_SEG_BODY                                                   \
    float y1 = s.y1, y2 = s.y2;                                         \
    for (int i = 0; i < 16; ++i) {                                      \
        const float y = io[i] + 1.8f * y1 - 0.85f * y2;                 \
        y2 = y1;                                                        \
        y1 = y;                                                         \
        io[i] = y * 0.1f;                                               \
    }                                                                   \
    s.y1 = y1;                                                          \
    s.y2 = y2;

__attribute__((noinline)) void segFlash(Seg& s, float* io) { DBOY_SEG_BODY }
__attribute__((noinline, section(".itcm.bench"))) void segItcm(Seg& s, float* io) { DBOY_SEG_BODY }

using SegFn = void (*)(Seg&, float*);
SegFn volatile gIndirect = segFlash;   // volatile: the call stays indirect

constexpr int kWarm = 64, kCalls = 4096;
template <typename F>
uint32_t perCall(F call) {
    Seg s;
    float buf[16];   // on the stack: nothing in internal RAM for a session's bench
    for (int i = 0; i < 16; ++i) buf[i] = (float)(i & 3) * 0.25f;
    for (int i = 0; i < kWarm; ++i) call(s, buf);
    const uint32_t t0 = perf::cycles();
    for (int i = 0; i < kCalls; ++i) call(s, buf);
    return (perf::cycles() - t0 + kCalls / 2) / kCalls;
}

}  // namespace

BenchResult runSessionBench() {
    BenchResult r;
    r.direct = perCall([](Seg& s, float* b) { segFlash(s, b); });
    r.indirect = perCall([](Seg& s, float* b) { gIndirect(s, b); });
    r.itcm = perCall([](Seg& s, float* b) { segItcm(s, b); });
    r.flash = r.direct;
    return r;
}

}  // namespace board
