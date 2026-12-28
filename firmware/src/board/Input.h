#ifndef __BOARD_INPUT_H
#define __BOARD_INPUT_H

#include <stdint.h>

#include <atomic>

#include "core/capacity/Hand.h"
#include "board/Knob.h"
#include "board/Recovery.h"
#include "core/Capacity.h"
#include "core/InputEvent.h"

namespace app {
class Ui;
}

// The panel's controls: 42 keys on three MCP23017 port expanders (I2C3; each pulls an interrupt line when a key
// changes) and eight encoders, sampled and decoded in TIM7's interrupt (board/Knob.h). Everything below the interrupts
// runs in the main loop.
namespace board {

// Lock-free, for exactly one producer and one consumer (an interrupt and the main loop). Indices run free and wrap at
// 2^32. Header-only, so the host test runs the same code.
template <class T, unsigned N>
class SpscRing {
    static_assert(N >= 2 && (N & (N - 1)) == 0, "SpscRing size must be a power of two");

   public:
    bool push(const T& v) {   // producer only; false when full: the caller counts the drop
        const uint32_t h = head_.load(std::memory_order_relaxed);
        if (h - tail_.load(std::memory_order_acquire) == N) return false;
        buf_[h & (N - 1)] = v;
        head_.store(h + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& v) {   // consumer only; false when empty
        const uint32_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        v = buf_[t & (N - 1)];
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }

   private:
    T buf_[N];
    std::atomic<uint32_t> head_{0}, tail_{0};
};

// The time of the first expander interrupt since its pad was last read; 0: none. The interrupt marks it, the main loop
// takes it, each a single atomic operation (LDREX/STREX), so an edge during the read stamps the NEXT read and is never
// lost.
class PadStamp {
   public:
    bool mark(uint32_t now) {   // interrupt: keeps the earliest edge; true when it is this one
        uint32_t none = 0;
        return at_.compare_exchange_strong(none, now | 1u, std::memory_order_relaxed);
    }
    uint32_t peek() const { return at_.load(std::memory_order_relaxed); }   // main loop: 0, or the edge that waits
    uint32_t take(uint32_t now) {   // main loop, just before the read; now, when no interrupt asked for it
        const uint32_t t = at_.exchange(0, std::memory_order_relaxed);
        return t ? t : now;
    }

   private:
    std::atomic<uint32_t> at_{0};
};

// An expander holds its interrupt line low from a change until it is read, so a pass that sees it low owes a read,
// whatever became of the edge. Two reads in a row that found nothing new and left the line low mean a stuck line (one
// may be a key that moved during the read): that one waits for the sweep, or it would be read every pass.
class PadLine {
   public:
    bool owes(bool low) {
        if (!low) idle_ = 0;
        return low && idle_ < 2;
    }
    void read(bool changed, bool lowAfter) { idle_ = !lowAfter || changed ? 0 : idle_ < 2 ? idle_ + 1 : 2; }

   private:
    uint8_t idle_ = 0;   // reads in a row that found nothing and left the line low
};

// The audio block a DWT cycle stamp lands in, and the sample inside it. Without one, block and frame stay 0.
using BlockClock = uint32_t (*)(uint32_t cycles, uint16_t* frame);

class Input {
   public:
    void init();
    // Main loop: collect() + drain(ui).
    void poll(app::Ui& ui);
    // Reads the expanders and encoders into the queue (KeyDown/KeyUp id = app::Key, LaneDown/LaneUp id = layer key,
    // Turn id = knob), each with the DWT cycle of the keypad interrupt that announced it.
    void collect();
    // Stamps block and frame from that cycle and hands every queued event to the UI in order.
    void drain(app::Ui& ui);
    void setBlockClock(BlockClock clock) { clock_ = clock; }

    // maxWaitCycles: from a keypad interrupt to the read that queued its keys, main-loop latency included; keypads
    // only, as a Turn is stamped at the poll. maxPlayCycles: from a PLAY press to the transport starting
    struct Stats {
        uint32_t keys = 0, turns = 0, dropped = 0, maxWaitCycles = 0, maxPlayCycles = 0;
#if DBOY_BOARD_SESSION   // a bit each: a key by app::Key, a lane key, a knob each way
        uint32_t keysSeen = 0, lanesSeen = 0, upSeen = 0, downSeen = 0;
#endif
    };
    const Stats& stats() const { return stats_; }
    const Knob::Stats& knobStats(int enc) const { return knobs_[enc].stats(); }   // by encoder number, since power-on

    // The time of the last key or knob action. While dark, the first action only asks to wake the screen: it must not
    // also do what the key is labelled with.
    uint32_t activityMs() const { return activityMs_; }
    void setScreenDark(bool dark) {
        dark_ = dark;
        wakeAsked_ = false;
    }
    bool wakeAsked() const { return wakeAsked_; }

    // Held, it ends a by-hand board run (SessionRunner.cpp).
    // held at power-on, the demo starts and not the last song (main.cpp)
    bool shiftHeld() const { return (state_[Right] & 0x8000u) == 0; }
    bool stopHeld() const { return (state_[Left] & 1u) == 0; }

    void onKeypadInterrupt(int pad);   // from HAL_GPIO_EXTI_Callback
    void sampleKnobs();   // from TIM7_IRQHandler, Knob::kHz times a millisecond

    // To be checked with the board in hand (docs/BRINGUP.md).
    static constexpr int kKnobs = cap::kPageKnobs;
    static const uint8_t kKnobOfEncoder[kKnobs];   // encoder number -> knob (0..3 T1..T4, 4..7 B1..B4)
    static const int8_t kDirection[kKnobs];   // +1 or -1

   private:
    bool setupPad(int pad);
    // `first`: with the keys that spoke as they stood when they did
    bool readPad(int pad, uint16_t& state, uint16_t* first = nullptr);
    void take(int pad, uint16_t s, uint32_t at, uint32_t ms);
    static constexpr uint32_t kBounceMs = 15;   // the contacts have settled by then, and no finger taps faster
    uint32_t changedMs_[kPads] = {};   // when a read last found a key moved
    void queue(core::InputKind kind, uint8_t id, int8_t delta, uint32_t cycles);
    struct Stamped {
        core::InputEvent ev;
        uint32_t cycles;
    };
    SpscRing<Stamped, (unsigned)cap::kInputEvents> events_;
    PadStamp stamp_[3];
    BlockClock clock_ = nullptr;
    Stats stats_;
    enum Pad { Layer = 0, Left = 1, Right = 2 };
    volatile uint8_t pending_[3] = {1, 1, 1};
    uint16_t state_[3] = {0xFFFF, 0xFFFF, 0xFFFF};   // active low: 1 = up
    uint32_t pendingSince_[3] = {};
    bool armed_[3] = {};   // pendingSince_ is when its interrupt was seen
    uint32_t lastPoll_ = 0;
    PadLine line_[kPads];
    uint32_t activityMs_ = 0;
    bool dark_ = false, wakeAsked_ = false;
    bool ok_[3] = {};
    bool revivePad(int pad, uint32_t ms);
    uint32_t lostAt_[kPads] = {};   // when a pad that is not ok_ last failed
    // Decoded in the interrupt, as a slow main loop must not lose steps; the main loop collects whole detents.
    volatile int16_t detents_[kKnobs] = {};
    Knob knobs_[kKnobs];
};

extern Input input;

}   // namespace board

#endif
