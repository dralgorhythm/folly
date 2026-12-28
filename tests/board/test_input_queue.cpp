// The key path from the keypad interrupt to the main loop (firmware/src/board/Input.h), a thread for each. The ring is
// small so that it runs full and empty thousands of times.
#include <atomic>
#include <cstdio>
#include <thread>

#include "board/Input.h"

#ifdef __SANITIZE_THREAD__
constexpr uint32_t kShare = 10;   // a race is reported the first time it is seen, and each step costs ten times as much
#else
constexpr uint32_t kShare = 1;
#endif

using core::InputEvent;
using core::InputKind;

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures; \
        } \
    } while (0)

static InputEvent ev(uint32_t seq) {
    InputEvent e{};
    e.block = seq;
    e.frame = (uint16_t)(seq * 7u);
    e.kind = (InputKind)(seq % 5u);
    e.id = (uint8_t)(seq >> 3);
    e.delta = (int8_t)(seq * 13u);
    return e;
}

static bool same(const InputEvent& a, const InputEvent& b) {
    return a.block == b.block && a.frame == b.frame && a.kind == b.kind && a.id == b.id && a.delta == b.delta;
}

static void ringSingleThread() {
    board::SpscRing<InputEvent, 4> r;
    InputEvent out{};
    CHECK(!r.pop(out));
    for (uint32_t i = 0; i < 4; ++i) CHECK(r.push(ev(i)));
    CHECK(!r.push(ev(99)));   // refused, nothing overwritten
    for (uint32_t i = 0; i < 4; ++i) {
        CHECK(r.pop(out));
        CHECK(same(out, ev(i)));
    }
    CHECK(!r.pop(out));
}

static void ringInterleaved() {
    constexpr uint32_t kN = 2000000 / kShare;
    board::SpscRing<InputEvent, 4> r;
    std::atomic<uint32_t> refused{0};
    std::thread producer([&] {
        for (uint32_t i = 0; i < kN; ++i)
            while (!r.push(ev(i))) {
                refused.fetch_add(1, std::memory_order_relaxed);
                std::this_thread::yield();
            }
    });
    uint32_t next = 0, bad = 0;
    InputEvent out{};
    // the full path is exercised whatever the scheduler does
    while (refused.load(std::memory_order_relaxed) == 0) std::this_thread::yield();
    while (next < kN) {
        if (!r.pop(out)) continue;
        if (!same(out, ev(next))) ++bad;
        ++next;
    }
    producer.join();
    CHECK(bad == 0);
    CHECK(!r.pop(out));
    CHECK(refused > 0);
    std::printf("ring: %u events, %u full refusals, %u out of order or torn\n", kN, refused.load(), bad);
}

// The indices wrap at 2^32.
static void ringWraps() {
    board::SpscRing<InputEvent, 8> r;
    InputEvent out{};
    for (uint32_t round = 0; round < 3; ++round)
        for (uint32_t i = 0; i < 1u << 31; i += 1u << 20) {   // hop: the same arithmetic as running free past 2^32
            CHECK(r.push(ev(i)));
            CHECK(r.pop(out));
            CHECK(same(out, ev(i)));
        }
}

static void stampSemantics() {
    board::PadStamp s;
    CHECK(s.take(500) == 500);   // a read nobody asked for: its own time
    CHECK(s.mark(100));
    CHECK(!s.mark(200));   // a second edge before the read keeps the first
    CHECK(s.take(300) == 101);   // never 0 (0 = none)
    CHECK(s.take(400) == 400);   // taken: the next read is unannounced again
    s.mark(0);
    CHECK(s.take(9) == 1);   // a stamp of cycle 0 still counts
}

// The chip pulls the line from a change until the next read. A dead line must not be read every pass.
static void lineLevel() {
    board::PadLine l;
    bool low = false;
    int pin = 0, seen = 0, reads = 0, missed = 0, changes = 0;
    uint32_t rnd = 1;
    for (int pass = 0; pass < 100000; ++pass) {
        rnd = rnd * 1664525u + 1013904223u;
        if (rnd >> 29 == 0) {
            ++pin;
            low = true;
            ++changes;
        }
        if (!l.owes(low)) {
            missed += pin != seen;
            continue;
        }
        ++reads;
        const bool changed = pin != seen;
        seen = pin;
        low = rnd >> 20 & 1 && rnd >> 21 & 1;   // now and then a key moves in the moment after the read
        if (low) {
            ++pin;
            ++changes;
        }
        l.read(changed, low);
    }
    CHECK(missed == 0 && changes > 1000 && reads <= changes);
    board::PadLine dead;
    int dry = 0;
    for (int pass = 0; pass < 1000; ++pass)
        if (dead.owes(true)) {
            ++dry;
            dead.read(false, true);
        }
    CHECK(dry == 2);   // the first may have been a key that moved during the read
    CHECK(!dead.owes(false) && dead.owes(true));   // it went up once: trusted again
}

static void stampInterleaved() {
    constexpr uint32_t kMarks = 1000000 / kShare;
    board::PadStamp s;
    std::atomic<bool> done{false};
    uint64_t setSum = 0;
    uint32_t sets = 0;
    std::atomic<uint32_t> takes{0};
    std::thread isr([&] {
        for (uint32_t i = 1; i <= kMarks; ++i) {
            if (s.mark(i * 2u)) {
                ++sets;
                setSum += i * 2u | 1u;
            }
            // so taken > 1 holds on any scheduler
            if (i == kMarks / 2)
                while (takes.load(std::memory_order_acquire) == 0) std::this_thread::yield();
        }
        done.store(true, std::memory_order_release);
    });
    uint64_t takenSum = 0;
    uint32_t taken = 0, lastSeen = 0, backwards = 0;
    for (;;) {
        const bool end = done.load(std::memory_order_acquire);
        const uint32_t t = s.take(0);
        if (t) {
            ++taken;
            takes.store(taken, std::memory_order_release);
            takenSum += t;
            if (t < lastSeen) ++backwards;
            lastSeen = t;
        }
        if (end && !t) break;
    }
    isr.join();
    CHECK(backwards == 0);
    CHECK(taken == sets);
    CHECK(takenSum == setSum);
    CHECK(taken > 1);
    std::printf("stamp: %u marks, %u held, %u taken\n", kMarks, sets, taken);
}

int main() {
    ringSingleThread();
    ringInterleaved();
    ringWraps();
    stampSemantics();
    lineLevel();
    stampInterleaved();
    if (failures) {
        std::printf("%d input queue checks failed\n", failures);
        return 1;
    }
    std::printf("input queue: all checks passed\n");
    return 0;
}
