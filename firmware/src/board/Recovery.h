#ifndef __BOARD_RECOVERY_H
#define __BOARD_RECOVERY_H

#include <stddef.h>
#include <stdint.h>

// CMake options: the two recoveries are on in every build of the firmware since K9, the drill in test builds only
#ifndef DBOY_I2C_RECOVERY
#define DBOY_I2C_RECOVERY 0   // keys, LEDs and codec control: a stuck bus is freed and its chips set up again (#74)
#endif
#ifndef DBOY_I2S_RECOVERY
#define DBOY_I2S_RECOVERY 0   // audio: a stopped or slipped I2S transfer is restarted (#73)
#endif
#ifndef DBOY_RECOVERY_DRILL
#define DBOY_RECOVERY_DRILL 0   // test builds only: a board session can cause each of those faults on a timer (recoveryDrillArm)
#endif

// Getting the board back from a bus or transfer fault without a power cycle. Everything here runs on the main loop. The two decisions (how
// to free a bus, when to restart the audio) are plain code, tested on the host (tests/board/test_recovery.cpp); Recovery.cpp is the hardware.
namespace board {

// Frees a two-wire bus from a chip that was interrupted mid-byte and holds SDA low waiting for a clock: clock it until it lets go, then STOP.
// `Pins`: scl(bool high), sda(bool high) (open drain: high = released), sclHigh(), sdaHigh() (what the line reads), wait() (half a bit).
// The STOP goes out only in a bit where SDA reads high with SCL low, so the chip is not driving it. Any chip reaches such a bit within nine
// clocks: one that sends sees no acknowledge, one that receives drives only its acknowledge. False: SCL or SDA is held low by something else.
constexpr int kFreeClocks = 10;   // nine, and one to spare
template <class Pins>
bool freeBus(Pins& p) {
    p.sda(true);
    p.scl(true);
    p.wait();
    if (!p.sclHigh()) return false;
    for (int clock = 0; clock < kFreeClocks; ++clock) {
        p.scl(false);
        p.wait();
        const bool stop = p.sdaHigh();
        if (stop) { p.sda(false); p.wait(); }
        p.scl(true);
        p.wait();
        if (!p.sclHigh()) { p.sda(true); return false; }
        if (stop) {
            p.sda(true);
            p.wait();
            return p.sdaHigh();
        }
    }
    return false;
}

// When the audio transfer needs a restart, from what the main loop can see of it: the count of rendered blocks, the count of I2S under- and
// overruns, and whether the output stream still runs (its transfer error raises no callback, and the blocks keep coming without it).
class AudioWatch {
   public:
    static constexpr uint32_t kDeadMs = 20;         // no block for this long (one is due every 0.73 ms)
    static constexpr uint32_t kRetryMs = 100;       // between restarts of a dead transfer
    static constexpr uint32_t kSlipMs = 1000;       // a slip is audible once, a restart too: the wait doubles with each, up to
    static constexpr uint32_t kSlipMaxMs = 64000;   // ... this, so a source of steady errors can't chop the sound up

    bool restartDue(uint32_t ms, uint32_t blocks, uint32_t slips, bool outputRuns) {
        if (!primed_ || blocks != blocks_) { primed_ = true; blocks_ = blocks; movedAt_ = ms; }
        const bool dead = !outputRuns || ms - movedAt_ >= kDeadMs;
        if (!dead && slips == slips_) return false;
        if (restarted_ && ms - restartedAt_ < (dead ? kRetryMs : slipWait_)) return false;
        if (!dead && restarted_ && slipWait_ < kSlipMaxMs) slipWait_ *= 2;
        restarted_ = true;
        restartedAt_ = movedAt_ = ms;
        slips_ = slips;
        return true;
    }

   private:
    bool primed_ = false, restarted_ = false;
    uint32_t blocks_ = 0, movedAt_ = 0, slips_ = 0, restartedAt_ = 0, slipWait_ = kSlipMs;
};

enum class I2cBus : uint8_t { Keys, Leds };   // I2C3 (keypads and the codec's control), I2C4 (LEDs)
constexpr int kI2cBuses = 2;
constexpr int kPads = 3, kLedChips = 3;   // the panel's MCP23017s: keys on I2C3, LEDs on I2C4
constexpr uint32_t kReviveMs = 100;   // between tries at a stuck bus, or at a chip that stopped answering

// For NEMDIAG.TXT
struct RecoveryStats {
    uint32_t freed[kI2cBuses] = {}, stuck[kI2cBuses] = {};   // tries that freed the bus, tries that did not
    uint32_t pads = 0, leds = 0, codec = 0;                  // chips set up again
    uint32_t audio = 0, audioFailed = 0;                     // transfer restarts
};
extern RecoveryStats recoveryStats;

// Before every transfer: true when the bus is idle. A stuck one is freed here, at most every kReviveMs; until that works this returns false
// in ~10 us, where the HAL would wait 25 ms per transfer.
bool i2cReady(I2cBus bus);

bool audioOutputRuns();
bool restartAudio();   // stop, silence, start; the codec keeps its registers

void recoveryDrillArm();           // DBOY_RECOVERY_DRILL: the faults begin 20 s from now, until the next restart
void recoveryDrill(uint32_t ms);   // ... every pass: one fault every ten seconds, in turn: keys bus, LED bus, audio out, audio in

int recoveryReport(char* t, size_t cap);   // the NEMDIAG.TXT lines; returns the length written

}  // namespace board

#endif
