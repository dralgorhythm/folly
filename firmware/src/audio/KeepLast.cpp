#include "audio/KeepLast.h"

#include <string.h>

#include <atomic>

#include "audio/TurnRound.h"

namespace audio {

static uint32_t linesOf(const Strip::Last& what, Kept& out) {
    out.bars = what.bars;
    out.firstBar = what.firstBar;
    const int n = what.bars ? what.bars : 1;
    for (int i = 0; i <= n; ++i) out.line[i] = what.line[i] - what.line[0];
    return out.line[n];
}

bool copyLast(const Strip& strip, const Strip::Last& what, int16_t* to, Kept& out) {
    constexpr uint32_t kPiece = 4096;
    const uint32_t frames = linesOf(what, out);
    out.at = to;
    uint32_t lost = 0;   // up to here
    for (uint32_t at = 0; at < frames;) {
        const uint32_t from = what.line[0] + at, left = frames - at;
        uint32_t n = left < kPiece ? left : kPiece;
        if (strip.holds(from)) {
            const uint32_t i = strip.index(from), whole = strip.size() - i;
            if (n > whole) n = whole;
            memcpy(to + at, strip.ring() + i, n * sizeof *to);
        }
        std::atomic_signal_fence(std::memory_order_seq_cst);
        if (!strip.holds(from)) lost = at + n;
        at += n;
    }
    if (!lost) return true;
    if (!out.bars) return false;
    int gone = 0;
    while (gone < out.bars && out.line[gone] < lost) ++gone;
    out.bars -= gone;
    out.firstBar += gone;
    out.at += out.line[gone];
    const uint32_t by = out.line[gone];
    for (int i = 0; i <= out.bars; ++i) out.line[i] = out.line[i + gone] - by;
    return out.bars > 0;
}

void takeRing(const Strip& strip, const Strip::Last& what, int16_t* ring, int16_t* to, Kept& out) {
    const uint32_t frames = linesOf(what, out), at = strip.index(what.line[0]);
    out.at = to;
    if (at + frames <= strip.size()) {
        memmove(to, ring + at, frames * sizeof *to);
        return;
    }
    turnRound(ring, ring + at);
    turnRound(ring + at, ring + strip.size());
    turnRound(ring, ring + strip.size());
    memmove(to, ring, frames * sizeof *to);
}

}   // namespace audio
