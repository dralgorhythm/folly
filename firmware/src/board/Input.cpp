#include "board/Input.h"

#include "app/Ui.h"
#include "i2c.h"
#include "main.h"
#include "perf/CycleCounter.h"

namespace board {

// In DTCM, not RAM_D1 (the tightest region): zero-wait for the interrupts that stamp into it. .dtcm_bss is NOLOAD and zeroed at
// startup, so the member defaults in Input.h are NOT loaded here: init() sets every field whose default is not zero.
__attribute__((section(".dtcm_bss"))) Input input;

using app::Key;
using core::InputKind;

// encoder number -> knob, and direction: the stock pin names say encoder 0..7; which one sits where on the panel is to be checked on
// the board (docs/BRINGUP.md). Until then: 0..3 the top row left to right, 4..7 the bottom row.
const uint8_t Input::kKnobOfEncoder[kKnobs] = {0, 1, 2, 3, 4, 5, 6, 7};
const int8_t Input::kDirection[kKnobs] = {1, 1, 1, 1, 1, 1, 1, 1};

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
enum : uint8_t { MCP_IODIRA = 0x00, MCP_IPOLA = 0x02, MCP_GPINTENA = 0x04, MCP_DEFVALA = 0x06, MCP_INTCONA = 0x08, MCP_IOCONA = 0x0A, MCP_GPPUA = 0x0C, MCP_INTFA = 0x0E, MCP_GPIOA = 0x12 };

// The levels of all eight encoders, A of encoder n in bit 2n + 1 and B in bit 2n
static uint32_t knobLevels() {
    const uint32_t a = GPIOA->IDR, c = GPIOC->IDR, e = GPIOE->IDR, f = GPIOF->IDR, g = GPIOG->IDR;
    const auto ab = [](uint32_t aPort, uint32_t aPin, uint32_t bPort, uint32_t bPin, int n) {
        return ((aPort & aPin ? 2u : 0u) | (bPort & bPin ? 1u : 0u)) << (2 * n);
    };
    return ab(e, ENCO_0A_Pin, e, ENCO_0B_Pin, 0) | ab(e, ENCO_1A_Pin, a, ENCO_1B_Pin, 1) | ab(e, ENCO_2A_Pin, a, ENCO_2B_Pin, 2)
         | ab(e, ENCO_3A_Pin, a, ENCO_3B_Pin, 3) | ab(g, ENCO_4A_Pin, g, ENCO_4B_Pin, 4) | ab(g, ENCO_5A_Pin, g, ENCO_5B_Pin, 5)
         | ab(f, ENCO_6A_Pin, c, ENCO_6B_Pin, 6) | ab(f, ENCO_7A_Pin, c, ENCO_7B_Pin, 7);
}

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
    for (int p = 0; p < 3; ++p) { state_[p] = 0xFFFF; pending_[p] = 1; }   // the Input.h defaults (see `input` above)
    for (int p = 0; p < 3; ++p) {
        const bool good = setupPad(p);
        ok_[p] = good;
        uint16_t s;
        if (good && readPad(p, s)) state_[p] = s;   // what is held at power-on is not a press
        pending_[p] = 0;
        stamp_[p].take(0);   // an edge seen before init (MX_GPIO_Init unmasks the EXTI lines first) is not a wait to measure
    }
    const uint32_t at = knobLevels();
    for (int i = 0; i < kKnobs; ++i) { knobs_[i].start((uint8_t)(at >> (2 * i) & 3)); detents_[i] = 0; }
    // TIM7 runs at twice APB1's clock (the prescaler is not 1). Below the audio render: the reader rides out the wait (ctest knob).
    TIM7->CR1 = 0;
    TIM7->PSC = 9;
    TIM7->ARR = 2u * HAL_RCC_GetPCLK1Freq() / (10u * 1000u * Knob::kHz) - 1u;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;
    TIM7->CR1 = TIM_CR1_CEN;
}

