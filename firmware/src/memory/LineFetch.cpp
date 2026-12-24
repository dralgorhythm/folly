#include "memory/LineFetch.h"

#if DBOY_PLATE_FETCH

namespace memory {
LineFetch lineFetch;
}

#ifdef STM32H723xx
#include "main.h"
#include "memory/Mpu.h"

namespace memory {
namespace {
// The registers of a copy as the copier loads them by itself, one after the other (RM0468, MDMA linked list). In the RAM the MPU keeps uncached
struct alignas(8) Node { uint32_t ctcr, cbndtr, csar, cdar, cbrur, clar, ctbr, none, cmar, cmdr; };   // count-ok: a double word
__attribute__((section(".RAM_D2"))) Node nodes[LineFetch::kMost];
MDMA_Channel_TypeDef* const kCh = MDMA_Channel0;

// Both ends count up; 8 bytes a beat from the SDRAM and 4 into the DTCM, in bursts of a cache line; 128 bytes before it lets another channel in; one
// request, from software, runs the whole list
constexpr uint32_t kHow = MDMA_CTCR_SINC_1 | MDMA_CTCR_DINC_1 | MDMA_CTCR_SSIZE | MDMA_CTCR_SINCOS | MDMA_CTCR_DSIZE_1 | MDMA_CTCR_DINCOS_1 | MDMA_CTCR_SBURST_1 |
                          MDMA_CTCR_DBURST_0 | MDMA_CTCR_DBURST_1 | (127u << MDMA_CTCR_TLEN_Pos) | MDMA_CTCR_PKE | MDMA_CTCR_TRGM | MDMA_CTCR_SWRM;
constexpr uint32_t kAllFlags = MDMA_CIFCR_CTEIF | MDMA_CIFCR_CCTCIF | MDMA_CIFCR_CBRTIF | MDMA_CIFCR_CBTIF | MDMA_CIFCR_CLTCIF;
bool started = false;
}  // namespace

void LineFetch::watch(const void* from, int bytes) {
    __HAL_RCC_MDMA_CLK_ENABLE();
    (void)RCC->AHB3ENR;   // (the clock is on once it is read back)
    cleanBeforeDma(from, (size_t)bytes);
}

void LineFetch::written(const void* at, int bytes) {
    // no barrier at the end, which would wait for the SDRAM: the copier comes two blocks later
    for (uintptr_t p = (uintptr_t)at & ~(uintptr_t)(kLine - 1), end = (uintptr_t)at + (uintptr_t)bytes; p < end; p += kLine) SCB->DCCMVAC = (uint32_t)p;
}

bool LineFetch::idle() { return !started || (kCh->CISR & (MDMA_CISR_CTCIF | MDMA_CISR_TEIF)) == MDMA_CISR_CTCIF; }

void LineFetch::add(int k, void* to, const void* from, int bytes) {
    nodes[k] = {kHow, (uint32_t)bytes, (uint32_t)from, (uint32_t)to, 0, (uint32_t)&nodes[k + 1], MDMA_CTBR_DBUS, 0, 0, 0};
}

void LineFetch::go(int count) {
    if (count <= 0) return;
    nodes[count - 1].clar = 0;
    kCh->CCR = MDMA_CCR_PL_0;   // off; before the screen's or the card's copies, if they ever use this copier
    kCh->CIFCR = kAllFlags;
    kCh->CTCR = nodes[0].ctcr;
    kCh->CBNDTR = nodes[0].cbndtr;
    kCh->CSAR = nodes[0].csar;
    kCh->CDAR = nodes[0].cdar;
    kCh->CBRUR = 0;
    kCh->CLAR = nodes[0].clar;
    kCh->CTBR = nodes[0].ctbr;
    kCh->CMAR = 0;
    __DSB();   // the list is in memory before the copier reads it
    kCh->CCR = MDMA_CCR_PL_0 | MDMA_CCR_EN;
    kCh->CCR = MDMA_CCR_PL_0 | MDMA_CCR_EN | MDMA_CCR_SWRQ;
    started = true;
}

}  // namespace memory

#else   // The tests' copier: it copies at once, from what the SDRAM would hold: only what was said to be written has got there
#include <stdlib.h>
#include <string.h>

#include <vector>

namespace memory {
static std::vector<char> sdram;
static const char* base = nullptr;

void LineFetch::watch(const void* from, int bytes) {
    base = (const char*)from;
    sdram.assign(base, base + bytes);
}
void LineFetch::written(const void* at, int bytes) {
    const char* const p = (const char*)at;
    if (p >= base && p + bytes <= base + sdram.size()) memcpy(sdram.data() + (p - base), p, (size_t)bytes);   // (a test's second reverb is not watched)
}
bool LineFetch::idle() { return true; }
void LineFetch::add(int, void* to, const void* from, int bytes) {
    const long at = (const char*)from - base;
    if ((uintptr_t)from % kLine || bytes % kLine || at < 0 || at + bytes > (long)sdram.size()) abort();   // (the board's copier would stop with an error)
    memcpy(to, sdram.data() + at, (size_t)bytes);
}
void LineFetch::go(int) {}

}  // namespace memory
#endif
#endif
