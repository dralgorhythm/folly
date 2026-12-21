#include "board/DebugHook.h"

#include <string.h>

#include "board/CardSoak.h"

#include "midi/MidiIn.h"

#if DBOY_DEBUG_HOOK

#include "main.h"   // RCC (SRAM1/2 clocks)

namespace board {

// ~20 KB: it lives in SRAM1/2 (RAM_D2), which nothing else uses, so DTCM keeps its room for the audio's hot state. The MPU makes that RAM
// non-cacheable (memory/Mpu.cpp region 6), so the probe's reads and writes see what the CPU sees; the ISR's ~26 stores a block cost under
// 100 cycles. The section is NOLOAD and not zeroed at reset, and a soft reset keeps SRAM: debugHookEarly() clocks and clears it first.
__attribute__((section(".RAM_D2"))) alignas(8) DebugMailbox debugMail;

static_assert(offsetof(DebugMailbox, ev) == 4 * 4, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, loops) == 4 * 36, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, toastOn) == 4 * 53, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, toast) == 4 * 54, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, capRequest) == 4 * 78, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, voices) == 4 * 80, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, cfgVoices) == 4 * 101, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, partPreset) == 4 * 108, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, waveSlots) == 4 * 115, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, isrBlocks) == 4 * 118, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, isrVoices) == 4 * 129, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, soak) == 4 * 136, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, optsr2) == 4 * 148, "tools/board_script.py reads the mailbox by word index");
static_assert(offsetof(DebugMailbox, cap) == 4 * 152, "tools/board_script.py reads the mailbox by word index");
static_assert(sizeof(DebugMailbox::soak) == sizeof(SoakStatus), "the mailbox holds the soak status");

void debugHookEarly() {
    // SRAM1/2's clocks are off after reset (RM0468 RCC_AHB2ENR); a stale mailbox from the last run (magic set) must not look ready
    RCC->AHB2ENR |= RCC_AHB2ENR_D2SRAM1EN | RCC_AHB2ENR_D2SRAM2EN;
    (void)RCC->AHB2ENR;   // (read back: the clock is on before the first access)
    memset(&debugMail, 0, sizeof(debugMail));
}

void debugHookInit() {
    DebugMailbox& m = debugMail;
    m.head = m.tail = 0;
    m.capRequest = m.capDone = 0;
    m.version = kDebugVersion;
    m.magic = kDebugMagic;   // last: the script waits for it
}

static void apply(app::Ui& ui, app::Project& pj, DebugGovernorFn setGovernor, DebugLeanFn setLean, uint32_t w) {
    const uint8_t type = (uint8_t)(w & 0xFF), a = (uint8_t)((w >> 8) & 0xFF);
    const int b = (int16_t)(w >> 16);
    switch (type) {
        case DbgKeyDown: if (a < (uint8_t)app::Key::Count) ui.keyDown((app::Key)a); break;
        case DbgKeyUp: if (a < (uint8_t)app::Key::Count) ui.keyUp((app::Key)a); break;
        case DbgLayerDown: if (a < 10) ui.layerDown(a); break;
        case DbgLayerUp: if (a < 10) ui.layerUp(a); break;
        case DbgTurn: if (a < 8 && b != 0) ui.turn(a, b); break;
        case DbgMuteLane: if (a < app::kLanes) pj.sounds[a].mute = b != 0; break;
        case DbgSoloPart:
            for (int l = 0; l < app::kLanes; ++l) pj.sounds[l].mute = a != 255 && l != a;   // lane = sound since v10
            break;
        case DbgLoadPreset: ui.debugLoadPreset(a, b); break;
        case DbgMidiNote: {
            midi::Event e;
            e.type = b > 0 ? midi::Type::NoteOn : midi::Type::NoteOff;
            e.channel = 15;
            e.data1 = a;
            e.data2 = (uint8_t)(b > 0 ? b : 0);
            midi::rxQueue.push(e);   // (the UART is the other producer: idle while a script drives the board)
            break;
        }
        case DbgPartVoices: ui.debugSetVoices(a, b); break;
        case DbgGovernor: if (setGovernor) setGovernor(b != 0); break;
        case DbgSoak: soakStart((uint32_t)b); break;
        case DbgLean: if (setLean) setLean(b != 0); break;
        case DbgLanePart: break;   // retired in v10 (a lane owns its sound); the id stays so old scripts don't misparse
        default: break;
    }
}

void debugHookService(app::Ui& ui, app::Project& pj, DebugGovernorFn setGovernor, DebugLeanFn setLean, const gfx::Canvas& canvas) {
    DebugMailbox& m = debugMail;
    if (m.head - m.tail > (uint32_t)kDebugEvents) m.tail = m.head - kDebugEvents;   // the script overran the ring: drop the oldest
    while (m.tail != m.head) {
        const uint32_t w = m.ev[m.tail % kDebugEvents];
        m.tail = m.tail + 1;
        apply(ui, pj, setGovernor, setLean, w);
    }
    const uint32_t req = m.capRequest;
    if (req) {
        const uint32_t strip = req - 1;
        if (strip < (uint32_t)(gfx::kHeight / kCapRows)) {
            canvas.raster(m.cap, (int)strip * kCapRows, kCapRows);
            m.capDone = req;
        }
        m.capRequest = 0;
    }
}

}  // namespace board

#endif
