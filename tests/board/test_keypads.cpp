// board/Input.cpp on a model of its MCP23017s: a tap is one press and one release, whatever the main-loop pass and the
// bounce. The first change on a port since it was last read is held in INTF and INTCAP, and the line stays low until
// INTCAP or GPIO is read.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <random>
#include <vector>

#include "app/Ui.h"
#include "board/Input.h"
#include "board/Recovery.h"
#include "i2c.h"
#include "main.h"
#include "perf/CycleCounter.h"

namespace {
double now = 0;   // ms
struct Change {
    double at;
    int pad, bit;
    bool down;
};
std::vector<Change> changes;
size_t next = 0;
bool deaf = false;   // no fall of a line is heard as an interrupt

struct Expander {
    uint8_t pins[2] = {0xFF, 0xFF}, intf[2] = {}, intcap[2] = {0xFF, 0xFF};
    void set(int pad, int bit, bool down) {
        const int p = bit / 8;
        const uint8_t m = (uint8_t)(1u << (bit % 8)), was = pins[p];
        pins[p] = (uint8_t)(down ? was & ~m : was | m);
        if (pins[p] == was || intf[p]) return;
        const bool low = intf[0] | intf[1];
        intf[p] = m;
        intcap[p] = pins[p];
        line(pad);
        if (!low && !deaf)
            board::input.onKeypadInterrupt(pad);   // INTA and INTB are one line: only its fall is an interrupt
    }
    void line(int pad) const {   // the pin the board looks at: low from a change until it is read
        GPIO_TypeDef* const at = pad ? GPIOA : GPIOD;
        const uint32_t pin = pad == 0 ? MX_X_INT_Pin : pad == 1 ? MX_A_INT_Pin : MX_B_INT_Pin;
        at->IDR = intf[0] | intf[1] ? at->IDR & ~pin : at->IDR | pin;
    }
    uint8_t read(int reg) {
        const int p = reg & 1;
        switch (reg & ~1) {
            case 0x0E: return intf[p];
            case 0x10: intf[p] = 0; return intcap[p];
            case 0x12: intf[p] = 0; return pins[p];
        }
        return 0;
    }
} pads[3];

void until(double t) {
    for (; next < changes.size() && changes[next].at <= t; ++next) {
        now = changes[next].at;
        pads[changes[next].pad].set(changes[next].pad, changes[next].bit, changes[next].down);
    }
    now = t;
}
int fails = 0;
}   // namespace

// the bus never sticks here: ctest `recovery` holds freeing one
namespace board {
RecoveryStats recoveryStats;
bool i2cReady(I2cBus) { return true; }
}   // namespace board

uint32_t HAL_GetTick() { return (uint32_t)now; }
uint32_t perf::cycles() { return (uint32_t)(uint64_t)(now * 520000.0); }
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef*, uint16_t addr, uint16_t reg, int, uint8_t* to, uint16_t n,
                                   uint32_t) {
    const int pad = addr == 0x25 << 1 ? 0 : addr == 0x20 << 1 ? 1 : 2;
    until(now + 0.1);   // the address and the register
    for (int i = 0; i < n; ++i) {
        to[i] = pads[pad].read(reg + i);
        pads[pad].line(pad);
        until(now + 0.0225);
    }   // a byte at 400 kHz
    return HAL_OK;
}

namespace {
struct Lost {
    int unheard = 0, doubled = 0;
};
// all in ms, a tap every two seconds; `bounce`: how long the contacts chatter at each end
Lost play(double pass, double held, double bounce, int taps, uint32_t seed) {
    std::mt19937 rng(seed);
    const auto dice = [&](double most) { return most * (double)(rng() >> 8) / (double)(1u << 24); };
    for (int i = 0; i < 3; ++i) {
        pads[i] = Expander{};
        pads[i].line(i);
    }
    changes.clear();
    next = 0;
    const double from = now + 1000;
    struct Tap {
        int pad, bit;
    };
    std::vector<Tap> want;
    for (int i = 0; i < taps; ++i) {
        const int pad = (int)(rng() % 3), bit = (int)(rng() % (pad ? 16 : 10));
        const double at = from + 2000.0 * i + dice(1000);
        want.push_back({pad, bit});
        const auto edge = [&](double t, bool down) {
            changes.push_back({t, pad, bit, down});
            for (double b = dice(2); b < bounce; b += dice(2) + 0.05) {
                changes.push_back({t + b, pad, bit, !down});
                b += dice(1) + 0.02;
                changes.push_back({t + b, pad, bit, down});
            }
        };
        edge(at, true);
        edge(at + held, false);
    }
    std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.at < b.at; });
    app::Ui ui;
    board::input.init();
    Lost lost;
    size_t seen = 0;
    double end = from;
    for (int i = 0; i < taps; ++i) {
        for (end += 2000; now < end;) {
            board::input.poll(ui);
            until(now + pass);
        }
        const size_t n = ui.heard.size() - seen;
        const bool pair = n >= 2 && ui.heard[seen].down && !ui.heard[seen + 1].down &&
            ui.heard[seen].key == ui.heard[seen + 1].key && ui.heard[seen].lane == ui.heard[seen + 1].lane &&
            ui.heard[seen].lane == !want[(size_t)i].pad;
        lost.unheard += !pair;
        lost.doubled += n > 2;
        seen = ui.heard.size();
    }
    return lost;
}

