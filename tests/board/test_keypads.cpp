// The keys as the board reads them: board/Input.cpp itself, on a model of its three port expanders (MCP23017 data sheet: the first change on a port since it
// was last read is held in INTF and INTCAP, the line goes low until INTCAP or GPIO is read), with main-loop passes of any length. A tap is a press and a
// release however long the pass it falls in (#1626), and a key whose contacts bounce is one press and one release.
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
struct Change { double at; int pad, bit; bool down; };
std::vector<Change> changes;   // by time
size_t next = 0;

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
        if (!low) board::input.onKeypadInterrupt(pad);   // (INTA and INTB are one line: only its fall is an interrupt)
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
    for (; next < changes.size() && changes[next].at <= t; ++next) { now = changes[next].at; pads[changes[next].pad].set(changes[next].pad, changes[next].bit, changes[next].down); }
    now = t;
}
int fails = 0;
}  // namespace

// The bus itself never sticks on this model: freeing one is board/Recovery.cpp's, and ctest `recovery` holds that
namespace board {
RecoveryStats recoveryStats;
bool i2cReady(I2cBus) { return true; }
}  // namespace board

uint32_t HAL_GetTick() { return (uint32_t)now; }
uint32_t perf::cycles() { return (uint32_t)(uint64_t)(now * 520000.0); }
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef*, uint16_t addr, uint16_t reg, int, uint8_t* to, uint16_t n, uint32_t) {
    const int pad = addr == 0x25 << 1 ? 0 : addr == 0x20 << 1 ? 1 : 2;
    until(now + 0.1);   // the address and the register
    for (int i = 0; i < n; ++i) { to[i] = pads[pad].read(reg + i); until(now + 0.0225); }   // a byte at 400 kHz
    return HAL_OK;
}

namespace {
struct Lost { int unheard = 0, doubled = 0; };
// `taps` taps of `held` ms, one every two seconds, in passes of `pass` ms; `bounce`: the contacts chatter for that long at each end
Lost play(double pass, double held, double bounce, int taps, uint32_t seed) {
    std::mt19937 rng(seed);
    const auto dice = [&](double most) { return most * (double)(rng() >> 8) / (double)(1u << 24); };
    for (Expander& e : pads) e = Expander{};
    changes.clear();
    next = 0;
    const double from = now + 1000;
    struct Tap { int pad, bit; };
    std::vector<Tap> want;
    for (int i = 0; i < taps; ++i) {
        const int pad = (int)(rng() % 3), bit = (int)(rng() % (pad ? 16 : 10));
        const double at = from + 2000.0 * i + dice(1000);
        want.push_back({pad, bit});
        const auto edge = [&](double t, bool down) {
            changes.push_back({t, pad, bit, down});
            for (double b = dice(2); b < bounce; b += dice(2) + 0.05) { changes.push_back({t + b, pad, bit, !down}); b += dice(1) + 0.02; changes.push_back({t + b, pad, bit, down}); }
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
        for (end += 2000; now < end;) { board::input.poll(ui); until(now + pass); }
        const size_t n = ui.heard.size() - seen;
        const bool pair = n >= 2 && ui.heard[seen].down && !ui.heard[seen + 1].down && ui.heard[seen].key == ui.heard[seen + 1].key && ui.heard[seen].lane == ui.heard[seen + 1].lane
                          && ui.heard[seen].lane == !want[(size_t)i].pad;
        lost.unheard += !pair;
        lost.doubled += n > 2;
        seen = ui.heard.size();
    }
    return lost;
}
}  // namespace

int main() {
    for (const double pass : {1.0, 8.0, 23.0, 69.0, 176.0, 449.0})
        for (const double held : {30.0, 50.0, 80.0, 120.0})
            for (const double bounce : {0.0, 6.0}) {
                if (pass < 6 && bounce > 0) continue;   // (a loop faster than the contacts settle reads each of their edges)
                const Lost l = play(pass, held, bounce, 200, (uint32_t)(pass * 1000 + held + bounce));
                if (!l.unheard && !l.doubled) continue;
                ++fails;
                printf("FAIL: taps of %.0f ms (bounce %.0f) in passes of %.0f ms: of 200, %d are not a press and a release, %d are more than one tap\n", held, bounce, pass, l.unheard, l.doubled);
            }
    printf("%s\n", fails ? "FAILED" : "every tap is one press and one release");
    return fails ? 1 : 0;
}
