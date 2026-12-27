// For a program under tests/qemu/boardmem.c (tools/board_cost.py Board). Include it in one file only.
#pragma once
#include <stdint.h>

// a cycle counter: boardmem.c rewrites the word at +8 with its running total each time this is called
extern "C" uint32_t boardClock();
__asm(".section .boardclock,\"ax\"\n.balign 8\n.global boardClock\n.thumb_func\n.type boardClock,%function\n"
      "boardClock: ldr r0,[pc,#4]\n bx lr\n nop\n nop\n .word 0\n .word 0\n.text\n");
extern "C" __attribute__((noinline, noclone)) void boardMark() { __asm volatile("nop"); }   // before each block
extern "C" __attribute__((noinline, noclone)) void boardRest() { __asm volatile("nop"); }   // after it: what runs until the next mark is in no
                                                                                            // block's log

// newlib starts with the stack at the top of the PSRAM; the board's is in DTCM. The program goes on in its onStack(), which ends with exit().
extern "C" __attribute__((noinline, used)) void onStack();
[[noreturn]] inline void toBoardStack() {
    __asm volatile("ldr r0, =__stack\n msr msp, r0\n isb\n b onStack");
    __builtin_unreachable();
}