// A hand that plays faster than it lets go, over all three pads: how many of 1,000 presses sound
int roll(double pass, double bounce = 0) {
    std::mt19937 rng(7);
    const auto dice = [&](double from, double to) { return from + (to - from) * (double)(rng() >> 8) / (1u << 24); };
    for (int i = 0; i < 3; ++i) {
        pads[i] = Expander{};
        pads[i].line(i);
    }
    changes.clear();
    next = 0;
    double free[3][16] = {}, at = now + 1000;
    for (int n = 0; n < 1000;) {
        const int pad = (int)(rng() % 3), bit = (int)(rng() % (pad ? 16 : 10));
        if (free[pad][bit] > at) continue;   // (the finger is still on it)
        const double off = at + dice(60, 140);
        for (const auto [t, down] : {std::pair{at, true}, std::pair{off, false}}) {
            changes.push_back({t, pad, bit, down});
            if (bounce <= 0) continue;
            const double b = dice(0.2, bounce);
            changes.push_back({t + b / 2, pad, bit, !down});
            changes.push_back({t + b, pad, bit, down});
        }
        free[pad][bit] = off + 60;
        at += dice(40, 110);
        ++n;
    }
    std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.at < b.at; });
    app::Ui ui;
    board::input.init();
    for (const double end = at + 1000; now < end;) {
        board::input.poll(ui);
        until(now + pass);
    }
    return (int)std::count_if(ui.heard.begin(), ui.heard.end(), [](const auto& k) { return k.down; });
}
}   // namespace

int main() {
    for (const double pass : {1.0, 8.0, 23.0, 69.0, 176.0, 449.0})
        for (const double held : {30.0, 50.0, 80.0, 120.0})
            for (const double bounce : {0.0, 6.0}) {
                // a loop faster than the contacts settle reads each of their edges
                if (pass < 6 && bounce > 0) continue;
                const Lost l = play(pass, held, bounce, 200, (uint32_t)(pass * 1000 + held + bounce));
                if (!l.unheard && !l.doubled) continue;
                ++fails;
                printf(
                    "FAIL: taps of %.0f ms (bounce %.0f) in passes of %.0f ms: of 200, %d are not a press and a release, %d are more than one tap\n",
                    held, bounce, pass, l.unheard, l.doubled);
            }
    // Slow passes, as when a song loads: a pad is read at once, not a pass after its key spoke. At 80 ms a finger may
    // be down and up between two reads.
    struct Pace {
        double pass;
        int least;
    };
    for (const Pace p : {Pace{1, 1000}, Pace{12, 1000}, Pace{42, 1000}, Pace{80, 970}}) {
        const int heard = roll(p.pass);
        if (heard >= p.least) continue;
        ++fails;
        printf("FAIL: a fast roll in passes of %.0f ms: %d of 1,000 presses heard, %d wanted\n", p.pass, heard,
               p.least);
    }
    // ... and reading at once must not catch the contacts still bouncing in quick passes.
    for (const double pass : {2.0, 3.0, 5.0, 8.0}) {
        const int heard = roll(pass, 5);
        if (heard >= 1000 && heard <= 1005) continue;   // (at 2 ms now and then one bounces through)
        ++fails;
        printf("FAIL: a fast roll that bounces for 5 ms, in passes of %.0f ms: 1,000 presses heard as %d\n", pass,
               heard);
    }
    // An edge that got lost: the line itself says that a pad must be read, long before the sweep.
    deaf = true;
    for (const double pass : {1.0, 8.0}) {
        const Lost l = play(pass, 30, 0, 200, (uint32_t)pass);
        if (!l.unheard && !l.doubled) continue;
        ++fails;
        printf("FAIL: with no interrupt, passes of %.0f ms: of 200 taps %d unheard, %d doubled\n", pass, l.unheard,
               l.doubled);
    }
    printf("%s\n", fails ? "FAILED" : "every tap is one press and one release");
    return fails ? 1 : 0;
}
