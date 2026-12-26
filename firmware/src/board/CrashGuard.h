#ifndef __BOARD_CRASHGUARD_H
#define __BOARD_CRASHGUARD_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// CMake options: the guard is on in every build of the firmware since K9, the drill in test builds only
#ifndef DBOY_CRASH_GUARD
#define DBOY_CRASH_GUARD 0   // a crash or a hang restarts the board into the kept song, and its cause goes on the card (release review A9)
#endif
#ifndef DBOY_CRASH_DRILL
#define DBOY_CRASH_DRILL 0   // test builds only: a board session can crash the board, once in each way (crashDrillArm)
#endif

// A board that crashed comes back by itself. A processor fault or Error_Handler writes down what happened and restarts at once. A main loop that
// makes no progress for kStuckMs is found by the 1 ms tick, which also knows where it was. Interrupts off, or an interrupt that never returns,
// stops the tick, and with it the only thing that feeds the hardware watchdog: that restarts the board within kDogMs, and says only that.
// The record lives in the RTC's backup registers: they outlive a restart and not a power-off, and no cache stands between them and a crash.
// CrashLog is plain code over those registers, tested on the host (tests/board/test_crash_log.cpp); CrashGuard.cpp is the hardware.
namespace board {

constexpr uint32_t kStuckMs = 8000;    // longer than any pass of a healthy loop: the card driver and the start-up count as progress at every step
constexpr uint32_t kDogMs = 2000;
constexpr uint32_t kCalmMs = 60000;    // this long without a crash, and the next one is the first again
constexpr uint32_t kDrillCalmMs = 5000;   // while the drill runs: its crashes come close together, and each must come back into the kept song

enum class Crash : uint8_t { None, Fault, Halt, Stuck, Watchdog, Count };   // Halt: Error_Handler
constexpr const char* kCrashName[(int)Crash::Count] = {"none", "fault", "error handler", "main loop stuck", "watchdog"};

struct CrashRecord {
    Crash kind = Crash::None;
    uint32_t pc = 0, lr = 0, status = 0, address = 0;   // where; the fault status register and the address it was about (a fault only)
    uint32_t upMs = 0;       // since that start
    uint32_t streak = 0;     // crashes in a row, this one included
};
static_assert(sizeof(CrashRecord) == 28, "tools/sample_room.py answers for crashBegin() with this many zeros");

class CrashLog {
public:
    enum Reg : int { Head, Pc, Lr, Status, Address, UpMs, Streak, Armed, kRegs };
    explicit CrashLog(volatile uint32_t* regs) : r_(regs) {}

    // As it happens. The head goes last: a record cut short is no record.
    void write(const CrashRecord& c) {
        r_[Head] = 0;
        r_[Pc] = c.pc;
        r_[Lr] = c.lr;
        r_[Status] = c.status;
        r_[Address] = c.address;
        r_[UpMs] = c.upMs;
        r_[Head] = kMagic | (uint32_t)c.kind;
    }

    // At start-up, once: what ended the last run. powerOn: the supply came up, so nothing here is about a crash. asked: a software restart and no
    // watchdog, which without a record is one that somebody asked for (a board session, a probe).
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

// The kept song comes back after a crash, but not after two in a row: it may be what crashes. The demo set starts, and the song is set aside.
constexpr uint32_t kSongTries = 2;
constexpr bool crashSparesSong(const CrashRecord& c) { return c.streak < kSongTries; }
// This many in a row and restarting does not help: a fault stops the board where it is, as it always did, until the next power-on.
constexpr uint32_t kGiveUp = 5;

// Milliseconds since it was first asked. Its own flag says whether it has begun: `from = now | 1` for that put the start after an even `now`, and the wait
// was over at once (K9: the calm minute began the count again at every other start).
class Since {
public:
    uint32_t operator()(uint32_t now) {
        if (!begun_) { begun_ = true; from_ = now; }
        return now - from_;
    }

private:
    uint32_t from_ = 0;
    bool begun_ = false;
};

// One line of /MY FOLLY/CRASH.TXT; build: kBuildId (board/BuildId.h), board: boardName (board/BoardVersion.h)
inline size_t crashLine(const CrashRecord& c, const char* build, const char* board, char* t, size_t cap) {
    const int n = snprintf(t, cap, "%s pc=%08lx lr=%08lx status=%08lx address=%08lx up_ms=%lu in_a_row=%lu build=%s board=%s\r\n", kCrashName[(int)c.kind],
                           (unsigned long)c.pc, (unsigned long)c.lr, (unsigned long)c.status, (unsigned long)c.address, (unsigned long)c.upMs,
                           (unsigned long)c.streak, build, board);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

uint32_t resetFlags();        // why the chip restarted (RCC_RSR), read once and cleared, so the next start sees only its own cause
CrashRecord crashBegin();     // early in main: the last run's end, and the watchdog on from here
void crashService();          // once a pass of the main loop

// DBOY_CRASH_DRILL: from now on the board crashes 12 s after each start this is called in, each time in another way, until it has done them all. fresh: from
// the first way again. The way it has come to outlives the restarts, not a power-off. In any other build these do nothing.
void crashDrillArm(bool fresh);
bool crashDrilling();         // a drill has begun, and its last restart was its own

}  // namespace board

#endif  // __BOARD_CRASHGUARD_H
