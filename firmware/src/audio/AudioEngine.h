#ifndef __AUDIO_ENGINE_H
#define __AUDIO_ENGINE_H

#include <stdint.h>

#include "Global.h"
#include "audio/AudioRenderer.h"
#include "audio/Hearing.h"
#include "audio/LateBlocks.h"
#include "audio/Recorder.h"
#include "perf/CycleCounter.h"

#ifndef DBOY_AUDIO_AHEAD   // render one block ahead, below the DMA's interrupt
#define DBOY_AUDIO_AHEAD 0
#endif
#ifndef DBOY_FILL_LOAD   // test builds: waits out this percent of every block
#define DBOY_FILL_LOAD 0
#endif
#if DBOY_AUDIO_AHEAD
#include "audio/AheadLoad.h"
#include "audio/BlockAhead.h"
#endif

// Owns the I2S DMA double buffer. Renders in its interrupt, so nothing else can starve it; with DBOY_AUDIO_AHEAD, in
// one just below it (audio/BlockAhead.h).
class AudioEngine {
   public:
    // Samples from a sound going out to the same coming in on the line: the output block waits its turn and plays, the
    // input waits for its block to fill, and the codec takes 24 both ways together (measured with a cable from LINE OUT
    // to LINE IN)
    static constexpr uint8_t kInputLate = (DBOY_AUDIO_AHEAD ? 3 : 2) * I2S_BLOCK_SIZE + 24;

    void setRenderer(AudioRenderer* r) { renderer_ = r; }
    void setRecorder(audio::Recorder* r, audio::LineIn* line, audio::Hearing* h) {
        recorder_ = r, line_ = line, hearing_ = h;
    }

    // Called from the HAL's half-complete (`half` 0) and complete (1) callbacks.
    void onBlock(int half);

#if DBOY_AUDIO_AHEAD
    // A block's MIDI and sync: sent when it begins to play.
    struct Sends {
        uint32_t midi;
        uint8_t sync;
    };
    void setSends(Sends (*mark)(), void (*release)(const Sends&)) {
        mark_ = mark;
        release_ = release;
    }
    void startAhead();   // enables the render's interrupt; call before the DMA starts
    void renderAhead();
    // the cycle the block being rendered counts from (Instrument::setBlockStart)
    uint32_t turnAt() const { return turnAt_; }
    // the longest from a block's turn to its render's end, in cycles; over a budget: it borrowed
    volatile uint32_t behindMax = 0;
    audio::AheadLoad load;
    audio::BusySpell busy;   // the longest the main loop waited
#endif

    uint32_t budgetCycles() const;

    perf::BlockStats stats;
    audio::LateBlocks late;   // a held-off interrupt is late without a slow render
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
    Sends spareSends_ = {}, nextSends_ = {};
    uint32_t turnAt_ = 0;
#endif
    AudioRenderer* renderer_ = nullptr;
    audio::Recorder* recorder_ = nullptr;   // all three or none
    audio::Hearing* hearing_ = nullptr;
    audio::LineIn* line_ = nullptr;
    float left_[I2S_BLOCK_SIZE];
    float right_[I2S_BLOCK_SIZE];
};

extern AudioEngine audioEngine;

#endif
