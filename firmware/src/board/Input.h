#ifndef __BOARD_INPUT_H
#define __BOARD_INPUT_H

#include <stdint.h>

#include <atomic>

#include "core/capacity/Hand.h"
#include "board/Knob.h"
#include "board/Recovery.h"
#include "core/Capacity.h"
#include "core/InputEvent.h"

namespace app { class Ui; }

// The panel's controls: 42 keys on three MCP23017 port expanders (I2C3; each pulls an interrupt line when a key changes) and eight
// quadrature encoders, sampled by a timer (TIM7) and decoded in its interrupt (board/Knob.h). Key bits and expander set-up are the stock
// firmware's (Controller.cpp keyboard_*). Everything below the interrupts runs in the main loop.
namespace board {

// Lock-free ring for exactly one producer and one consumer (an interrupt and the main loop, or two threads in the host test).
// Indices run free and wrap at 2^32; the slot is index % N. Header-only so tests/board/test_input_queue.cpp exercises the same code.
template <class T, unsigned N>
class SpscRing {
    static_assert(N >= 2 && (N & (N - 1)) == 0, "SpscRing size must be a power of two");

   public:
    bool push(const T& v) {   // producer only; false when full (the caller counts the drop)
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

// The time of the first expander interrupt since its pad was last read. The keypad interrupt marks it, the read takes it; both are
// single atomic operations (LDREX/STREX on the M7), so an edge during the read stamps the NEXT read and is never lost. 0 = none.
class PadStamp {
   public:
    bool mark(uint32_t now) {   // interrupt: keeps the earliest edge; true when this edge is the one held
        uint32_t none = 0;
        return at_.compare_exchange_strong(none, now | 1u, std::memory_order_relaxed);
    }
    uint32_t take(uint32_t now) {   // main loop, just before the read: the edge's time, or now for a read no interrupt asked for
        const uint32_t t = at_.exchange(0, std::memory_order_relaxed);
        return t ? t : now;
    }

   private:
    std::atomic<uint32_t> at_{0};
};

// Whether an expander still has something to tell, from the level of its interrupt line (#74): it holds the line low from a change until it is read, so
// a pass that sees it low owes a read, whatever became of the edge. A read that found nothing new and left the line low means a line stuck low, not a key:
// that one waits for the sweep, or it would be read every pass.
class PadLine {
   public:
    bool owes(bool low) {
        if (!low) stuck_ = false;
        return low && !stuck_;
    }
    void read(bool changed, bool lowAfter) { stuck_ = lowAfter && !changed; }

   private:
    bool stuck_ = false;
};

// Converts a DWT cycle stamp to the audio block it lands in and the sample inside it (core/InputEvent.h), when the queue drains.
// Wired by main.cpp once the audio side stamps each block's start cycle (S12, #133); until then there is none and block and frame stay 0.
using BlockClock = uint32_t (*)(uint32_t cycles, uint16_t* frame);

class Input {
   public:
    void init();
    // Reads what changed and hands it to the UI (key presses and releases, layer keys, encoder detents). Main loop. = collect() + drain(ui).
    void poll(app::Ui& ui);
    // The two halves of poll, for a frame loop that reads at one rate and delivers at another (S06):
    // collect() reads the expanders and encoders into the queue as InputEvents (KeyDown/KeyUp id = app::Key, LaneDown/LaneUp id = layer
    // key, Turn id = knob), each with the DWT cycle of the keypad interrupt that announced it;
    void collect();
    // drain() stamps block and frame from that cycle (BlockClock) and hands every queued event to the UI in order. Both run on the
    // main loop today; the queue lets collect move off it.
    void drain(app::Ui& ui);
    void setBlockClock(BlockClock clock) { clock_ = clock; }

    // For the board diagnostics (K1 row): events queued, events dropped because the queue was full, and the longest wait in cycles
    // from a keypad interrupt to the read that queued its keys. That wait includes main-loop latency (a whole frame on the default
    // build), not only the 1 ms settle, and covers keypads only: Turn events are stamped at the poll, not at the encoder edge.
    struct Stats { uint32_t keys = 0, turns = 0, dropped = 0, maxWaitCycles = 0, maxPlayCycles = 0;   // maxPlayCycles: from a PLAY press to the transport starting
#if DBOY_BOARD_SESSION   // what a person's run has pressed and turned, a bit each: a key by app::Key, a lane key, a knob each way
        uint32_t keysSeen = 0, lanesSeen = 0, upSeen = 0, downSeen = 0;
#endif
    };
    const Stats& stats() const { return stats_; }
    const Knob::Stats& knobStats(int enc) const { return knobs_[enc].stats(); }   // by encoder number, since power-on

    // Screen saver (board/Lcd.h sleep): the time of the last real key or knob action, and a "dark" mode in which the first action only asks to wake the
    // screen and is not delivered to the UI (a key pressed to wake the board must not also do what it is labelled with).
    uint32_t activityMs() const { return activityMs_; }
    void setScreenDark(bool dark) { dark_ = dark; wakeAsked_ = false; }
    bool wakeAsked() const { return wakeAsked_; }

    // STOP (the left pad's first key) is down now: a by-hand board run ends when it is held (board/SessionRunner.cpp)
    bool shiftHeld() const { return (state_[Right] & 0x8000u) == 0; }   // SHIFT, the right pad's last key: held at power-on, the demo and not the last song (main.cpp)
    bool stopHeld() const { return (state_[Left] & 1u) == 0; }

    void onKeypadInterrupt(int pad);   // from HAL_GPIO_EXTI_Callback
    void sampleKnobs();                // from TIM7_IRQHandler, Knob::kHz times a millisecond

    // Tuning that needs the board in hand (docs/BRINGUP.md): which encoder is which knob, direction.
    static constexpr int kKnobs = 8;
    static const uint8_t kKnobOfEncoder[kKnobs];   // encoder number -> knob (0..3 T1..T4, 4..7 B1..B4)
    static const int8_t kDirection[kKnobs];   // +1 or -1

   private:
    bool setupPad(int pad);
    bool readPad(int pad, uint16_t& state, uint16_t* first = nullptr);   // `first`: with the keys that spoke as they stood when they did
    void take(int pad, uint16_t s, uint32_t at, uint32_t ms);
    static constexpr uint32_t kBounceMs = 15;   // a key's contacts have settled by then, and no finger taps faster
    uint32_t changedMs_[kPads] = {};    // when a read last found a key moved
    void queue(core::InputKind kind, uint8_t id, int8_t delta, uint32_t cycles);
    struct Stamped { core::InputEvent ev; uint32_t cycles; };
    SpscRing<Stamped, (unsigned)cap::kInputEvents> events_;
    PadStamp stamp_[3];
    BlockClock clock_ = nullptr;
    Stats stats_;
    enum Pad { Layer = 0, Left = 1, Right = 2 };
    volatile uint8_t pending_[3] = {1, 1, 1};
    uint16_t state_[3] = {0xFFFF, 0xFFFF, 0xFFFF};   // active low: 1 = up
    uint32_t pendingSince_[3] = {};
    bool armed_[3] = {};            // an interrupt was seen; pendingSince_ is when
    int failures_ = 0;              // consecutive failed reads: the bus is reset after a few (the stock keyboard_resetI2C)
    uint32_t lastPoll_ = 0;
#if DBOY_KEY_LEVEL
    PadLine line_[kPads];
#endif
    uint32_t activityMs_ = 0;
    bool dark_ = false, wakeAsked_ = false;
    bool ok_[3] = {};
    bool revivePad(int pad, uint32_t ms);
    uint32_t lostAt_[kPads] = {};       // when a pad that is not ok_ last failed
    // encoders: decoded in the interrupt (a slow main loop must not lose steps); the main loop collects whole detents
    volatile int16_t detents_[kKnobs] = {};
    Knob knobs_[kKnobs];
};

extern Input input;

}  // namespace board

#endif
