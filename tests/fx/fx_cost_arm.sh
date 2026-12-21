#!/usr/bin/env bash
# Cortex-M7 instructions per sample of FxSection::process on the stress scene (tests/fx/fx_cost.cpp), under QEMU mps2-an500 with
# -icount: deterministic, no cache or wait states (a board run converts them). The firmware's flags for src/fx and the DSP (float, fast
# math, half rate, single-precision literals, -O2). Needs arm-none-eabi-g++ (newlib) and qemu-system-arm.
#   tests/fx/fx_cost_arm.sh [SECONDS [OUT.f32]]   OUT: the M7's render (compare two builds: SNR or bit-identity)
#      FX_COST_SENDS=1 (delay alone), 2 (reverb alone), 0 (the mix stage alone); FX_HALF_RATE=0; FX_COST_PROBE=1 (reverb lines cut short); FX_COST_PREFETCH=1 (DBOY_PLATE_PREFETCH); FX_COST_FUSE=1 (DBOY_PLATE_FUSE); FX_COST_DELAY_MODEL=0..5; FX_COST_REVERB_MODEL=0..3
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
S=${1:-2}
OUT=${2:+$(realpath -m "$2")}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
D=$R/firmware/dsp
FL=(-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti
    -fno-threadsafe-statics -fno-math-errno -fsingle-precision-constant -std=gnu++17 -w -Dthread_local= -DNEMESIS_DSP_FLOAT=1
    -DNEMESIS_DSP_FAST_MATH=1 -DNEMESIS_FORK_EXACT=1 -DNEMESIS_FORK_APPROX=1 -DDSP_IS_FORK=1 -DFX_HALF_RATE=${FX_HALF_RATE:-1}
    -DFX_COST_ARM=1 -DFX_COST_SENDS=${FX_COST_SENDS:-3} -DFX_COST_SECONDS=$S ${FX_COST_COMP:+-DFX_COST_COMP=$FX_COST_COMP} ${FX_COST_PROBE:+-DFX_COST_PROBE=$FX_COST_PROBE} ${FX_COST_PREFETCH:+-DDBOY_PLATE_PREFETCH=$FX_COST_PREFETCH} ${FX_COST_FUSE:+-DDBOY_PLATE_FUSE=$FX_COST_FUSE} ${FX_COST_DELAY_MODEL:+-DFX_COST_DELAY_MODEL=$FX_COST_DELAY_MODEL} ${FX_COST_REVERB_MODEL:+-DFX_COST_REVERB_MODEL=$FX_COST_REVERB_MODEL} ${OUT:+-DFX_COST_OUT=\"$OUT\"} -DDBOY_FX_GOLDEN_DIR=\"\" -I"$R/firmware/src" -I"$D/include")
cat > "$T/start.cpp" <<'C'
#include <stdint.h>
extern "C" void _mainCRTStartup(void);
extern "C" uint32_t __stack;
extern "C" void Reset_Handler(void) {
    *(volatile uint32_t*)0xE000ED88 |= 0xFu << 20;   // CPACR: the FPU on
    __asm volatile("dsb\n isb");
    _mainCRTStartup();
}
extern "C" void Fault_Handler(void) { for (;;) {} }
__attribute__((section(".vectors"), used)) const void* const kVectors[16] = {&__stack, (void*)Reset_Handler, (void*)Fault_Handler,
    (void*)Fault_Handler, (void*)Fault_Handler, (void*)Fault_Handler, (void*)Fault_Handler};
C
cat > "$T/link.ld" <<'L'
MEMORY { CODE (rx) : ORIGIN = 0x00000000, LENGTH = 4M  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 4M }
ENTRY(Reset_Handler)
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4); __preinit_array_start = .; KEEP(*(.preinit_array)) __preinit_array_end = .;
    __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) __init_array_end = .;
    __fini_array_start = .; KEEP(*(.fini_array)) __fini_array_end = .; } > CODE
  .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
  .data : { *(.data*) } > RAM
  .bss (NOLOAD) : { __bss_start__ = .; *(.bss*) *(COMMON) . = ALIGN(8); __bss_end__ = .; } > RAM
  end = .; __end__ = .;
  __stack = ORIGIN(RAM) + LENGTH(RAM); __StackTop = __stack;
}
L
SRCS=("$R/tests/fx/fx_cost.cpp" "$R"/firmware/src/fx/*.cpp "$R/firmware/src/app/FxParams.cpp" "$R/firmware/src/engines/Colour.cpp" "$D/src/ReverbCore.cpp" "$D/src/DelayCore.cpp"
      "$D/src/CompEffect.cpp" "$D/src/GampEffect.cpp" "$D/src/Oversampler.cpp" "$D/src/EnvelopeFollower.cpp" "$D/src/Svf.cpp")
arm-none-eabi-g++ "${FL[@]}" "$T/start.cpp" "${SRCS[@]}" -T "$T/link.ld" --specs=rdimon.specs -Wl,--gc-sections -lm -o "$T/fx.elf"
qemu-system-arm -M mps2-an500 -cpu cortex-m7 -nographic -monitor none -serial none -semihosting-config enable=on,target=native \
    -icount shift=0 -kernel "$T/fx.elf"
