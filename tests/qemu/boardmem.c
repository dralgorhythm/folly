// The board's memory for tools/board_cost.py: a QEMU plugin that puts a Cortex-M7's caches (32 KB each, 32 B lines; data 4-way with random
// replacement, instructions 2-way) in front of SDRAM, AXI SRAM and flash, with DTCM and ITCM free, and keeps a running total of cycles: so
// much an instruction, so much a line fetched. The probe reads that total by calling boardClock(), whose literal this rewrites.
//
//   boardmem.so,clock=ADDR,mark=ADDR,rest=ADDR,itcm0=ADDR,itcm1=ADDR[,d10=ADDR,d11=ADDR][,s0=ADDR,s1=ADDR][,cold=1][,<kind>=CYCLES...][,from=N,to=N,log=FILE[,only=FILE][,used=1]]
//     d10, d11: the code that runs from RAM_D1 in the firmware. A line of it comes from the same memory over the same bus as a line of data there
//     cold: every block starts with an empty instruction cache, as if the main loop had run all of its own code in between: the most it can take
//     mark: a function the probe calls before each block. from, to, log: write what blocks N..N fetched and ran, a line each: "<pc> <address> <kind> <times>".
//     rest: one it calls when a block has ended. What runs from there to the next mark is timed and fills the caches, but is in no log
//     only: of those blocks, the ones whose numbers FILE holds
//     used: the log has a line for each place on a line of flash that ran, too: "<pc> <address> used <in how many of those blocks>"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// What this uses of qemu-plugin.h (API versions 1 and 2; Ubuntu's qemu packages ship no header).
#define EXPORT __attribute__((visibility("default")))
typedef uint64_t qemu_plugin_id_t;
typedef struct qemu_info_t qemu_info_t;
struct qemu_plugin_tb;
struct qemu_plugin_insn;
EXPORT int qemu_plugin_version = 1;
// QEMU 9 and later refuse version 1. What is used here is the same in both, and only they have this function
__attribute__((weak)) void* qemu_plugin_scoreboard_new(size_t);
__attribute__((constructor)) static void pickVersion(void) { if (qemu_plugin_scoreboard_new) qemu_plugin_version = 2; }
void qemu_plugin_register_vcpu_tb_trans_cb(qemu_plugin_id_t, void (*)(qemu_plugin_id_t, struct qemu_plugin_tb*));
void qemu_plugin_register_vcpu_tb_exec_cb(struct qemu_plugin_tb*, void (*)(unsigned, void*), int, void*);
void qemu_plugin_register_vcpu_insn_exec_cb(struct qemu_plugin_insn*, void (*)(unsigned, void*), int, void*);
void qemu_plugin_register_vcpu_mem_cb(struct qemu_plugin_insn*, void (*)(unsigned, uint32_t, uint64_t, void*), int, int, void*);
void qemu_plugin_register_atexit_cb(qemu_plugin_id_t, void (*)(qemu_plugin_id_t, void*), void*);
size_t qemu_plugin_tb_n_insns(const struct qemu_plugin_tb*);
uint64_t qemu_plugin_tb_vaddr(const struct qemu_plugin_tb*);
struct qemu_plugin_insn* qemu_plugin_tb_get_insn(const struct qemu_plugin_tb*, size_t);
uint64_t qemu_plugin_insn_vaddr(const struct qemu_plugin_insn*);
void* qemu_plugin_insn_haddr(const struct qemu_plugin_insn*);
_Bool qemu_plugin_mem_is_store(uint32_t);

enum { INSN, SD_LOAD, SD_STORE, SD_BACK, AXI_LOAD, AXI_STORE, AXI_CODE, SDRAM_CODE, FLASH, KINDS };   // SD_BACK: a changed line written back to SDRAM
static const char* const kNames[KINDS] = {"insn", "sdram.load", "sdram.store", "sdram.back", "axi.load", "axi.store", "axi.code", "sdram.code", "flash"};
static double cycles[KINDS];
static double total;

