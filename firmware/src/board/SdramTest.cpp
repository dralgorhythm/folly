#include "board/SdramTest.h"

#if DBOY_SDRAM_TEST
#include <stdio.h>

#include "board/CrashGuard.h"
#include "fmc.h"
#include "main.h"
#include "memory/MemoryTest.h"
#include "perf/CycleCounter.h"

extern "C" void Sdram_Start(uint32_t burst);
extern "C" void Sdram_Initialize();

namespace board {
namespace {

constexpr uintptr_t kBase = 0xC0000000u;
constexpr uint32_t kBytes = 16u * 1024u * 1024u, kLine = 32, kRow = 1024;   // a row is 1 KB (docs/HARDWARE_AUDIT.md)

// the memory's burst length; how many clocks later the controller takes the data
struct Setting {
    uint8_t burst, pipe;
};
constexpr Setting kSettings[] = {{2, 2}, {1, 2}, {1, 1}, {1, 0}, {2, 1}, {2, 0}};   // the first is the stock firmware's
constexpr int kCount = sizeof(kSettings) / sizeof(kSettings[0]);
struct Outcome {
    memory::TestResult r;
    uint32_t near, far;
    bool refreshError;
};
Outcome gOutcome[kCount];
bool gTested = false;

void apply(const Setting& s) {
    SCB_CleanInvalidateDCache();
    static constexpr uint32_t kPipe[] = {FMC_SDRAM_RPIPE_DELAY_0, FMC_SDRAM_RPIPE_DELAY_1, FMC_SDRAM_RPIPE_DELAY_2};
    hsdram1.Init.ReadPipeDelay = kPipe[s.pipe];
    __FMC_DISABLE();
    FMC_SDRAM_Init(hsdram1.Instance, &hsdram1.Init);
    __FMC_ENABLE();
    Sdram_Start(s.burst);
    FMC_Bank5_6_R->SDRTR |= FMC_SDRTR_CRE;   // its refresh error flag down
}

uint32_t lineCycles(uint32_t stride) {   // to read one cache line from the memory, `stride` bytes from the last one
    constexpr uint32_t kLines = 4096;
    SCB_CleanInvalidateDCache();
    uint32_t at = 0;
    const uint32_t t0 = perf::cycles();
    for (uint32_t i = 0; i < kLines; ++i) {
        uint32_t v = *(volatile uint32_t*)(kBase + at);
        // zero, but the core must wait for the read to know the next address
        __ASM volatile("and %0, %0, #0" : "+r"(v));
        at = (at + stride + v) % kBytes;
    }
    return (perf::cycles() - t0) / kLines;
}

}   // namespace

void sdramTest() {
    perf::cycleCounterEnable();
    for (int k = 0; k < kCount; ++k) {
        Outcome& o = gOutcome[k];
        apply(kSettings[k]);
        for (memory::Pattern p : memory::kPatterns)
            memory::march((volatile uint32_t*)kBase, kBytes / 4, p, o.r, [](uint32_t n) {
                crashAlive();
                if (!n) SCB_CleanInvalidateDCache();
            });
        o.near = lineCycles(kLine);
        o.far = lineCycles(kRow + kLine);
        o.refreshError = (FMC_Bank5_6_R->SDSR & FMC_SDSR_RE) != 0;
    }
    gTested = true;
    apply(kSettings[0]);
    Sdram_Initialize();   // as this build has it
}

int sdramReport(char* t, size_t cap) {
    int n = 0;
    for (int k = 0; gTested && k < kCount && n < (int)cap; ++k) {
        const Outcome& o = gOutcome[k];
        n += snprintf(
            t + n, cap - n,
            "sdram burst=%d pipe=%d errors=%lu bad_bits=0x%08lx first=0x%08lx refresh_error=%d line_cycles=%lu row_miss_cycles=%lu\r\n",
            kSettings[k].burst, kSettings[k].pipe, (unsigned long)o.r.errors, (unsigned long)o.r.badBits,
            (unsigned long)(o.r.first * 4u), o.refreshError, (unsigned long)o.near, (unsigned long)o.far);
    }
    return n < (int)cap ? n : (int)cap - 1;
}

}   // namespace board
#endif
