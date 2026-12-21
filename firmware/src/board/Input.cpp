#include "board/Input.h"

#include "app/Ui.h"
#include "i2c.h"
#include "main.h"
#include "perf/CycleCounter.h"

extern uint32_t SystemCoreClock;

namespace board {

// In DTCM, not RAM_D1 (the tightest region): zero-wait for the interrupts that stamp into it. .dtcm_bss is NOLOAD and zeroed at
// startup, so the member defaults in Input.h are NOT loaded here: init() sets every field whose default is not zero.
__attribute__((section(".dtcm_bss"))) Input input;

using app::Key;
using core::InputKind;

// encoder number -> knob, and direction: the stock pin names say encoder 0..7; which one sits where on the panel is to be checked on
// the board (docs/BRINGUP.md). Until then: 0..3 the top row left to right, 4..7 the bottom row.
const uint8_t Input::kKnobOfEncoder[8] = {0, 1, 2, 3, 4, 5, 6, 7};
const int8_t Input::kDirection[8] = {1, 1, 1, 1, 1, 1, 1, 1};

// I2C addresses (7-bit 0x20 | n, shifted for the HAL) and the key on each bit, from the stock firmware's enums (Global.h)
static const uint16_t kAddr[3] = {(0x20 | 0x25) << 1, (0x20 | 0x20) << 1, (0x20 | 0x21) << 1};
static const Key kLeftKeys[16] = {Key::Stop, Key::Play, Key::Rec, Key::Add, Key::Up, Key::Clear, Key::Left, Key::Ok,
                                  Key::Right, Key::Copy, Key::Down, Key::Paste, Key::Mute, Key::Fill, Key::StepK, Key::Spare};
//                                 RESET     PLAYSTOP   REC       ADD       UP       CLEAR      LEFT       CENTER
//                                 RIGHT     COPY       DOWN      PASTE     MUTE     FILL       STYLE      SONG (bottom left)
static const Key kRightKeys[16] = {Key::File, Key::PartK, Key::Mixer, Key::Osc1, Key::Osc2, Key::Sub, Key::Flt1, Key::Flt2,
                                   Key::Grit, Key::Amp, Key::ModK, Key::Glob, Key::Lane, Key::Info, Key::SongK, Key::Shift};
//                                 FILE       DRUMKIT     MIXER       RHYTHM      METRONOME   IO         FILTER_0    FILTER_1
//                                 EQ         EFFECT_0    EFFECT_1    REVERB      LFO         LAYER_INST LAYER_SONG  KNOB

// MCP23017 registers (IOCON.BANK = 0)
enum : uint8_t { MCP_IODIRA = 0x00, MCP_IPOLA = 0x02, MCP_GPINTENA = 0x04, MCP_DEFVALA = 0x06, MCP_INTCONA = 0x08, MCP_IOCONA = 0x0A, MCP_GPPUA = 0x0C, MCP_GPIOA = 0x12 };

// the encoder timing in raw cycle-counter ticks (a microsecond count derived from them would wrap every 7.8 s at 550 MHz)
static uint32_t usToCycles(uint32_t us) { return (uint32_t)((uint64_t)SystemCoreClock * us / 1000000u); }
// ... worked out once in init(), not in the interrupt (two 64-bit divides per edge, #76). 0 until then: edges before init() are ignored.
static uint32_t gRestCycles = 0, gBounceCycles = 0;

#if !DBOY_I2C_RECOVERY
// The stock recovery for a stuck keypad bus: reset the I2C3 peripheral through RCC, then set it up again.
static void resetI2C3() {
    __HAL_RCC_I2C3_FORCE_RESET();
    HAL_Delay(1);
    __HAL_RCC_I2C3_RELEASE_RESET();
    HAL_I2C_DeInit(&hi2c3);
    MX_I2C3_Init();
}
#endif

static bool padWrite(int p, uint8_t reg, uint8_t* data, uint16_t n) {
#if DBOY_I2C_RECOVERY
    if (!i2cReady(I2cBus::Keys)) return false;
#endif
    return HAL_I2C_Mem_Write(&hi2c3, kAddr[p], reg, I2C_MEMADD_SIZE_8BIT, data, n, 5) == HAL_OK;
}

// the stock set-up for a keypad: all inputs, pull-ups, interrupt on any change, INTA/INTB mirrored
bool Input::setupPad(int p) {
    uint8_t all[2] = {0xFF, 0xFF}, none[2] = {0, 0}, iocon = 0x40;   // count-ok: a register pair, ports A and B
    bool good = true;
    good &= padWrite(p, MCP_IODIRA, all, 2);
    good &= padWrite(p, MCP_IPOLA, none, 2);
    good &= padWrite(p, MCP_GPPUA, all, 2);
    good &= padWrite(p, MCP_DEFVALA, all, 2);
    good &= padWrite(p, MCP_INTCONA, none, 2);
    good &= padWrite(p, MCP_GPINTENA, all, 2);
    good &= padWrite(p, MCP_IOCONA, &iocon, 1);
    good &= padWrite(p, MCP_IOCONA + 1, &iocon, 1);
    return good;
}

void Input::init() {
    gRestCycles = usToCycles(2000000u);   // 1.1e9 at 550 MHz: fits
    gBounceCycles = usToCycles(700u);
    for (int p = 0; p < 3; ++p) { state_[p] = 0xFFFF; pending_[p] = 1; }   // the Input.h defaults (see `input` above)
    for (int p = 0; p < 3; ++p) {
        const bool good = setupPad(p);
        ok_[p] = good;
        uint16_t s;
        if (good && readPad(p, s)) state_[p] = s;   // what is held at power-on is not a press
        pending_[p] = 0;
        stamp_[p].take(0);   // an edge seen before init (MX_GPIO_Init unmasks the EXTI lines first) is not a wait to measure
    }
    static GPIO_TypeDef* const kAPort[8] = {ENCO_0A_GPIO_Port, ENCO_1A_GPIO_Port, ENCO_2A_GPIO_Port, ENCO_3A_GPIO_Port,
                                            ENCO_4A_GPIO_Port, ENCO_5A_GPIO_Port, ENCO_6A_GPIO_Port, ENCO_7A_GPIO_Port};
    static const uint16_t kAPin[8] = {ENCO_0A_Pin, ENCO_1A_Pin, ENCO_2A_Pin, ENCO_3A_Pin, ENCO_4A_Pin, ENCO_5A_Pin, ENCO_6A_Pin, ENCO_7A_Pin};
    static GPIO_TypeDef* const kBPort[8] = {ENCO_0B_GPIO_Port, ENCO_1B_GPIO_Port, ENCO_2B_GPIO_Port, ENCO_3B_GPIO_Port,
                                            ENCO_4B_GPIO_Port, ENCO_5B_GPIO_Port, ENCO_6B_GPIO_Port, ENCO_7B_GPIO_Port};
    static const uint16_t kBPin[8] = {ENCO_0B_Pin, ENCO_1B_Pin, ENCO_2B_Pin, ENCO_3B_Pin, ENCO_4B_Pin, ENCO_5B_Pin, ENCO_6B_Pin, ENCO_7B_Pin};
    for (int i = 0; i < 8; ++i) {
        const uint8_t a = (kAPort[i]->IDR & kAPin[i]) ? 2 : 0, b = (kBPort[i]->IDR & kBPin[i]) ? 1 : 0;
        abPrev_[i] = a | b;
        detents_[i] = 0;
    }
}

bool Input::readPad(int pad, uint16_t& state) {
#if DBOY_I2C_RECOVERY
    if (!i2cReady(I2cBus::Keys)) return false;
#endif
    uint8_t b[2];
    // reading GPIOA/GPIOB also clears the expander's interrupt
    if (HAL_I2C_Mem_Read(&hi2c3, kAddr[pad], MCP_GPIOA, I2C_MEMADD_SIZE_8BIT, b, 2, 3) != HAL_OK) return false;
    state = (uint16_t)(b[0] | (b[1] << 8));
    return true;
}

#if DBOY_I2C_RECOVERY
// A pad that failed a read (or its set-up at power-on) is tried again every kReviveMs: it must answer first, then it gets its whole set-up,
// as it may have lost it. state_ stays, so a key let go meanwhile is still released by the next read.
bool Input::revivePad(int p, uint32_t ms) {
    if (ms - lostAt_[p] < kReviveMs) return false;
    lostAt_[p] = ms;
    uint16_t s;
    if (!readPad(p, s) || !setupPad(p)) return false;
    ++recoveryStats.pads;
    return ok_[p] = true;
}
#endif

// The stock reader, run in the encoder's interrupt: a step in the same direction counts at once, a reversal must be seen twice (kills
// the 15-14-15 jitter of a detent), edges closer than 700 us are bounce, and two seconds of rest forget the direction.
void Input::onEncoderInterrupt(int i) {
    static GPIO_TypeDef* const kAPort[8] = {ENCO_0A_GPIO_Port, ENCO_1A_GPIO_Port, ENCO_2A_GPIO_Port, ENCO_3A_GPIO_Port,
                                            ENCO_4A_GPIO_Port, ENCO_5A_GPIO_Port, ENCO_6A_GPIO_Port, ENCO_7A_GPIO_Port};
    static const uint16_t kAPin[8] = {ENCO_0A_Pin, ENCO_1A_Pin, ENCO_2A_Pin, ENCO_3A_Pin, ENCO_4A_Pin, ENCO_5A_Pin, ENCO_6A_Pin, ENCO_7A_Pin};
    static GPIO_TypeDef* const kBPort[8] = {ENCO_0B_GPIO_Port, ENCO_1B_GPIO_Port, ENCO_2B_GPIO_Port, ENCO_3B_GPIO_Port,
                                            ENCO_4B_GPIO_Port, ENCO_5B_GPIO_Port, ENCO_6B_GPIO_Port, ENCO_7B_GPIO_Port};
    static const uint16_t kBPin[8] = {ENCO_0B_Pin, ENCO_1B_Pin, ENCO_2B_Pin, ENCO_3B_Pin, ENCO_4B_Pin, ENCO_5B_Pin, ENCO_6B_Pin, ENCO_7B_Pin};
    static const int8_t kLut[16] = {0, 0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0};
    if (i < 0 || i >= 8 || gBounceCycles == 0) return;
    const uint8_t ab = ((kAPort[i]->IDR & kAPin[i]) ? 2 : 0) | ((kBPort[i]->IDR & kBPin[i]) ? 1 : 0);
    const uint32_t now = perf::cycles(), dt = now - lastCycles_[i];
    if (dt > gRestCycles) { abPrev_[i] = ab; lastDir_[i] = 0; reversals_[i] = 0; count_[i] = 0; }
    if (dt <= gBounceCycles) return;
    const int dir = kLut[(abPrev_[i] << 2) | ab];
    lastCycles_[i] = now;
    abPrev_[i] = ab;
    if (!dir) return;
    if (dir != lastDir_[i]) {
        if (++reversals_[i] < 2) return;
        lastDir_[i] = (int8_t)dir;
        reversals_[i] = 0;
        count_[i] = 0;
    } else {
        reversals_[i] = 0;
    }
    count_[i] = (int8_t)(count_[i] + dir);
    if (count_[i] >= kEventsPerDetent || count_[i] <= -kEventsPerDetent) {
        detents_[i] = (int16_t)(detents_[i] + (count_[i] > 0 ? 1 : -1));
        count_[i] = 0;
    }
}

void Input::onKeypadInterrupt(int pad) {
    stamp_[pad].mark(perf::cycles());   // before the flag: a read that sees the flag also sees the stamp
    pending_[pad] = 1;
}

void Input::queue(InputKind kind, uint8_t id, int8_t delta, uint32_t cycles) {
    Stamped s{};
    s.ev.kind = kind;
    s.ev.id = id;
    s.ev.delta = delta;
    s.cycles = cycles;
    if (!events_.push(s)) { ++stats_.dropped; return; }
    if (kind == InputKind::Turn) ++stats_.turns;
    else ++stats_.keys;
}

void Input::poll(app::Ui& ui) {
    collect();
    drain(ui);
}

void Input::drain(app::Ui& ui) {
    Stamped s;
    while (events_.pop(s)) {
        core::InputEvent& e = s.ev;
        if (clock_) e.block = clock_(s.cycles, &e.frame);
        switch (e.kind) {
            case InputKind::KeyDown: {
                const bool starts = (Key)e.id == Key::Play && !ui.transport().playing;
                ui.keyDown((Key)e.id);
                if (starts && ui.transport().playing) {
                    const uint32_t waited = perf::cycles() - s.cycles;
                    if (waited > stats_.maxPlayCycles) stats_.maxPlayCycles = waited;
                }
                break;
            }
            case InputKind::KeyUp: ui.keyUp((Key)e.id); break;
            case InputKind::LaneDown: ui.layerDown(e.id, e.block, e.frame); break;
            case InputKind::LaneUp: ui.layerUp(e.id); break;
            case InputKind::Turn: ui.turn(e.id, e.delta); break;
        }
    }
}

void Input::collect() {
    const uint32_t ms = HAL_GetTick();
    // an expander holds its interrupt line until it is read; a missed edge would leave it held, so every pad is also read every 50 ms
    const bool sweep = ms - lastPoll_ >= 50;
    if (sweep) lastPoll_ = ms;
    for (int p = 0; p < 3; ++p) {
#if DBOY_I2C_RECOVERY
        if (!ok_[p] && !revivePad(p, ms)) continue;
#else
        if (!ok_[p]) continue;
#endif
        // the stock 1 ms settle after an interrupt before reading
        if (pending_[p] && !armed_[p]) { armed_[p] = true; pendingSince_[p] = ms; }
        const bool due = armed_[p] && ms - pendingSince_[p] >= 1;
        if (!due && !sweep) continue;
        // cleared BEFORE the read: an interrupt during the read arms the next one instead of being lost
        pending_[p] = 0;
        armed_[p] = false;
        const uint32_t now = perf::cycles(), at = stamp_[p].take(now);
        if (now - at > stats_.maxWaitCycles) stats_.maxWaitCycles = now - at;
        uint16_t s;
        if (!readPad(p, s)) {
#if DBOY_I2C_RECOVERY
            ok_[p] = false;
            lostAt_[p] = ms;
#else
            if (++failures_ >= 3) { resetI2C3(); failures_ = 0; }
#endif
            continue;
        }
        failures_ = 0;
        const uint16_t changed = (uint16_t)(s ^ state_[p]);
        state_[p] = s;
        for (int b = 0; b < 16; ++b) {
            if (!((changed >> b) & 1)) continue;
            const bool down = !((s >> b) & 1);   // active low
            activityMs_ = ms;
            if (dark_) {   // the screen is dark: this press wakes it and nothing else (nor does its release)
                if (down) wakeAsked_ = true;
                continue;
            }
            if (p == Layer) {
                if (b >= 10) continue;
                queue(down ? InputKind::LaneDown : InputKind::LaneUp, (uint8_t)b, 0, at);
            } else {
                const Key k = p == Left ? kLeftKeys[b] : kRightKeys[b];
                queue(down ? InputKind::KeyDown : InputKind::KeyUp, (uint8_t)k, 0, at);
            }
        }
    }
    for (int i = 0; i < 8; ++i) {
        __disable_irq();
        const int d = detents_[i];
        detents_[i] = 0;
        __enable_irq();
        if (d) {
            activityMs_ = ms;
            if (dark_) { wakeAsked_ = true; continue; }
            // one event per poll as before; a delta past int8 (never seen: 127 detents in one main-loop pass) is split, not clipped
            for (int v = d * kDirection[i]; v;) {
                const int step = v > 127 ? 127 : v < -127 ? -127 : v;
                queue(InputKind::Turn, kKnobOfEncoder[i], (int8_t)step, perf::cycles());
                v -= step;
            }
        }
    }
}

}  // namespace board
