// memory/MemoryTest.h finds every single broken bit, address line and disturbed neighbour, and nothing in a sound
// memory. Faults go in through the march's own hook, or by a memory that aliases.
#include <cstdio>
#include <vector>

#include "memory/MemoryTest.h"

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures; \
        } \
    } while (0)

int main() {
    using namespace memory;
    constexpr uint32_t kWords = 1u << 12;
    std::vector<uint32_t> m(kWords);
    const auto none = [](uint32_t) {};

    TestResult sound;
    for (Pattern p : kPatterns) march(m.data(), kWords, p, sound, none);
    CHECK(sound.errors == 0 && sound.badBits == 0);

    // By every pattern alone.
    for (Pattern p : kPatterns)
        for (int bit = 0; bit < 32; ++bit)
            for (int level = 0; level < 2; ++level) {
                const uint32_t at = (uint32_t)(bit * 97 + level);
                TestResult r;
                march(m.data(), kWords, p, r, [&](uint32_t n) {
                    if (!n) {
                        if (level) m[at] |= 1u << bit;
                        else m[at] &= ~(1u << bit);
                    }
                });
                CHECK(r.errors >= 1 && r.badBits == 1u << bit && r.first == at);
            }

    // Two words that are one: the values must differ between them.
    for (uint32_t line = 1; line < kWords; line <<= 1) {
        TestResult r;
        for (Pattern p : {Pattern::Address, Pattern::Noise})
            march(m.data(), kWords, p, r, [&](uint32_t n) {
                if (!n)
                    for (uint32_t i = 0; i < kWords; ++i)
                        if (i & line) m[i & ~line] = m[i];
            });
        CHECK(r.errors >= kWords / 2);
    }

    // Often enough for a watchdog; four times with 0.
    std::vector<uint32_t> big(3 * kChunk + 1);
    int chunks = 0, passes = 0;
    TestResult r;
    march(big.data(), (uint32_t)big.size(), Pattern::Noise, r, [&](uint32_t n) { ++(n ? chunks : passes); });
    CHECK(r.errors == 0 && passes == 4 && chunks == 4 * 3);

    if (!failures) std::printf("memory test: ok\n");
    return failures != 0;
}