bool Input::readPad(int pad, uint16_t& state, uint16_t* first) {
#if DBOY_I2C_RECOVERY
    if (!i2cReady(I2cBus::Keys)) return false;
#endif
    uint8_t b[6];   // count-ok: three register pairs in a row, INTF, INTCAP and GPIO: the key that spoke first on each port, its port as it stood then, and now
    // reading INTCAP or GPIO also clears the expander's interrupt
    if (HAL_I2C_Mem_Read(&hi2c3, kAddr[pad], MCP_INTFA, I2C_MEMADD_SIZE_8BIT, b, sizeof b, 3) != HAL_OK) return false;
    const auto pair = [&b](int i) { return (uint16_t)(b[i] | (b[i + 1] << 8)); };
    state = pair(4);
    if (first) *first = (uint16_t)((state_[pad] & ~pair(0)) | (pair(2) & pair(0)));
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

void Input::sampleKnobs() {
    const uint32_t at = knobLevels();
    for (int i = 0; i < kKnobs; ++i) {
        const uint8_t ab = (uint8_t)(at >> (2 * i) & 3);
        if (knobs_[i].still(ab)) continue;
        if (const int d = knobs_[i].sample(ab)) detents_[i] = (int16_t)(detents_[i] + d);
    }
}

extern "C" void TIM7_IRQHandler(void) {
    TIM7->SR = 0;
    __DSB();   // the flag is down before the handler returns, or it would run twice
    input.sampleKnobs();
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
            case InputKind::Turn: ui.handTurn(e.id, e.delta); break;
        }
    }
}

#if DBOY_KEY_LEVEL
static bool lineLow(int pad) {   // by Input::Pad
    static GPIO_TypeDef* const kPort[] = {MX_X_INT_GPIO_Port, MX_A_INT_GPIO_Port, MX_B_INT_GPIO_Port};
    static const uint16_t kPin[] = {MX_X_INT_Pin, MX_A_INT_Pin, MX_B_INT_Pin};
    return !(kPort[pad]->IDR & kPin[pad]);
}
constexpr uint32_t kSweepMs = 250;   // the line says when a pad must be read: the sweep is only for a line that is stuck
#else
constexpr uint32_t kSweepMs = 50;
#endif

// The pad stands at `s` now: a press or a release for each key that differs.
void Input::take(int p, uint16_t s, uint32_t at, uint32_t ms) {
    const uint16_t changed = (uint16_t)(s ^ state_[p]);
    if (!changed) return;
    state_[p] = s;
    activityMs_ = changedMs_[p] = ms;
    constexpr int kPortPins = 16;   // both halves of an expander
    for (int b = 0; b < kPortPins; ++b) {
        if (!((changed >> b) & 1)) continue;
        const bool down = !((s >> b) & 1);   // active low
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

void Input::collect() {
    const uint32_t ms = HAL_GetTick();
    // an expander holds its interrupt line until it is read; a missed edge would leave it held, so every pad is also read now and then
    const bool sweep = ms - lastPoll_ >= kSweepMs;
    if (sweep) lastPoll_ = ms;
    for (int p = 0; p < 3; ++p) {
#if DBOY_I2C_RECOVERY
        if (!ok_[p] && !revivePad(p, ms)) continue;
#else
        if (!ok_[p]) continue;
#endif
#if DBOY_KEY_LEVEL
        if (line_[p].owes(lineLow(p))) pending_[p] = 1;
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
        uint16_t s, first;
        if (!readPad(p, s, &first)) {
#if DBOY_I2C_RECOVERY
            ok_[p] = false;
            lostAt_[p] = ms;
#else
            if (++failures_ >= 3) { resetI2C3(); failures_ = 0; }
#endif
            continue;
        }
        failures_ = 0;
        // A key tapped while a pass took long (a song loading or being kept, #1626) is up again by now: it is taken as the pad stood when it spoke, then
        // as it stands. Only then: a read that comes soon finds the key still down, and an edge just after a change is that key's bounce, not another tap.
        const uint32_t waited = (now - at) / (SystemCoreClock / 1000u);
        if (waited < kBounceMs || (int32_t)(ms - waited - changedMs_[p]) < (int32_t)kBounceMs) first = s;
#if DBOY_KEY_LEVEL
        line_[p].read(first != state_[p] || s != first, lineLow(p));
#endif
        take(p, first, at, ms);
        take(p, s, at, ms);
    }
    for (int i = 0; i < kKnobs; ++i) {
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
