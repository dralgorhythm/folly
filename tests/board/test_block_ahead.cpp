// The spare block (firmware/src/audio/BlockAhead.h) against a model of the I2S transfer: a DMA that goes round two halves whatever the CPU does, its
// interrupt above the render's. Every block carries its number, so the model hears which block each half played, and which input each block was made from.
#include <stdio.h>

#include <vector>

#include "audio/BlockAhead.h"

namespace {

constexpr int kWords = 4;
constexpr uint32_t kBudget = 1000;   // a block's time

struct Run {
    std::vector<uint32_t> played;   // the block each half played, 0: silence before the first
    std::vector<int> input;         // the half of input each block was made from, -1: none
    uint32_t missed = 0;
};

// Hand-over k comes at k * kBudget and takes no time. Block n's render takes cost[n]; between a render's end and the next hand-over nothing else runs.
Run play(const std::vector<uint32_t>& cost, int halves) {
    audio::BlockAhead<kWords> ahead;
    uint32_t tx[2 * kWords] = {};
    Run r;
    uint32_t end = 0;       // when the render under way is done
    bool busy = false, had = false;
    uint32_t block = 0;     // the last one begun
    const auto begin = [&](uint32_t now) {
        if (busy || !ahead.due() || block >= cost.size()) return;
        const auto* t = ahead.turn();
        had = t != nullptr;
        r.input.push_back(had && t->heard ? (int)t->rx[0] : -1);
        busy = true;
        end = now + cost[block++];
    };
    for (int k = 0; k < halves; ++k) {
        const uint32_t now = (uint32_t)k * kBudget;
        while (busy && end <= now) {
            uint32_t w[kWords];
            for (uint32_t& x : w) x = block * 1000;
            busy = false;
            ahead.finish(tx, w, had);
            begin(end);
        }
        const int half = k & 1;          // it came free; the other begins to play
        const uint32_t rx[kWords] = {(uint32_t)k, 0, 0, 0};
        const uint32_t before = ahead.missed;
        ahead.handOver(tx, half, rx, now);
        r.played.push_back(ahead.missed != before ? ~0u : tx[(half ^ 1) * kWords + kWords - 1] / 1000);
        begin(now);
    }
    r.missed = ahead.missed;
    return r;
}

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    printf("FAIL %s\n", what);
}

// Every block once and in order, whatever was missed between them
bool inOrder(const Run& r) {
    uint32_t last = 0;
    for (uint32_t p : r.played) {
        if (p == ~0u || p == 0) continue;
        if (p != last + 1) return false;
        last = p;
    }
    return last > 0;
}

}  // namespace

int main() {
    Run r = play(std::vector<uint32_t>(60, 400), 60);
    check(r.missed == 0 && inOrder(r), "light blocks play in order");
    check(r.played[1] == 1 && r.played[2] == 2, "the first two blocks are made at once: one plays, one is spare");

    std::vector<uint32_t> c(60, 500);
    c[20] = 1450;
    r = play(c, 60);
    check(r.missed == 0 && inOrder(r), "one block of 145% borrows from the next");
    c[20] = 2100;
    r = play(c, 60);
    check(r.missed == 1 && inOrder(r), "one block of 210% is late once, and none is lost");

    // a block's input is the half that came in just before its turn, also after blocks were missed
    r = play(std::vector<uint32_t>(60, 400), 60);
    check(r.input[0] == 0 && r.input[1] == -1 && r.input[2] == 1 && r.input[30] == 29, "each block hears its own half of the input");
    c[20] = 5300;
    r = play(c, 60);
    check(r.missed >= 3 && inOrder(r), "a block of 530%");
    const int behind = r.played[58] - r.input[r.played[58] - 1];
    int wrong = 0;
    for (int k = 40; k < 58; ++k) if ((int)r.played[k] - r.input[r.played[k] - 1] != behind || r.input[r.played[k] - 1] != k - 2) ++wrong;
    check(wrong == 0, "input and output are as far apart after missed blocks as before");

    // random loads against the plain rule: how far behind a block ends, with one block to spare
    uint32_t seed = 1;
    int runs = 0, late = 0;
    for (int i = 0; i < 4000; ++i) {
        std::vector<uint32_t> x(80);
        for (uint32_t& v : x) { seed = seed * 1664525u + 1013904223u; v = 300 + (seed >> 16) % 500; if ((seed >> 8) % 12 == 0) v += (seed >> 20) % 1300; }
        // block n (from the third) has its turn at (n - 1) blocks' time and must be there two later; the first two are made at the start
        bool rule = false;
        uint32_t at = 0;
        for (size_t n = 0; n < x.size() && !rule; ++n) {
            const uint32_t turn = n < 2 ? 0 : (uint32_t)(n - 1) * kBudget;
            at = (at > turn ? at : turn) + x[n];
            rule = at > (uint32_t)(n + 1) * kBudget && n + 1 < 78;
        }
        r = play(x, 78);
        ++runs;
        late += rule;
        if ((r.missed > 0) != rule || !inOrder(r)) { check(false, "a random run"); break; }
    }
    check(late > runs / 20 && late < runs * 19 / 20, "the random runs hold both kinds");
    // the busy spell: two renders with only an interrupt's change between them are one spell, a real pause ends it, and the clock may wrap
    audio::BusySpell busy;
    busy.begin(0xFFFFF000u); busy.end(0xFFFFFF00u);
    check(busy.max == 0xF00, "one render is a spell");
    busy.begin(0xFFFFFF80u); busy.end(0x1000u);
    check(busy.max == 0x2000, "a render right after it makes the spell longer");
    busy.begin(0x3000u); busy.end(0x4000u);
    check(busy.max == 0x2000, "a pause ends the spell");

    printf("block_ahead: %d runs, %d of them late, %d failures\n", runs, late, failures);
    return failures ? 1 : 0;
}
