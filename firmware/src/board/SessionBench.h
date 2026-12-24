#pragma once
#include <stdint.h>

// Microbenchmarks a board session runs once per run, before the audio starts (the architecture contracts' open questions): a 16-sample
// kernel called directly or through a function pointer, and the same kernel placed in ITCM or left in flash behind the I-cache.
// Cycles per call, averaged over warm calls.
// filter: PRISM's two most played filters, 16 samples of one voice, in the forms below. An instruction count can't tell them apart: the difference
// is what the core waits for between one result and the next (#1592).
namespace board {
enum FilterForm : uint8_t { kSvf, kSvfApart, kSvfTwo, kLadder, kLadderScaled, kLadderApart, kLadderTwo, kFilterForms };
constexpr const char* kFilterFormNames[kFilterForms] = {"svf", "svf_apart", "svf_two", "ladder", "ladder_scaled", "ladder_apart", "ladder_two"};
struct BenchResult { uint32_t direct, indirect, itcm, flash; uint16_t filter[kFilterForms]; };
BenchResult runSessionBench();
}
