#include "memory/Mpu.h"

#include "main.h"
#include "memory/DmaBuffers.h"
#include "memory/Packed.h"
#include "memory/SdramHeap.h"

extern "C" uint8_t _ed1code[];   // the linker's: the end of what memory::unpack() copies to the start of RAM_D1

namespace {

// maintenance by address must cover whole cache lines
constexpr uintptr_t kLine = 32;

constexpr uint8_t sizeField(uint32_t bytes) {
    uint8_t n = 0;
    while ((1u << (n + 1)) < bytes) ++n;
    return n;
}

void setRegion(uint8_t number, uint32_t base, uint32_t bytes, uint8_t access, uint8_t typeExt, bool cacheable,
               bool bufferable, bool shareable, bool executeNever, uint8_t eighthsOff = 0) {
    MPU_Region_InitTypeDef r = {};
    r.Enable = MPU_REGION_ENABLE;
    r.Number = number;
    r.BaseAddress = base;
    r.Size = sizeField(bytes);
    r.SubRegionDisable = eighthsOff;   // a bit an eighth, lowest first: there the region under it applies
    r.TypeExtField = typeExt;
    r.AccessPermission = access;
    r.DisableExec = executeNever ? MPU_INSTRUCTION_ACCESS_DISABLE : MPU_INSTRUCTION_ACCESS_ENABLE;
    r.IsShareable = shareable ? MPU_ACCESS_SHAREABLE : MPU_ACCESS_NOT_SHAREABLE;
    r.IsCacheable = cacheable ? MPU_ACCESS_CACHEABLE : MPU_ACCESS_NOT_CACHEABLE;
    r.IsBufferable = bufferable ? MPU_ACCESS_BUFFERABLE : MPU_ACCESS_NOT_BUFFERABLE;
    HAL_MPU_ConfigRegion(&r);
}

}   // namespace

namespace memory {

void mpuConfigure() {
    HAL_MPU_Disable();
    for (uint32_t n = 0; n < MPU->TYPE >> MPU_TYPE_DREGION_Pos; ++n) {   // whatever the bootloader left
        MPU->RNR = n;
        MPU->RASR = 0;
    }
#ifdef DBOY_SOUND_IN_SRAM
    RCC->AHB2ENR |= RCC_AHB2ENR_D2SRAM1EN | RCC_AHB2ENR_D2SRAM2EN;   // off after reset (RM0468); SRAM4's is on
    (void)RCC->AHB2ENR;   // read back, so the clock is on before the first access
#endif

    // 0. No access, execute-never over 0x60000000-0xDFFFFFFF: the Cortex-M7 may speculatively read Normal memory, and a
    // PLD can line-fill a faulting address (ES0491 2.1.1). Regions 3/4 re-open the SDRAM. 0x87 disables subregions 0-2
    // and 7 (512 MB each): the default map applies there.
    {
        MPU_Region_InitTypeDef r = {};
        r.Enable = MPU_REGION_ENABLE;
        r.Number = 0;
        r.BaseAddress = 0x00000000;
        r.Size = MPU_REGION_SIZE_4GB;
        r.SubRegionDisable = 0x87;
        r.TypeExtField = MPU_TEX_LEVEL0;
        r.AccessPermission = MPU_REGION_NO_ACCESS;
        r.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
        r.IsShareable = MPU_ACCESS_SHAREABLE;
        r.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
        r.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;
        HAL_MPU_ConfigRegion(&r);
    }

    // 1. I2S DMA buffers: TEX=1 with C=0 B=0 = Normal, non-cacheable.
    setRegion(1, (uint32_t)&dmaBuffers, sizeof(DmaBuffers), MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, false, false, true,
              true);

    // 2. SRAM4 (D3): written uncached while it takes its code. Its first 2 KB stay uncached, for a transfer's bytes
    // (unused so far).
    setRegion(2, 0x38000000, 16 * 1024, MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, false, false, true, true);

    // 6. SRAM1/2 (D2): written uncached while it takes its code; mpuSealPacked() caches it then. In a probe build it is
    // the debug mailbox, uncached as the probe reads and writes it behind the core's back.
    setRegion(6, 0x30000000, 32 * 1024, MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, false, false, true, true);

    // 3. No access: nothing is there past the 16 MB.
    setRegion(3, 0xC0000000, 256u * 1024u * 1024u, MPU_REGION_NO_ACCESS, MPU_TEX_LEVEL0, false, false, false, true);

    // 4. The SDRAM: TEX=1, C=1, B=1 = Normal, write-back write-allocate. As Device memory, the default
    // here, an unaligned store (a packed struct member) is a UsageFault.
    setRegion(4, 0xC0000000, 16u * 1024u * 1024u, MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, true, true, false, true);

    // 5. ITCM starts at 0: a write through a null pointer would patch the hottest audio code. The linker starts ITCMRAM
    // at 0x100.
    setRegion(5, 0x00000000, 256, MPU_REGION_NO_ACCESS, MPU_TEX_LEVEL0, false, false, false, true);

    // The FMC NOR/PSRAM bank 1 is enabled after reset, with nothing fitted. SystemInit() may leave it so after the
    // bootloader. Clear only its enable bit (BCR1 bit 31 is the whole FMC's).
    FMC_Bank1_R->BTCR[0] &= ~FMC_BCRx_MBKEN;

    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);   // the default map elsewhere