enum { LINE_BITS = 5, DSETS = 256, DWAYS = 4, ISETS = 512, IWAYS = 2, SDRAM = 0x60000000, PERIPHERALS = 0x70000000, DTCM = 0x20300000, DTCM_END = 0x20400000 };
static uint32_t dtag[DSETS][DWAYS], itag[ISETS][IWAYS];   // a line's number + 1; 0: empty
static uint8_t dirty[DSETS][DWAYS], oldest[ISETS];
static uint32_t dice = 1;
static uint32_t clockAt, markAt, restAt, itcm0, itcm1, d10, d11, s0, s1, cold, used;
static uint32_t* clockWord;

enum { SEEN = 1 << 18 };
static struct { uint32_t pc, line, times; int kind; } seen[SEEN];   // an open hash: what the logged blocks fetched
static int block, resting, from = -1, to = -1;
static char logName[256];
static uint8_t* only;   // a byte a block, 0 .. to

static int logs(void) { return !resting && block >= from && block <= to && (!only || only[block]); }

static void noted(uint32_t pc, uint32_t line, int kind, uint32_t times) {
    if (!logs()) return;
    uint32_t h = (pc * 2654435761u ^ line * 40503u ^ (uint32_t)kind) & (SEEN - 1);
    while (seen[h].times && (seen[h].pc != pc || seen[h].line != line || seen[h].kind != kind)) h = (h + 1) & (SEEN - 1);
    seen[h].pc = pc;
    seen[h].line = line;
    seen[h].kind = kind;
    seen[h].times += times;
}

static void fetched(uint32_t pc, uint32_t line, int kind) {
    total += cycles[kind];
    noted(pc, line, kind, 1);
}

static void onMark(unsigned cpu, void* p) {
    ++block;
    resting = 0;
    if (cold) memset(itag, 0, sizeof itag);
}
static void onRest(unsigned cpu, void* p) { resting = 1; }
static void onClock(unsigned cpu, void* p) { *clockWord = (uint32_t)(uint64_t)total; }

static void onMemory(unsigned cpu, uint32_t info, uint64_t address, void* pc) {
    const uint32_t a = (uint32_t)address;
    if (a >= PERIPHERALS || (a >= DTCM && a < DTCM_END) || (a >= clockAt && a < clockAt + 16)) return;
    const int store = qemu_plugin_mem_is_store(info), sdram = a >= SDRAM;
    const uint32_t line = a >> LINE_BITS, set = line % DSETS;
    int way = -1;
    for (int k = 0; k < DWAYS; ++k) {
        if (dtag[set][k] == line + 1) { dirty[set][k] |= store; return; }
        if (!dtag[set][k]) way = k;
    }
    if (way < 0) {
        dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
        way = dice % DWAYS;
        if (dirty[set][way] && dtag[set][way] - 1 >= (uint32_t)SDRAM >> LINE_BITS) total += cycles[SD_BACK];
    }
    dtag[set][way] = line + 1;
    dirty[set][way] = store;
    fetched((uint32_t)(uintptr_t)pc, line, sdram ? (store ? SD_STORE : SD_LOAD) : store ? AXI_STORE : AXI_LOAD);
}

typedef struct { double cycles; uint32_t pc, insns; int n; uint32_t at[]; } Run;   // a run of instructions with no branch in it, and its first address on each flash line it lies on
static struct { uint32_t pc, last, blocks; } ran[SEEN];   // an open hash: the places that ran, and in how many logged blocks

static void ranIn(uint32_t pc) {
    uint32_t h = (pc * 2654435761u) & (SEEN - 1);
    while (ran[h].blocks && ran[h].pc != pc) h = (h + 1) & (SEEN - 1);
    if (ran[h].blocks && ran[h].last == (uint32_t)block) return;
    ran[h].pc = pc;
    ran[h].last = (uint32_t)block;
    ++ran[h].blocks;
}

static void onRun(unsigned cpu, void* p) {
    const Run* r = p;
    total += r->cycles;
    noted(r->pc, 0, INSN, r->insns);
    const int count = used && logs();
    for (int i = 0; i < r->n; ++i) {
        const uint32_t line = r->at[i] >> LINE_BITS, set = line % ISETS;
        if (count) ranIn(r->at[i]);
        if (itag[set][0] == line + 1 || itag[set][1] == line + 1) continue;
        itag[set][oldest[set]] = line + 1;
        oldest[set] ^= 1;
        const uint32_t a = r->at[i];
        fetched(a, line, a >= d10 && a < d11 ? AXI_CODE : a >= s0 && a < s1 ? SDRAM_CODE : FLASH);
    }
}

