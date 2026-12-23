#ifndef __AUDIO_ENGINE_H
#define __AUDIO_ENGINE_H

#include <stdint.h>

#include "Global.h"
#include "audio/AudioRenderer.h"
#include "audio/LateBlocks.h"
#include "audio/Recorder.h"
#include "perf/CycleCounter.h"

#ifndef DBOY_AUDIO_AHEAD   // a block is rendered one ahead, below the DMA's interrupt (firmware/CMakeLists.txt)
#define DBOY_AUDIO_AHEAD 0
#endif
#ifndef DBOY_AHEAD_LOAD   // the load control spends that block (firmware/CMakeLists.txt)
#define DBOY_AHEAD_LOAD 0
#endif
#if DBOY_AHEAD_LOAD && !DBOY_AUDIO_AHEAD
#error "DBOY_AHEAD_LOAD needs DBOY_AUDIO_AHEAD: without it no block is made ahead"
#endif
#ifndef DBOY_FILL_LOAD   // test builds: the share of every block, in percent, that is waited out (firmware/CMakeLists.txt)
#define DBOY_FILL_LOAD 0
#endif
#if DBOY_AUDIO_AHEAD
#include "audio/BlockAhead.h"
#endif
#if DBOY_AHEAD_LOAD
#include "audio/AheadLoad.h"
#endif

// Owns the I2S DMA double buffer. The half/full-transfer interrupts each hand the engine one
// I2S_BLOCK_SIZE block; the engine renders it, converts to the codec's 32-bit format and records
// the cycles spent. Rendering happens in the interrupt, so nothing else in the firmware can starve it.
// With DBOY_AUDIO_AHEAD it happens in an interrupt of its own right below that one (audio/BlockAhead.h).
class AudioEngine {
   public:
    void setRenderer(AudioRenderer* r) { renderer_ = r; }
    void setRecorder(audio::Recorder* r) { recorder_ = r; }

    // Called from HAL_I2SEx_TxRxHalfCpltCallback / TxRxCpltCallback. `half` is 0 for the first
    // half-buffer, 1 for the second.
    void onBlock(int half);

#if DBOY_AUDIO_AHEAD
    // What a block sends besides sound (MIDI, sync). It is noted when the block is rendered and goes out when the block begins to play,
    // however late the render was.
    struct Sends { uint32_t midi; uint8_t sync; };
    void setSends(Sends (*mark)(), void (*release)(const Sends&)) { mark_ = mark; release_ = release; }
    void startAhead();      // the render's interrupt on; before the DMA starts
    void renderAhead();     // that interrupt
    uint32_t turnAt() const { return turnAt_; }   // the block being rendered: the cycle it is counted from (Instrument::setBlockStart)
    volatile uint32_t behindMax = 0;              // the longest from a block's turn to its render's end, in cycles: over a budget, it borrowed
#if DBOY_AHEAD_LOAD
    audio::AheadLoad load;                        // what the load control judges
#endif
    audio::BusySpell busy;                        // the longest the main loop had to wait for renders
#endif

    // Budget for one block in CPU cycles at the current core clock (the "100%" of the CPU meter).
    uint32_t budgetCycles() const;

    // CPU load of the last / worst block as a fraction of the budget.

    perf::BlockStats stats;      // how long the renders take
    audio::LateBlocks late;      // ... and whether they were in time, which a hold on the interrupt spoils without a slow render
    volatile uint32_t i2sOverruns = 0;
    volatile uint32_t i2sUnderruns = 0;

   private:
    void renderBlock(const uint32_t* rx);
    void toCodec(uint32_t* out) const;
#if DBOY_AUDIO_AHEAD
    audio::BlockAhead<I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT> ahead_;
    uint32_t words_[I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT];
    Sends (*mark_)() = nullptr;
    void (*release_)(const Sends&) = nullptr;
    Sends spareSends_ = {}, nextSends_ = {};   // of the spare block, and of the block that plays next
    uint32_t turnAt_ = 0;
#endif
    AudioRenderer* renderer_ = nullptr;
    audio::Recorder* recorder_ = nullptr;
    float left_[I2S_BLOCK_SIZE];
    float right_[I2S_BLOCK_SIZE];
};

extern AudioEngine audioEngine;

#endif
