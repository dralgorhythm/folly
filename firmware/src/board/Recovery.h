#ifndef __BOARD_RECOVERY_H
#define __BOARD_RECOVERY_H

#include <stddef.h>
#include <stdint.h>

#ifndef DBOY_RECOVERY_DRILL
#define DBOY_RECOVERY_DRILL 0   // test builds only: a board session causes those faults on a timer
#endif

// Getting the board back from a bus or transfer fault without a power cycle. Main loop only.
namespace board {

// Frees a two-wire bus from a chip interrupted mid-byte that holds SDA low waiting for a clock. `Pins`: scl(bool high),
// sda(bool high) (open drain: high = released), sclHigh(), sdaHigh() (what the line reads), wait() (half a bit). The
// STOP goes out only in a bit where SDA reads high with SCL low, so the chip is not driving it. False: something else
// holds SCL or SDA low.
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
        if (stop) {
            p.sda(false);
            p.wait();
        }
        p.scl(true);
        p.wait();
        if (!p.sclHigh()) {
            p.sda(true);
            return false;
        }
        if (stop) {
            p.sda(true);
            p.wait();
            return p.sdaHigh();
        }
    }
    return false;
}

// When the audio transfer needs a restart. outputRuns: a transfer error of the output raises no callback, and the
// blocks keep coming without it.
class AudioWatch {
   public:
    static constexpr uint32_t kDeadMs = 20;   // one is due every 0.73 ms
    static constexpr uint32_t kRetryMs = 100;   // between restarts of a dead transfer
    // a restart is as audible as a slip: the wait doubles with each, up to kSlipMaxMs
    static constexpr uint32_t kSlipMs = 1000;
    static constexpr uint32_t kSlipMaxMs = 64000;

    bool restartDue(uint32_t ms, uint32_t blocks, uint32_t slips, bool outputRuns) {
        if (!primed_ || blocks != blocks_) {
            primed_ = true;
            blocks_ = blocks;
            movedAt_ = ms;
        }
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

enum class I2cBus : uint8_t { Keys, Leds };   // Keys: also the codec's control
constexpr int kI2cBuses = 2;
constexpr int kPads = 3, kLedChips = 3;   // MCP23017s
constexpr uint32_t kReviveMs = 100;

struct RecoveryStats {
    uint32_t freed[kI2cBuses] = {}, stuck[kI2cBuses] = {};
    uint32_t pads = 0, leds = 0, codec = 0;   // set up again
    uint32_t audio = 0, audioFailed = 0;   // transfer restarts
};
extern RecoveryStats recoveryStats;

// Call before every transfer: true when the bus is idle. A stuck one is freed here, at most every kReviveMs; until then
// this returns false in about 10 us, where the HAL would wait 25 ms.
bool i2cReady(I2cBus bus);

bool audioOutputRuns();
bool restartAudio();   // the codec keeps its registers

void recoveryDrillArm();   // DBOY_RECOVERY_DRILL: the faults begin 20 s from now
// call every pass: a fault every ten seconds, in turn
void recoveryDrill(uint32_t ms);

int recoveryReport(char* t, size_t cap);   // returns the length written

}   // namespace board

#endif
