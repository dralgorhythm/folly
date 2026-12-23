// What a block of a song costs on the board, for tools/board_cost.py: the stress song, the same as a full mix (every shared effect), the demo song
// and every Starter, each lane sounding and the load control off. `board FIRST LAST BLOCKS [LANES UNIT UNIT UNIT [LOAD]]` plays rows FIRST..LAST-1
// and writes, a row each, "song <name> <part cycles, the mean of a block>...", "blocks <cycles / 16, a block each>" and "control <the mean rung, in
// tenths> <the deepest> <what of the lanes' own effects ran, their cost in thousandths of a voice, the mean of a block>".
// LANES lanes hold the three effects (core/Id.h; 0: none), and the load control is on if LOAD is 1, fed as main.cpp feeds it, or as with
// DBOY_AUDIO_AHEAD if it is 2.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include "../app/HostServices.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"

// boardmem.c rewrites the word at +8 with its running total each time this is called: a cycle counter
extern "C" uint32_t boardClock();
__asm(".section .boardclock,\"ax\"\n.balign 8\n.global boardClock\n.thumb_func\n.type boardClock,%function\n"
      "boardClock: ldr r0,[pc,#4]\n bx lr\n nop\n nop\n .word 0\n .word 0\n.text\n");
extern "C" __attribute__((noinline, noclone)) void boardMark() { __asm volatile("nop"); }   // before each block

namespace {
#define IN_SDRAM __attribute__((section(".sdram")))
constexpr int kBlock = I2S_BLOCK_SIZE, kWarm = 600, kMost = 60000;   // kWarm: blocks before the means start
enum Row { STRESS, FULL_MIX, DEMO_SONG, STARTERS, kRows = STARTERS + cap::kStarters };

// everything where main.cpp has it: the instrument in RAM_D1, the project and the samples in SDRAM
app::SampleLib lib IN_SDRAM;
app::Project pj IN_SDRAM;
int16_t store[app::kFactoryFrames] IN_SDRAM;
uint16_t took[kMost] IN_SDRAM;
uint32_t laneLines[cap::kLaneFxRunning * (cap::kFxLineBytes / sizeof(uint32_t))] IN_SDRAM;
int withSlots;   // lanes that hold `put`, over their own effects
core::UnitId put[cap::kLaneFx];
int control;
float load01;    // of the block before
audio::AheadLoad aheadLoad;
app::Transport tp;
float outL[kBlock], outR[kBlock];
alignas(audio::Instrument) unsigned char room[sizeof(audio::Instrument)];

const char* load(int row) {
    if (row == DEMO_SONG) { app::makeDemo(pj); app::makeDemoSong(pj); return "DEMO SONG"; }
    if (row >= STARTERS) {
        app::makeFactoryProject(2 + row - STARTERS, pj);   // (after DEMO and the empty song)
        for (app::Sound& s : pj.sounds) s.mute = 0;
        return pj.name;
    }
    app::makeStressProject(pj);
    if (row == STRESS) return "STRESS";
    pj.fx.comp[0] = 1;
    pj.fx.slots[0] = app::SLOT_CHORUS;
    for (int p = 0; p < app::kFxParts; ++p) app::setSend(pj, p, 0, 40);
    pj.fx.amp[0][0] = 2;   // CRUNCH
    pj.fx.amp[0][1] = 50;
    return "FULL MIX";
}

void play(int row, int blocks) {
    tp.~Transport();
    new (&tp) app::Transport();
    const char* const name = load(row);
    for (int p = 0; p < withSlots; ++p) {
        fx::lane::Settings& s = pj.sounds[p].slots;
        for (int i = 0; i < cap::kLaneFx; ++i) {
            s.rec[i].effect = put[i];
            if (!put[i]) continue;
            fx::lane::defaults(*fx::lane::find(put[i]), s.rec[i].v);
            s.rec[i].v[fx::lane::WET] = 500;
        }
    }
    auto* in = new (room) audio::Instrument;
    in->setLaneLines(laneLines, cap::kLaneFxRunning);
    in->init(44100.0, pj, tp, lib);
    in->setAutoDegrade(control);
    in->setLoadSource([] { return load01; });
    aheadLoad = {};
    if (control == 2) in->setAhead([] { return aheadLoad.steady(); });
    uint32_t behind = 0;
    const uint32_t budget = (uint32_t)(520e6f * (float)kBlock / 44100.0f);
    in->setCycleCounter(boardClock);
    tp.songPlaying = row == DEMO_SONG;
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    audio::Instrument::SectionCycles was;
    fx::FxSection::Cycles fxWas;
    double rungs = 0, ran = 0;
    int deepest = 0;
    for (int b = 0; b < blocks; ++b) {
        if (b == kWarm) { was = in->sectionCycles(); fxWas = in->effects().cycles(); }
        in->prebuild();
        boardMark();
        const uint32_t from = boardClock();
        in->beginBlock();   // (the interrupt's as well: audio/AudioEngine.cpp)
        in->render(outL, outR, kBlock);
        const uint32_t cycles = boardClock() - from;
        behind = (behind > budget ? behind - budget : 0) + cycles;
        aheadLoad.add(cycles, behind, budget);
        load01 = control == 2 ? aheadLoad.block() : (float)cycles / (float)budget;
        if (b >= kWarm) {
            const int rung = in->degradeLevel();
            rungs += rung;
            deepest = rung > deepest ? rung : deepest;
            for (int p = 0; p < app::kSounds; ++p) ran += in->effects().lanes().cost(p);
        }
        took[b] = (uint16_t)(cycles >> 4);   // count-ok: 16 cycles, so a block of up to a million fits
    }
    const auto& now = in->sectionCycles();
    const auto& fx = in->effects().cycles();
    const double n = blocks - kWarm;
    double lanes = 0;
    for (int p = 0; p < app::kSounds; ++p) lanes += now.part[p] - was.part[p];
    printf("song %s|lanes %.0f|sampler %.0f|effects %.0f|reverb %.0f|sequencer %.0f\nblocks", name, lanes / n, (now.sampler - was.sampler) / n, (now.fx - was.fx) / n,
           (fx.eff[1] - fxWas.eff[1]) / n, (now.seq - was.seq) / n);
    for (int b = kWarm; b < blocks; ++b) printf(" %x", took[b]);
    printf("\ncontrol %.0f %d %.0f\n", 10 * rungs / n, deepest, 1000 * ran / n);
    in->~Instrument();
}

int first, last, blocks;
extern "C" __attribute__((noinline, used)) void onStack() {
    app::buildFactorySamples(lib, store, app::kFactoryFrames);
    app::setSampleLib(&lib);
    for (int r = first; r < last && r < kRows; ++r) play(r, blocks);
    exit(0);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) { printf("%d\n", kRows); return 0; }   // count-ok: how many rows there are
    first = atoi(argv[1]);
    last = atoi(argv[2]);
    blocks = atoi(argv[3]);
    if (argc > 4) withSlots = atoi(argv[4]);
    for (int i = 0; i < cap::kLaneFx && argc > 5 + i; ++i) put[i] = (core::UnitId)atoi(argv[5 + i]);
    control = argc > 5 + cap::kLaneFx ? atoi(argv[5 + cap::kLaneFx]) : 0;
    if (blocks <= kWarm || blocks > kMost) return 1;
    // newlib's start-up leaves the stack at the top of the PSRAM; the board's is in DTCM
    __asm volatile("ldr r0, =__stack\n msr msp, r0\n isb\n b onStack");
    __builtin_unreachable();
}