    SCB_InvalidateDCache();
    SCB_EnableDCache();
}

void mpuSealPacked() {
    // Region 7 is the smallest power of two that holds the packed part. The eighths at its start that are the heap's
    // stay open (region 4), and region 9 opens the heap's share of the next one. Past 1 MB, region 11 guards what lies
    // before it, 128 KB at most (the linker script asserts it).
    constexpr uint32_t most = 1024 * 1024, region = kPackedBytes > most ? most : 2u << sizeField(kPackedBytes),
                       eighth = region / 8, end = kSdram + kSdramBytes;
    static_assert(end % region == 0 && kPackedBytes % kGivenStep == 0 && kGivenStep >= eighth / 8,
                  "PACKED_BYTES (firmware/CMakeLists.txt) is in steps of 16 KB");
    const uint32_t kept = kPackedBytes - (uint32_t)packedGiven(), before = kept > region ? kept - region : 0;
    const uint32_t open = region + before - kept, whole = open / eighth;
    cleanBeforeDma((const void*)(end - kPackedBytes), kPackedBytes);
    constexpr uint32_t ramD1 = 0x24000000;
    const uint32_t copied = (uint32_t)(uintptr_t)_ed1code - ramD1;
    cleanBeforeDma((const void*)ramD1, copied);   // some of it is code, which is fetched past the D-cache
    const uint32_t fast = 2u << sizeField(copied);   // the last eighth that is not full stays open
    setRegion(10, ramD1, fast, MPU_REGION_PRIV_RO_URO, MPU_TEX_LEVEL1, true, true, false, false,
              (uint8_t)(0xFF << copied / (fast / 8)));
#ifdef DBOY_SOUND_IN_SRAM
    // Code lies there now, written while neither was cached, so the D-cache holds none of it. The first 2 KB of SRAM4
    // stay region 2's.
    __DSB();
    setRegion(6, 0x30000000, 32 * 1024, MPU_REGION_PRIV_RO_URO, MPU_TEX_LEVEL1, true, true, false, false);
    setRegion(8, 0x38000000, 16 * 1024, MPU_REGION_PRIV_RO_URO, MPU_TEX_LEVEL1, true, true, false, false, 1);
#endif
    // not execute-never: code runs from it
    setRegion(7, end - region, region, MPU_REGION_PRIV_RO_URO, MPU_TEX_LEVEL1, true, true, false, false,
              (uint8_t)((1u << whole) - 1));
    setRegion(9, end - region + whole * eighth, eighth, MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, true, true, false, true,
              (uint8_t)(0xFF << open % eighth / (eighth / 8)));
    constexpr uint32_t more = 8 * kGivenStep;
    setRegion(11, end - region - more, more, MPU_REGION_PRIV_RO_URO, MPU_TEX_LEVEL1, true, true, false, false,
              (uint8_t)((1u << (more - before) / kGivenStep) - 1));
    SCB_InvalidateICache();   // has its own barriers
}

void cleanBeforeDma(const void* p, size_t len) {
    const uintptr_t start = (uintptr_t)p & ~(kLine - 1);
    const uintptr_t end = ((uintptr_t)p + len + kLine - 1) & ~(kLine - 1);
    SCB_CleanDCache_by_Addr((uint32_t*)start, (int32_t)(end - start));
}

void invalidateAfterDma(void* p, size_t len) {
    // Off a line boundary it would also throw away what the CPU last wrote to the neighbours.
    if (((uintptr_t)p | len) & (kLine - 1)) Error_Handler();
    const uintptr_t start = (uintptr_t)p & ~(kLine - 1);
    const uintptr_t end = ((uintptr_t)p + len + kLine - 1) & ~(kLine - 1);
    SCB_InvalidateDCache_by_Addr((uint32_t*)start, (int32_t)(end - start));
}

}   // namespace memory
