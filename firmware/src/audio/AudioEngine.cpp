#include "audio/AudioEngine.h"

#include "core/Scaled.h"
#include "i2s.h"
#include "main.h"
#include "memory/DmaBuffers.h"

extern uint32_t SystemCoreClock;

AudioEngine audioEngine;

uint32_t AudioEngine::budgetCycles() const {
    return (uint32_t)((double)SystemCoreClock * I2S_BLOCK_SIZE / AUDIO_SAMPLE_RATE);
}

#if DBOY_AUDIO_AHEAD
// SWPMI1 is unused on this board: its line is the render's. The level between it and the audio DMA is for short work
// that can't wait while late blocks catch up: the knobs, the keys' lines, and MIDI, whose receiver holds 5 ms.
static constexpr IRQn_Type kRenderIrq = SWPMI1_IRQn;
static constexpr uint32_t kUrgentLevel = 1, kRenderLevel = 2;
#endif

void AudioEngine::onBlock(int half) {
    const uint32_t t0 = perf::cycles();

    // The HAL leaves the I2S error interrupts off, so poll: an rx overrun can shift word alignment for good.
    const uint32_t sr = SPI3->SR;
    if (sr & SPI_SR_OVR) {
        ++i2sOverruns;
        SPI3->IFCR = SPI_IFCR_OVRC;
    }
    if (sr & SPI_SR_UDR) {
        ++i2sUnderruns;
        SPI3->IFCR = SPI_IFCR_UDRC;
    }

    const uint32_t* const rx = &i2s_rxBuffer[half * I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT];
#if DBOY_AUDIO_AHEAD
    const uint32_t missed = ahead_.missed;
    if (release_) release_(nextSends_);
    if (ahead_.handOver(i2s_txBuffer, half, line_ && line_->on() ? rx : nullptr, t0)) nextSends_ = spareSends_;
    NVIC_SetPendingIRQ(kRenderIrq);
#else
    renderBlock(rx);
    toCodec(&i2s_txBuffer[half * I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT]);
#endif

    const uint32_t budget = budgetCycles();
    // which half plays, by what the DMA has left of its round
    const bool second = __HAL_DMA_GET_COUNTER(hi2s3.hdmatx) <= I2S_TOTAL_BUFFER_SIZE / 2;
    late.add(t0, half, second ? 1 : 0, budget);
#if DBOY_AUDIO_AHEAD
    late.count = late.count + (ahead_.missed - missed);   // the DMA was in time, but a block was not ready
#else
    stats.add(perf::cycles() - t0, budget);
#endif
#if DBOY_FILL_LOAD && !DBOY_AUDIO_AHEAD
    while (perf::cycles() - t0 < budget / 100u * DBOY_FILL_LOAD) __NOP();
#endif
}

static_assert(I2S_BLOCK_SIZE <= audio::LineIn::kMost, "the line input holds a block");
static_assert(I2S_BLOCK_SIZE % 32 == 0 && I2S_BLOCK_SIZE <= 64,
              "what an effect a lane holds is promised (fx/lane/LaneFx.h, process)");

// `rx`: the line input.
void AudioEngine::renderBlock(const uint32_t* rx) {
    if (renderer_) {
        renderer_->beginBlock();
        renderer_->render(left_, right_, I2S_BLOCK_SIZE);
    } else {
        for (int i = 0; i < I2S_BLOCK_SIZE; ++i) left_[i] = right_[i] = 0.0f;
    }
    if (!recorder_) return;
    if (line_->on()) line_->block(rx, I2S_BLOCK_SIZE);
    const BarNow now =
        renderer_ && (recorder_->inBars() || hearing_->on()) ? renderer_->barNow(I2S_BLOCK_SIZE) : BarNow{};
    const float* const lane = renderer_ ? renderer_->heardLane() : nullptr;
    if (hearing_->on()) hearing_->block(*line_, lane, I2S_BLOCK_SIZE, now, kInputLate);
    if (renderer_) recorder_->laneGain(renderer_->heardGain());
    recorder_->block(*line_, left_, right_, I2S_BLOCK_SIZE, now, lane);
    if (renderer_) renderer_->laneGoesOut(recorder_->lanePlaysOn());
}

void AudioEngine::toCodec(uint32_t* out) const {
    for (int i = 0; i < I2S_BLOCK_SIZE; ++i) {
        out[2 * i] = (uint32_t)core::fixed<31>(left_[i]);
        out[2 * i + 1] = (uint32_t)core::fixed<31>(right_[i]);
    }
}

#if DBOY_AUDIO_AHEAD
void AudioEngine::startAhead() {
    HAL_NVIC_SetPriority(USART1_IRQn, kUrgentLevel, 0);   // MIDI IN
    HAL_NVIC_SetPriority(USART6_IRQn, kUrgentLevel, 0);   // MIDI OUT
    HAL_NVIC_SetPriority(kRenderIrq, kRenderLevel, 0);
    HAL_NVIC_EnableIRQ(kRenderIrq);
}

void AudioEngine::renderAhead() {
    static uint32_t silence[I2S_BLOCK_SIZE * I2S_CHANNEL_COUNT];   // never written; const would put the zeros in flash
    const uint32_t budget = budgetCycles();
    busy.begin(perf::cycles());
    while (ahead_.due()) {
        const uint32_t t0 = perf::cycles();
        const auto* turn = ahead_.turn();
        const uint32_t due = turn ? turn->at : t0;
        turnAt_ = due + budget;   // the spare delays the sound by a block: stamps count from when it is heard
        renderBlock(turn && turn->heard ? turn->rx : silence);
        toCodec(words_);
        const Sends sends = mark_ ? mark_() : Sends{};
        const uint32_t was = __get_PRIMASK();
        __disable_irq();
        (ahead_.finish(i2s_txBuffer, words_, turn != nullptr) ? nextSends_ : spareSends_) = sends;
        __set_PRIMASK(was);
        const uint32_t end = perf::cycles();
        if (end - due > behindMax) behindMax = end - due;
        stats.add(end - t0, budget);
        load.add(end - t0, end - due, budget);
#if DBOY_FILL_LOAD
        while (perf::cycles() - t0 < budget / 100u * DBOY_FILL_LOAD) __NOP();
#endif
    }
    busy.end(perf::cycles());
}
#endif
