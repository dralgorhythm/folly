// Which order of the busy functions in flash makes them fight least over the instruction cache: tools/board_cost.py --order runs this.
//
//   code_order SEED TURNS < FILE     FILE: functions, songs and the first address; a weight a song; the code that lies fixed, a line
//                                    "<set> <use a song...>" each after their number; then for each function its size and its lines after
//                                    their number, "<offset> <use a song...>". Use: in how many of the song's blocks that code ran, 0..1
//
// Prints what the best order found costs, and that order. The cache has 512 sets of two lines. Over a song, a set that more than two lines of a block
// share is read from flash again for each of them, block after block; two or fewer stay. Simulated annealing over the order: two functions
// change places, one moves, or a stretch turns round.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SETS = 512, LINE_BITS = 5 };
static int functions, songs;
static uint32_t start, dice;
static int *size, *first, *offset;   // a function's lines: first[f] .. first[f + 1]
static float *weight, *fixed, *use, *load;

static float lost(float lines) { return lines <= 2 ? 0 : lines < 3 ? 3 * (lines - 2) : lines; }

static double cost(const int* order) {
    memcpy(load, fixed, sizeof(float) * SETS * songs);
    uint32_t at = start;
    for (int k = 0; k < functions; ++k) {
        const int f = order[k];
        int was = -1;
        for (int i = first[f]; i < first[f + 1]; ++i) {
            const int set = (at + offset[i]) >> LINE_BITS & (SETS - 1);
            float* to = load + set * songs;
            const float *u = use + i * songs, *before = u - songs;
            if (set == was) for (int s = 0; s < songs; ++s) to[s] += u[s] > before[s] ? u[s] - before[s] : 0;   // (two places on one line: it counts once)
            else for (int s = 0; s < songs; ++s) to[s] += u[s];
            was = set;
        }
        at += size[f];
    }
    double sum = 0;
    for (int i = 0; i < SETS; ++i)
        for (int s = 0; s < songs; ++s) sum += weight[s] * lost(load[i * songs + s]);
    return sum;
}

static uint32_t roll(uint32_t n) { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; return dice % n; }
static void swap(int* a, int* b) { const int t = *a; *a = *b; *b = t; }

static void number(int* v) { if (scanf("%d", v) != 1) exit(1); }
static void row(float* v) { for (int s = 0; s < songs; ++s) if (scanf("%f", v + s) != 1) exit(1); }

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    dice = 2654435761u * (uint32_t)(atoi(argv[1]) + 1);
    const int turns = atoi(argv[2]);
    int n;
    number(&functions); number(&songs); number((int*)&start);
    if (functions < 1 || songs < 1) return 1;
    weight = calloc(songs, sizeof(float));
    fixed = calloc(SETS * songs, sizeof(float));
    load = calloc(SETS * songs, sizeof(float));
    size = calloc(functions, sizeof(int));
    first = calloc(functions + 1, sizeof(int));
    float* one = calloc(songs, sizeof(float));
    row(weight);
    for (number(&n); n > 0; --n) {
        int set;
        number(&set);
        row(one);
        for (int s = 0; s < songs; ++s) fixed[set * songs + s] += one[s];
    }
    for (int f = 0, all = 0; f < functions; ++f) {
        number(&size[f]);
        number(&n);
        offset = realloc(offset, (all + n) * sizeof(int));
        use = realloc(use, (size_t)(all + n) * songs * sizeof(float));
        for (; n > 0; --n, ++all) { number(&offset[all]); row(use + all * songs); }
        first[f + 1] = all;
    }

    const size_t bytes = (size_t)functions * sizeof(int);
    int *now = malloc(bytes), *next = malloc(bytes), *best = malloc(bytes);
    for (int f = 0; f < functions; ++f) now[f] = best[f] = f;
    double is = cost(now), least = is, weights = 0;
    for (int s = 0; s < songs; ++s) weights += weight[s];
    for (int t = 0; t < turns; ++t) {
        const double heat = weights * 3 * pow(0.02 / 3, (double)t / turns);   // from 3 lines a block to a fiftieth of one
        int p = roll(functions), q = roll(functions);
        memcpy(next, now, bytes);
        switch (roll(3)) {
            case 0: swap(next + p, next + q); break;
            case 1:
                memmove(next + p, next + p + 1, sizeof(int) * (functions - 1 - p));
                memmove(next + q + 1, next + q, sizeof(int) * (functions - 1 - q));
                next[q] = now[p];
                break;
            default:
                if (p > q) swap(&p, &q);
                for (; p < q; ++p, --q) swap(next + p, next + q);
        }
        const double then = cost(next);
        if (then > is && exp((is - then) / heat) * 65536 <= roll(65536)) continue;
        int* old = now; now = next; next = old;
        is = then;
        if (is < least) { least = is; memcpy(best, now, bytes); }
    }
    printf("%.2f\n", least / weights);
    for (int f = 0; f < functions; ++f) printf("%d\n", best[f]);
    return 0;
}