static void onTranslate(qemu_plugin_id_t id, struct qemu_plugin_tb* tb) {
    const size_t n = qemu_plugin_tb_n_insns(tb);
    Run* r = malloc(sizeof(Run) + (n + 1) * sizeof(uint32_t));   // (QEMU keeps it: freed with the process)
    r->cycles = (double)n * cycles[INSN];
    r->pc = (uint32_t)qemu_plugin_tb_vaddr(tb);
    r->insns = (uint32_t)n;
    r->n = 0;
    uint32_t last = 0xFFFFFFFF;
    for (size_t i = 0; i < n; ++i) {
        struct qemu_plugin_insn* in = qemu_plugin_tb_get_insn(tb, i);
        const uint32_t at = (uint32_t)qemu_plugin_insn_vaddr(in);
        if (at == clockAt) {
            clockWord = (uint32_t*)((char*)qemu_plugin_insn_haddr(in) + 8);   // boardClock's literal: tests/qemu/board.cpp
            qemu_plugin_register_vcpu_insn_exec_cb(in, onClock, 0, 0);
        }
        if (at == markAt) qemu_plugin_register_vcpu_insn_exec_cb(in, onMark, 0, 0);
        if (at == restAt) qemu_plugin_register_vcpu_insn_exec_cb(in, onRest, 0, 0);
        if ((at < itcm0 || at >= itcm1) && at >> LINE_BITS != last) { last = at >> LINE_BITS; r->at[r->n++] = at; }
        qemu_plugin_register_vcpu_mem_cb(in, onMemory, 0, 3 /* loads and stores */, (void*)(uintptr_t)at);
    }
    qemu_plugin_register_vcpu_tb_exec_cb(tb, onRun, 0, r);
}

static void onExit(qemu_plugin_id_t id, void* p) {
    FILE* f = logName[0] ? fopen(logName, "w") : 0;
    if (!f) return;
    for (int h = 0; h < SEEN; ++h)
        if (seen[h].times) fprintf(f, "%x %x %s %u\n", seen[h].pc, seen[h].line << LINE_BITS, kNames[seen[h].kind], seen[h].times);
    for (int h = 0; h < SEEN; ++h)
        if (ran[h].blocks) fprintf(f, "%x %x used %u\n", ran[h].pc, ran[h].pc >> LINE_BITS << LINE_BITS, ran[h].blocks);
    fclose(f);
}

EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv) {
    for (int i = 0; i < argc; ++i) {
        char* v = strchr(argv[i], '=');
        if (!v) return -1;
        *v++ = 0;
        if (!strcmp(argv[i], "clock")) clockAt = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "mark")) markAt = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "rest")) restAt = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "itcm0")) itcm0 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "itcm1")) itcm1 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "d10")) d10 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "d11")) d11 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "s0")) s0 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "s1")) s1 = strtoul(v, 0, 16);
        else if (!strcmp(argv[i], "cold")) cold = atoi(v);
        else if (!strcmp(argv[i], "used")) used = atoi(v);
        else if (!strcmp(argv[i], "from")) from = atoi(v);
        else if (!strcmp(argv[i], "to")) to = atoi(v);
        else if (!strcmp(argv[i], "only")) {   // (after `to`)
            FILE* f = fopen(v, "r");
            if (!f || to < 0) return -1;
            only = calloc((size_t)to + 1, 1);
            for (int b; fscanf(f, "%d", &b) == 1;) if (b >= 0 && b <= to) only[b] = 1;
            fclose(f);
        }
        else if (!strcmp(argv[i], "log")) snprintf(logName, sizeof logName, "%s", v);
        else {
            int k = 0;
            while (k < KINDS && strcmp(argv[i], kNames[k])) ++k;
            if (k == KINDS) return -1;
            cycles[k] = atof(v);
        }
    }
    qemu_plugin_register_vcpu_tb_trans_cb(id, onTranslate);
    qemu_plugin_register_atexit_cb(id, onExit, 0);
    return 0;
}
