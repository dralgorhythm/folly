#pragma once
#include <stdint.h>

// Which piece of the main loop makes a key wait: the longest pass while the song played, and the piece that took most
// of it (docs/BOARD_TESTING.md). Session builds only.
namespace board {

// Where the main loop was, as the 1 ms tick found it: 8 to 15 places evenly over a pass of any length.
struct PassPath {
    static constexpr int kMost = 16;
    struct At {
        uint32_t pc = 0, lr = 0;   // lr: the caller, if pc is in a function that calls nothing
    };
    At at[kMost];
    int n = 0;

    void add(uint32_t pc, uint32_t lr) {
        if (skip_) {
            --skip_;
            return;
        }
        at[n++] = {pc, lr};
        skip_ = every_ - 1;
        if (n < kMost) return;
        for (n = 0; n < kMost / 2; ++n) at[n] = at[2 * n];
        every_ *= 2;
    }

   private:
    uint32_t every_ = 1, skip_ = 0;
};

struct PassLog {
    // the pages it began and ended on (app::Place), the last key or knob
    struct Pass {
        uint32_t ms = 0, pieceMs = 0;
        const char* piece = "none";
        int from = 0, to = 0, control = -1;
        PassPath path;
    };
    Pass worst;

    void begins(uint32_t now, bool playing, int page, int control) {   // ends the pass before
        ticks_ = false;
        now_.ms = now - from_;
        now_.to = page;
        now_.control = control;
        if (counts_ && now_.ms > worst.ms) worst = now_;
        now_ = {};
        now_.from = page;
        from_ = last_ = now;
        counts_ = ticks_ = playing;
    }
    void tick(uint32_t pc, uint32_t lr) {   // from the tick's interrupt
        if (ticks_) now_.path.add(pc, lr);
    }
    void did(const char* piece, uint32_t now) {   // it began where the last one ended
        if (now - last_ > now_.pieceMs) {
            now_.pieceMs = now - last_;
            now_.piece = piece;
        }
        last_ = now;
    }
    void leaveOut() { counts_ = false; }   // the session's own work

   private:
    Pass now_;
    uint32_t from_ = 0, last_ = 0;
    bool counts_ = false;
    volatile bool ticks_ = false;   // false: the main loop has the path
};

#if DBOY_BOARD_SESSION
extern PassLog passLog;
#define DBOY_PASS_DID(piece) board::passLog.did(piece, HAL_GetTick())
#else
#define DBOY_PASS_DID(piece) ((void)0)
#endif

}   // namespace board
