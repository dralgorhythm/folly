#ifndef __BOARD_CRASHGUARD_H
#define __BOARD_CRASHGUARD_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifndef DBOY_CRASH_DRILL
#define DBOY_CRASH_DRILL 0   // test builds only: a board session can crash the board, once in each way
#endif

// A board that crashed comes back by itself. A processor fault or Error_Handler is written down and restarts at once. A
// main loop with no progress for kStuckMs is found by the 1 ms tick, which knows where it was. Interrupts off, or one
// that never returns, stops the tick, the only thing that feeds the hardware watchdog: that restarts the board within
// kDogMs, and records nothing more. The record lives in the RTC's backup registers: they outlive a restart but not a
// power-off, and no cache stands between them and a crash. CrashLog is plain code over them, for the host too.
namespace board {

// longer than any pass of a healthy loop: the card driver and the start-up count as progress at every step
constexpr uint32_t kStuckMs = 8000;
constexpr uint32_t kDogMs = 2000;
constexpr uint32_t kCalmMs = 60000;   // this long without a crash, and the next one is the first again
constexpr uint32_t kDrillCalmMs = 5000;   // the drill's crashes come close together

enum class Crash : uint8_t { None, Fault, Halt, Stuck, Watchdog, Count };   // Halt: Error_Handler
constexpr const char* kCrashName[(int)Crash::Count] = {"none", "fault", "error handler", "main loop stuck", "watchdog"};

struct CrashRecord {
    Crash kind = Crash::None;
    // status: the fault status register, address: what it was about (a fault only)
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

    // Once, at start-up: what ended the last run. powerOn: the supply came up, so no crash. asked: a software restart
    // and no watchdog; without a record, somebody asked for it.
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

// Not after two crashes in a row: the kept song may be what crashes. Then the demo set starts, and the song is set
// aside.
constexpr uint32_t kSongTries = 2;
constexpr bool crashSparesSong(const CrashRecord& c) { return c.streak < kSongTries; }
// Then restarting does not help: a fault stops the board until the next power-on.
constexpr uint32_t kGiveUp = 5;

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

uint32_t resetFlags();   // RCC_RSR, read once and cleared, so the next start sees only its own cause
CrashRecord crashBegin();   // call early in main; the watchdog is on from here
void crashService();   // call once a pass of the main loop

// DBOY_CRASH_DRILL: the board crashes 12 s after each start this is called in, each time in another way. fresh: from
// the first way again. Its place outlives the restarts, not a power-off. In any other build these do nothing.
void crashDrillArm(bool fresh);
bool crashDrilling();   // its last restart was the drill's

}   // namespace board

#endif   // __BOARD_CRASHGUARD_H
