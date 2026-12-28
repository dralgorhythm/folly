#ifndef __BOARD_CRASHGUARD_H
#define __BOARD_CRASHGUARD_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifndef DBOY_CRASH_DRILL
#define DBOY_CRASH_DRILL 0   // test builds only: a board session crashes the board, once in each way
#endif

// A board that crashed comes back by itself. A processor fault or Error_Handler is recorded and restarts at once. A
// main loop with no progress for kStuckMs is found by the 1 ms tick. If interrupts are off, or one never returns, the
// hardware watchdog restarts the board within kDogMs and records nothing. The record is in the RTC's backup registers:
// kept over a restart but not a power-off, and never in a cache.
namespace board {

// the card driver and the start-up count as progress at every step
constexpr uint32_t kStuckMs = 8000;
constexpr uint32_t kDogMs = 2000;
constexpr uint32_t kCalmMs = 60000;   // this long without a crash, and the next one is the first again
constexpr uint32_t kDrillCalmMs = 5000;

enum class Crash : uint8_t { None, Fault, Halt, Stuck, Watchdog, Count };   // Halt: Error_Handler
constexpr const char* kCrashName[(int)Crash::Count] = {"none", "fault", "error handler", "main loop stuck", "watchdog"};

struct CrashRecord {
    Crash kind = Crash::None;
    // status: the fault status register, address: the faulting address (a fault only)
    uint32_t pc = 0, lr = 0, status = 0, address = 0;
    uint32_t upMs = 0;   // since that start
    uint32_t streak = 0;   // in a row, this one included
};
static_assert(sizeof(CrashRecord) == 28, "tools/sample_room.py answers for crashBegin() with this many zeros");

class CrashLog {
   public:
    enum Reg : int { Head, Pc, Lr, Status, Address, UpMs, Streak, Armed, kRegs };
    explicit CrashLog(volatile uint32_t* regs) : r_(regs) {}

    // The head goes last: a record cut short is no record.
    void write(const CrashRecord& c) {
        r_[Head] = 0;
        r_[Pc] = c.pc;
        r_[Lr] = c.lr;
        r_[Status] = c.status;
        r_[Address] = c.address;
        r_[UpMs] = c.upMs;
        r_[Head] = kMagic | (uint32_t)c.kind;
    }

    // Was the restart asked for? why: RCC_RSR; the others: its bits. Stock's bootloader V2.00 clears it first: 0 tells
    // nothing, a power-on included, and only a record may then say crash.
    static constexpr bool asked(uint32_t why, uint32_t software, uint32_t watchdog) {
        return why == 0 || ((why & software) && !(why & watchdog));
    }

    // Once, at start-up. powerOn: no crash. asked: a software restart, not the watchdog's; without a record, somebody
    // asked for it.
    CrashRecord take(bool powerOn, bool asked) {
        CrashRecord c;
        const uint32_t head = r_[Head], kind = head & 0xFFu;
        if (!powerOn && r_[Armed] == kArmed) {
            if ((head & ~0xFFu) == kMagic && kind > (uint32_t)Crash::None && kind < (uint32_t)Crash::Count) {
                c.kind = (Crash)kind;
                c.pc = r_[Pc];
                c.lr = r_[Lr];
                c.status = r_[Status];
                c.address = r_[Address];
                c.upMs = r_[UpMs];
            } else if (!asked) {
                c.kind = Crash::Watchdog;
            }
        }
        c.streak = c.kind == Crash::None ? 0u : r_[Streak] + 1u;
        r_[Streak] = c.streak;
        r_[Head] = 0;
        r_[Armed] = kArmed;
        return c;
    }

    uint32_t streak() const { return r_[Armed] == kArmed ? r_[Streak] : 0u; }
    void calm() { r_[Streak] = 0; }

   private:
    static constexpr uint32_t kMagic = 0xC7A54E00u, kArmed = 0xA12ED0A7u;
    volatile uint32_t* r_;
};

// After two crashes in a row the kept song may be the cause: it is set aside, and the demo set starts.
constexpr uint32_t kSongTries = 2;
constexpr bool crashSparesSong(const CrashRecord& c) { return c.streak < kSongTries; }
constexpr uint32_t kGiveUp = 5;   // crashes in a row: then a fault stops the board until the next power-on

// Milliseconds since it was first asked. The flag is on purpose: marking the start in from_ (`now | 1`) puts it after
// an even `now`, and the wait is over at once.
class Since {
   public:
    uint32_t operator()(uint32_t now) {
        if (!begun_) {
            begun_ = true;
            from_ = now;
        }
        return now - from_;
    }

   private:
    uint32_t from_ = 0;
    bool begun_ = false;
};

// One line of CRASH.TXT.
inline size_t crashLine(const CrashRecord& c, const char* build, char* t, size_t cap) {
    const int n =
        snprintf(t, cap, "%s pc=%08lx lr=%08lx status=%08lx address=%08lx up_ms=%lu in_a_row=%lu build=%s\r\n",
                 kCrashName[(int)c.kind], (unsigned long)c.pc, (unsigned long)c.lr, (unsigned long)c.status,
                 (unsigned long)c.address, (unsigned long)c.upMs, (unsigned long)c.streak, build);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

uint32_t resetFlags();   // RCC_RSR, read once and cleared
CrashRecord crashBegin();   // call early in main; the watchdog is on from here
void crashService();   // call once a main-loop pass

// DBOY_CRASH_DRILL (elsewhere they do nothing): the board crashes 12 s after each start this is called in, each time in
// another way. fresh: from the first way again.
void crashDrillArm(bool fresh);
bool crashDrilling();

}   // namespace board

#endif   // __BOARD_CRASHGUARD_H
