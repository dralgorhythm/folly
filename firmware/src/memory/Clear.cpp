/* memset, for the whole firmware. The audio clears about sixty buffers of 64 and 128 bytes a block, and the C library's small one took a hundred cycles
   for each (1.6% of a block in the dearest Starters). In assembly, because GCC turns a clearing loop into a call to memset, and adds two counters to one it
   leaves alone. It stays in flash, in no section the ITCM list names: start-up code calls it before ITCM is filled. */
#include <stddef.h>

extern "C" __attribute__((naked, used, section(".text.clear"))) void* memset(void*, int, size_t) {
    __asm__ volatile(
        "   uxtb  r1, r1\n"
        "   orr   r1, r1, r1, lsl #8\n"
        "   orr   r1, r1, r1, lsl #16\n"
        "   mov   r3, r0\n"
        "   cmp   r2, #8\n"
        "   blo   5f\n"
        "1: tst   r3, #3\n"            /* bytes up to a whole word */
        "   beq   2f\n"
        "   strb  r1, [r3], #1\n"
        "   subs  r2, r2, #1\n"
        "   b     1b\n"
        "2: subs  r2, r2, #32\n"
        "   blo   4f\n"
        "   .p2align 3\n"
        "3: strd  r1, r1, [r3, #8]\n"   /* eight words a turn */
        "   strd  r1, r1, [r3, #16]\n"
        "   strd  r1, r1, [r3, #24]\n"
        "   strd  r1, r1, [r3], #32\n"
        "   subs  r2, r2, #32\n"
        "   bhs   3b\n"
        "4: adds  r2, r2, #28\n"        /* the words left: r2 is 4 less than the bytes left */
        "   bmi   7f\n"
        "6: str   r1, [r3], #4\n"
        "   subs  r2, r2, #4\n"
        "   bpl   6b\n"
        "7: adds  r2, r2, #4\n"
        "5: cbz   r2, 9f\n"             /* the bytes left */
        "8: strb  r1, [r3], #1\n"
        "   subs  r2, r2, #1\n"
        "   bne   8b\n"
        "9: bx    lr\n");
}
