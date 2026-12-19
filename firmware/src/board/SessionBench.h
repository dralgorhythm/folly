#pragma once
#include <stdint.h>

// Microbenchmarks a board session runs once per run, before the audio starts (the architecture contracts' open questions): a 16-sample
// kernel called directly or through a function pointer, and the same kernel placed in ITCM or left in flash behind the I-cache.
// Cycles per call, averaged over warm calls.
namespace board {
struct BenchResult { uint32_t direct, indirect, itcm, flash; };
BenchResult runSessionBench();
}
