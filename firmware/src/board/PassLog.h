#pragma once
#include <stdint.h>

// Which piece of the main loop makes a key wait. A board session's part line names the longest pass while the song
// played, and the piece that took most of it (`pass_ms_max`, `pass_in`, docs/BOARD_TESTING.md). Session builds only.
namespace board {

struct PassLog {
    // the pages it began and ended on (app::Place), the last key or knob before its end
    struct Pass {
        uint32_t ms = 0, pieceMs = 0;
        const char* piece = "none";
        int from = 0, to = 0, control = -1;
    };
    Pass worst;

    void begins(uint32_t now, bool playing, int page, int control) {   // the one before is over
        now_.ms = now - from_;
        now_.to = page;
        now_.control = control;
        if (counts_ && now_.ms > worst.ms) worst = now_;
        now_ = {};
        now_.from = page;
        from_ = last_ = now;
        counts_ = playing;
    }
    void did(const char* piece, uint32_t now) {   // `piece` ends here: it began where the last one ended
        if (now - last_ > now_.pieceMs) {
            now_.pieceMs = now - last_;
            now_.piece = piece;
        }
        last_ = now;
    }
    void leaveOut() { counts_ = false; }   // the session's own work, nobody's wait

   private:
    Pass now_;
    uint32_t from_ = 0, last_ = 0;
    bool counts_ = false;
};

#if DBOY_BOARD_SESSION
extern PassLog passLog;
#define DBOY_PASS_DID(piece) board::passLog.did(piece, HAL_GetTick())
#else
#define DBOY_PASS_DID(piece) ((void)0)
#endif

}   // namespace board
