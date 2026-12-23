// The board's instruction cache for tools/gen_itcm.py: a QEMU plugin that replays a scene's fetches through a Cortex-M7 cache (32 KB, 2-way,
// 32 B lines) at the addresses the functions have in the firmware image, and writes how often each function missed. Two caches run side by
// side: "warm" keeps its lines from block to block (nothing else runs), "flushed" starts every block empty (the main loop took all of it).
// The board sits between the two. Only what runs between scenes.cpp's sim_begin and sim_end is counted.
//
//   icache.so,map=FILE,out=FILE    map: "<functions> <sim_begin> <sim_end>", then "<harness address> <size> <firmware address> <name>" a line,
//                                  sorted by the first. out: gen_itcm.py's simulate() reads it.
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
void qemu_plugin_register_atexit_cb(qemu_plugin_id_t, void (*)(qemu_plugin_id_t, void*), void*);
size_t qemu_plugin_tb_n_insns(const struct qemu_plugin_tb*);
struct qemu_plugin_insn* qemu_plugin_tb_get_insn(const struct qemu_plugin_tb*, size_t);
uint64_t qemu_plugin_insn_vaddr(const struct qemu_plugin_insn*);

enum { WARM, FLUSHED, CACHES, SETS = 512, LINE_BITS = 5, SETTLE = 200 /* blocks before counting */, ITCM_END = 0x10000 };
#define CYCLES_PER_INSN 1.6    // an estimate from the board's voice loops
#define CYCLES_PER_MISS 20.0   // an estimate: 3 wait states, a line from flash over AXI

typedef struct { uint32_t line[SETS][2]; uint8_t oldest[SETS]; } Cache;
typedef struct {
    uint32_t at, size, board;   // its address in the harness, bytes, its address in the firmware
    char name[1024];
    uint32_t block[CACHES], dearest[CACHES];   // misses in this block, in the block that ran the most instructions
    uint64_t all[CACHES];                      // ... and over every counted block
    uint64_t ran;
} Function;
typedef struct { int function; uint32_t board; } Fetch;
typedef struct { uint32_t start; int insns, n; Fetch f[]; } Block;   // a translated block: its fetches, one per 8 B

static Function* fn;
static int functions, on, blocks;
static uint32_t beginAt, endAt;
static const char* outPath;
static Cache cache[CACHES];
static uint64_t insns, mostInsns, misses[CACHES];
static double worst[CACHES];   // cycles of the dearest block

static int miss(Cache* c, uint32_t addr) {
    const uint32_t line = addr >> LINE_BITS, set = line % SETS;
    for (int w = 0; w < 2; ++w)
        if (c->line[set][w] == line) { c->oldest[set] = !w; return 0; }
    const int w = c->oldest[set];
    c->line[set][w] = line;
    c->oldest[set] = !w;
    return 1;
}
static void empty(Cache* c) { memset(c->line, 0xff, sizeof c->line); memset(c->oldest, 0, sizeof c->oldest); }

static void blockBegins(void) {
    on = 1;
    insns = 0;
    memset(misses, 0, sizeof misses);
    empty(&cache[FLUSHED]);
    for (int i = 0; i < functions; ++i) memset(fn[i].block, 0, sizeof fn[i].block);
}
static void blockEnds(void) {
    on = 0;
    if (++blocks <= SETTLE) return;
    for (int c = 0; c < CACHES; ++c) {
        const double cycles = CYCLES_PER_INSN * insns + CYCLES_PER_MISS * misses[c];
        if (cycles > worst[c]) worst[c] = cycles;
    }
    const int most = insns > mostInsns;
    if (most) mostInsns = insns;
    for (int i = 0; i < functions; ++i) {
        for (int c = 0; c < CACHES; ++c) fn[i].all[c] += fn[i].block[c];
        if (most) memcpy(fn[i].dearest, fn[i].block, sizeof fn[i].block);
    }
}

static void executed(unsigned cpu, void* data) {
    const Block* b = data;
    if (b->start == beginAt) { blockBegins(); return; }
    if (b->start == endAt) { blockEnds(); return; }
    if (!on) return;
    insns += b->insns;
    for (int i = 0; i < b->n; ++i) {
        Function* f = &fn[b->f[i].function];
        ++f->ran;
        if (b->f[i].board < ITCM_END) continue;   // zero wait states, no cache
        for (int c = 0; c < CACHES; ++c)
            if (miss(&cache[c], b->f[i].board)) { ++f->block[c]; ++misses[c]; }
    }
}

static int find(uint32_t addr) {
    int lo = 0, hi = functions - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (addr < fn[mid].at) hi = mid - 1;
        else if (addr >= fn[mid].at + fn[mid].size) lo = mid + 1;
        else return mid;
    }
    return -1;
}
static void translated(qemu_plugin_id_t id, struct qemu_plugin_tb* tb) {
    const size_t n = qemu_plugin_tb_n_insns(tb);
    Block* b = calloc(1, sizeof *b + n * sizeof(Fetch));   // lives as long as QEMU may run it
    b->insns = (int)n;
    uint32_t last = ~0u;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t addr = (uint32_t)qemu_plugin_insn_vaddr(qemu_plugin_tb_get_insn(tb, i));
        if (i == 0) b->start = addr;
        const int f = find(addr);
        if (f < 0 || addr >> 3 == last) continue;
        last = addr >> 3;
        b->f[b->n++] = (Fetch){f, fn[f].board + (addr - fn[f].at)};
    }
    qemu_plugin_register_vcpu_tb_exec_cb(tb, executed, 0, b);
}

static void finished(qemu_plugin_id_t id, void* data) {
    const int n = blocks - SETTLE;
    if (n <= 0) return;   // no file: gen_itcm.py says the scene failed
    FILE* o = fopen(outPath, "w");
    fprintf(o, "%.0f %.0f\n", worst[WARM], worst[FLUSHED]);
    for (int i = 0; i < functions; ++i)
        if (fn[i].ran)
            fprintf(o, "%s %.2f %u %u\n", fn[i].name, (double)fn[i].all[WARM] / n, fn[i].dearest[WARM], fn[i].dearest[FLUSHED]);
    fclose(o);
}

EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv) {
    if (argc != 2) return -1;
    FILE* m = fopen(strchr(argv[0], '=') + 1, "r");
    outPath = strdup(strchr(argv[1], '=') + 1);
    if (!m || fscanf(m, "%d %x %x", &functions, &beginAt, &endAt) != 3) return -1;
    fn = calloc((size_t)functions, sizeof *fn);
    for (int i = 0; i < functions; ++i)
        if (fscanf(m, "%x %u %x %1023s", &fn[i].at, &fn[i].size, &fn[i].board, fn[i].name) != 4) return -1;
    fclose(m);
    empty(&cache[WARM]);
    qemu_plugin_register_vcpu_tb_trans_cb(id, translated);
    qemu_plugin_register_atexit_cb(id, finished, NULL);
    return 0;
}
