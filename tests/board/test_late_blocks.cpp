// The late-block counter (firmware/src/audio/LateBlocks.h) against a model of the I2S transfer: a DMA that goes round two halves whatever the CPU does, an
// interrupt pending at every half, and holds that keep it waiting. The model knows which blocks were played before they were written.
#include <stdio.h>

#include <vector>

#include "audio/LateBlocks.h"

namespace {

constexpr uint32_t kBudget = 1000;   // a block's time

struct Hold { uint32_t from, length; };   // interrupts off

struct Heard { uint32_t counted, stale, gapMax; };

// Each half k of the stream plays during [k, k+1) * kBudget; its interrupt is due when half k-1 begins, and writes it. Flags do not queue: of the
// interrupts that came due while one waited, the newest for each half runs.
Heard play(uint32_t blocks, uint32_t render, const std::vector<Hold>& holds) {
    audio::LateBlocks late;
    std::vector<bool> fresh(blocks + 4, false);
    uint32_t now = 0;
    bool pending[2] = {false, false};
    uint32_t due = 0;   // the next interrupt to come due: at due * kBudget it frees the half due & 1
    while (due < blocks || pending[0] || pending[1]) {
        for (; due < blocks && due * kBudget <= now; ++due) pending[due & 1] = true;
        if (!pending[0] && !pending[1]) { now = due * kBudget; continue; }
        bool held = false;
        for (const Hold& h : holds) if (now >= h.from && now < h.from + h.length) { now = h.from + h.length; held = true; }
        if (held) continue;
        const int half = pending[0] ? 0 : 1;   // the HAL looks at the half transfer first
        pending[half] = false;
        const uint32_t start = now;
        now += render;
        const uint32_t playing = now / kBudget;   // the half being played, counted from the start; half k was freed as k + 1 began
        const uint32_t next = (playing + 1) & 1u ? playing : playing + 1;   // (the next odd or even one that is still to come)
        for (uint32_t k = next; k <= next + 2 && k < fresh.size(); ++k) if ((int)((k + 1) & 1u) == half && k > playing) { fresh[k] = true; break; }
        late.add(start, half, (int)((playing + 1) & 1u), kBudget);
    }
    uint32_t stale = 0;
    for (uint32_t k = 2; k < blocks; ++k) if (!fresh[k]) ++stale;
    return {late.count, stale, late.gapMax};
}

int failures = 0;
void check(bool ok, const char* what, const Heard& h) {
    if (ok) return;
    ++failures;
    printf("FAIL %s: counted %u, played stale %u, longest gap %u\n", what, h.counted, h.stale, h.gapMax);
}

}  // namespace

int main() {
    Heard h = play(200, 400, {});
    check(h.counted == 0 && h.stale == 0 && h.gapMax == kBudget, "a healthy run", h);
    h = play(200, 990, {});
    check(h.counted == 0 && h.stale == 0, "a render just inside its time", h);
    // every length of hold up to six blocks, begun anywhere in one, with a light and a heavy render: a stale block is counted, a clean run is not
    int runs = 0;
    for (uint32_t render : {100u, 450u, 900u})
        for (uint32_t length = 50; length <= 6 * kBudget; length += 50)
            for (uint32_t at = 0; at < kBudget; at += 50) {
                h = play(60, render, {{20 * kBudget + at, length}});
                ++runs;
                check((h.counted > 0) == (h.stale > 0), "one hold", h);
            }
    // the fault behind it: a hold of most of a block, a normal render, and a timer that saw nothing
    h = play(60, 450, {{20 * kBudget, 700}});
    check(h.counted == 1 && h.stale == 1, "held for 70% of a block", h);
    h = play(60, 300, {{20 * kBudget, 7 * kBudget + 100}});
    check(h.counted >= 6 && h.counted <= 7, "held for seven blocks", h);
    printf("late_blocks: %d holds, %d failures\n", runs, failures);
    return failures ? 1 : 0;
}
