cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake_arm.cmake)
project(dboy_cathode_firmware C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)   # gnu++17: newlib only defines M_PI in GNU mode (Plaits needs it)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# D-cache + MPU (src/memory/Mpu.cpp). Measured on the board: the default project plays at 877% of the audio budget without it.
option(DBOY_DCACHE "Enable the D-cache (the SDRAM and the SD driver are set up for it)" ON)
if(DBOY_DCACHE)
    set(DCACHE_VALUE 1)
else()
    set(DCACHE_VALUE 0)
endif()

# Frames the audio interrupt renders at a time (the I2S DMA half-buffer): 32 = 0.73 ms. A bigger block lets one expensive moment (a note start is
# ~300k cycles, nearly a whole 32-frame block) borrow time from the cheap ones around it, at the cost of latency (2 blocks). A power of two.
set(DBOY_AUDIO_BLOCK 32 CACHE STRING "Audio block (I2S half-buffer) in frames")

# A mailbox in RAM for tools/board_script.py (src/board/DebugHook.h): key events in, status and screen strips out, through the debug probe.
option(DBOY_DEBUG_HOOK "Build the debug mailbox for tools/board_script.py" ON)
if(DBOY_DEBUG_HOOK)
    set(DEBUG_HOOK_VALUE 1)
else()
    set(DEBUG_HOOK_VALUE 0)
endif()

# Optimisation level of the Release build. Global -O3 does not link: flash would fit (+63 KB, 58% -> 65%) but the ITCM list, sized at -O2, overflows by 7.5 KB (measured 2026-12-18).
set(DBOY_OPT_LEVEL "-O2" CACHE STRING "Release optimisation flag")

# Single-precision DSP (dsp/include/nemesis/dsp/Real.h). The M7 FPU does float in hardware; double is several times
# slower and libm double routines are far worse. OFF builds the upstream double-precision DSP for comparison.
option(DBOY_FLOAT_DSP "Build the CATHODE DSP in single precision" ON)
# Cheap exp2/log2/tan/log1p/expm1 (dsp/include/nemesis/dsp/FastMath.h) in place of newlib's float libm. Needs FLOAT_DSP.
option(DBOY_FAST_MATH "Use fast approximations for per-sample transcendentals" ON)

# The effects cores' optimizations: EXACT = bit-identical,
# APPROX = ~1 ulp .. 1e-8 (checked spectrally and for aliasing). Only the AMP's oversampler reads them.
option(DBOY_FORK_EXACT "Bit-identical DSP optimizations" ON)
option(DBOY_FORK_APPROX "Nearly exact DSP optimizations (needs DBOY_FORK_EXACT)" ON)
# Screen saver: the display and its backlight go off after this many milliseconds without a key, knob or MIDI action (0 = never). Board scripts (tools/board_script.py)
# do not count as activity, so a script left running for hours lets the panel go dark. The first action wakes it and is not delivered to the UI.
set(DBOY_SCREENSAVER_MS 300000 CACHE STRING "Screen saver delay in ms (0 = off)")

# Half-rate reverb and delay: their cores run at half the sample rate between a 31-tap halfband down and up (src/fx/FxUtil.h): flat to 8 kHz, -6 dB at 11 kHz, 0.68 ms
# extra latency on the wet signal (taken off the delay time). INEXACT; the return above ~9 kHz is softer and the tails are a little darker. ON (owner 2026-10-29).
option(DBOY_FX_HALF_RATE "Run the reverb and delay cores at half the sample rate" ON)


set(CPU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
set(PLAT ${CMAKE_CURRENT_SOURCE_DIR}/platform)
set(HAL  ${PLAT}/Drivers/STM32H7xx_HAL_Driver)

file(GLOB HAL_SRCS CONFIGURE_DEPENDS ${HAL}/Src/*.c)
# Template files shipped by ST that are not meant to be compiled.
list(FILTER HAL_SRCS EXCLUDE REGEX "_template\\.c$")
file(GLOB PLAT_SRCS CONFIGURE_DEPENDS ${PLAT}/Src/*.c)
# What is left of the CATHODE DSP fork (firmware/dsp/, see THIRD_PARTY_NOTICES): the AMP, COMP and REVERB effects' cores and what they use.
set(DSP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/dsp)
set(DSP_FX_SRCS ${DSP_DIR}/src/GampEffect.cpp ${DSP_DIR}/src/CompEffect.cpp ${DSP_DIR}/src/ReverbCore.cpp ${DSP_DIR}/src/EnvelopeFollower.cpp
    ${DSP_DIR}/src/Oversampler.cpp ${DSP_DIR}/src/Svf.cpp)
file(GLOB APP_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/*/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/*/*/*.cpp)
# The redesign's folders (src/core, src/worlds, src/engines) are in APP_SRCS by this glob: a new world or engine is a file in its folder.
# Worlds are integer-only (#pragma GCC poison float double); engines are DSP and take the single-precision literals below.
# FatFs (ChaN's R0.16 with patches 1 and 2, ff.c unmodified after them) and ST's SD glue (FATFS/App, FATFS/Target)
file(GLOB FATFS_SRCS CONFIGURE_DEPENDS ${PLAT}/FatFs/src/*.c ${PLAT}/FatFs/App/*.c ${PLAT}/FatFs/Target/*.c)

# DBOY_COLD_OS: -Os on the code that is never in the audio path (the UI, graphics, board drivers, MIDI, the codec setup, ST's HAL, FatFs). The app region is 99% full, and
# this takes ~88 KB (10%) back without touching the engine's -O2. The audio functions and the ITCM list are unaffected (measured by T5, 2026-10-28).
# The worlds are at -Os too, faces and kernels: a kernel ticks 96 times a beat, one a block at most, so it is no part of the dearest block
# (72 scenes of tests/qemu/scenes.cpp, 2026-12-22: 6.9 KB back, the dearest block +0.0% in the middle scene, +1.0% in the worst).
option(DBOY_COLD_OS "Optimise the cold directories for size" ON)
# DBOY_ISR_APP: the files of app/ that the audio interrupt runs (the sequencer and what it drives). They keep -O2 like the engines; the glob
# below had them at -Os from when app/ was only the UI (QEMU 2026-12-21: seq.step 18,011 -> 15,473 at -O2). What is cold inside them is marked
# DBOY_COLD (core/Cold.h). A new app/ file the interrupt runs goes on this list.
set(DBOY_ISR_APP Sequencer.cpp Harmony.cpp WorldSlots.cpp)
if(DBOY_COLD_OS)
    file(GLOB _cold CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/app/modes/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/pages/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/scenes/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/views/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/board/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/midi/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/codec/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/board.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/worlds/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/memory/*.cpp)
    foreach(_isr ${DBOY_ISR_APP})
        list(REMOVE_ITEM _cold ${CMAKE_CURRENT_SOURCE_DIR}/src/app/${_isr})
    endforeach()
    set_property(SOURCE ${_cold} ${HAL_SRCS} ${PLAT_SRCS} ${FATFS_SRCS} APPEND PROPERTY COMPILE_OPTIONS -Os)
endif()

# itcm_functions.ld (tools/gen_itcm.py) is INCLUDEd by the linker script: relink when it changes.
add_executable(dboy_cathode.elf ${APP_SRCS} ${DSP_FX_SRCS} ${PLAT_SRCS} ${HAL_SRCS} ${FATFS_SRCS} ${PLAT}/Startup/startup_stm32h723zgtx.s)

# the commit, in NEMDIAG.TXT and CRASH.TXT (src/board/BuildId.h)
set(_build_id ${CMAKE_CURRENT_BINARY_DIR}/BuildId.cpp)
add_custom_target(build_id BYPRODUCTS ${_build_id}
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/.. -DOUT=${_build_id} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_id.cmake)
set_source_files_properties(${_build_id} PROPERTIES GENERATED TRUE)
target_sources(dboy_cathode.elf PRIVATE ${_build_id})
add_dependencies(dboy_cathode.elf build_id)

target_include_directories(dboy_cathode.elf PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${PLAT}/Inc
    ${HAL}/Inc
    ${PLAT}/Drivers/CMSIS/Include
    ${PLAT}/Drivers/CMSIS/Device/ST/STM32H7xx/Include
    ${DSP_DIR}/include
    ${PLAT}/FatFs/src
    ${PLAT}/FatFs/App
    ${PLAT}/FatFs/Target)

option(DBOY_SEQ_CYCLES "Time the sequencer's sections per block (board sessions; costs ~7% of the sequencer, so off in a release)" OFF)
option(DBOY_PLATE_PREFETCH "PLATE reverb: hint every cache line the next block reads or writes (#361; staged for a board A/B, output unchanged)" OFF)
# Card builds play the runs that NEMRUN.TXT names (board/Session.h). OFF: compiled in every build, but not linked, which is 13 KB of flash.
option(DBOY_BOARD_SESSION "Card builds: play the runs NEMRUN.TXT names" OFF)
option(DBOY_SESSION_K3B "Board K3B build: starts on 'K3 done' (link with the K3B itcm_functions.ld in the build dir)" OFF)
option(DBOY_SESSION_K7B "Board K7B build: starts on 'K7 done' (link with the K7B itcm_functions.ld in the build dir)" OFF)
if(DBOY_SEQ_CYCLES OR DBOY_SESSION_K3B OR DBOY_SESSION_K7B OR DBOY_RECOVERY_DRILL OR DBOY_CRASH_DRILL)   # of no use without a session
    set(DBOY_BOARD_SESSION ON)
endif()
target_compile_definitions(dboy_cathode.elf PRIVATE
    USE_HAL_DRIVER STM32H723xx $<$<CONFIG:Debug>:DEBUG>
    DBOY_SEQ_CYCLES=$<BOOL:${DBOY_SEQ_CYCLES}>   # the sequencer's per-block split (app/Sequencer.h): board-session builds only (K3 on)
    DBOY_BOARD_SESSION=$<BOOL:${DBOY_BOARD_SESSION}>   # the runner itself (board/Session.h kBoardSessions)
    DBOY_SESSION_K3B=$<BOOL:${DBOY_SESSION_K3B}>   # board K3B: follows K3 on the card (board/Session.cpp)
    DBOY_SESSION_K7B=$<BOOL:${DBOY_SESSION_K7B}>   # board K7B: follows K7 on the card (board/Session.cpp)
    DBOY_PLATE_PREFETCH=$<BOOL:${DBOY_PLATE_PREFETCH}>   # fx/FxPlate.cpp prefetch hints (#361)
    FX_HALF_RATE=$<BOOL:${DBOY_FX_HALF_RATE}>
    DBOY_COST_LEAN=1   # the cost model's unit is the plain lean voice (cost/LeanCostTable.h)
    NEMESIS_FORK_EXACT=$<BOOL:${DBOY_FORK_EXACT}>
    NEMESIS_FORK_APPROX=$<BOOL:${DBOY_FORK_APPROX}>
    SCREENSAVER_MS=${DBOY_SCREENSAVER_MS}
    NEMESIS_FORK_FAST_DATA_DTCM=1
    ENABLE_DCACHE=${DCACHE_VALUE}
    # the HAL's SD timeouts are 0xFFFFFFFF by default: an abort on a stuck card would never return. Data in bus clocks, software in ms
    SDMMC_DATATIMEOUT=6000000U
    SDMMC_SWDATATIMEOUT=1000U
    DBOY_DEBUG_HOOK=${DEBUG_HOOK_VALUE}
    I2S_BLOCK_SIZE=${DBOY_AUDIO_BLOCK})

# main.cpp and the files its loop calls: those that include board/Device.h, and with it the engine headers.
set(DBOY_DEVICE_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
file(GLOB _board_srcs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/board/*.cpp)
foreach(_f ${_board_srcs})
    file(STRINGS ${_f} _device REGEX "^#include \"board/Device.h\"")
    if(_device)
        list(APPEND DBOY_DEVICE_SRCS ${_f})
    endif()
endforeach()
if(DBOY_FLOAT_DSP)
    target_compile_definitions(dboy_cathode.elf PRIVATE NEMESIS_DSP_FLOAT=1)
    if(DBOY_FAST_MATH)
        target_compile_definitions(dboy_cathode.elf PRIVATE NEMESIS_DSP_FAST_MATH=1)
    endif()
    # Unsuffixed literals in the DSP are float, so `x * 0.5` is not silently promoted to a double multiply.
    # CathodeRenderer.cpp is included because the engine's inline processSample() is compiled there.
    # Only files already converted to Real (they include Real.h); the FX sources are still double.
    # main.cpp and its files are included too: they pull the engine headers in, and their inline code needs
    # the same literal typing as the .cpp files or it fails to compile (float vs double std::clamp).
    # The same for every file of ours that includes the engine (src/audio: the renderer, the instrument, the patch map).
    file(GLOB _audio_srcs ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/fx/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/lean/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/engines/*.cpp)
    set(FLOAT_CONST_SRCS ${_audio_srcs} ${DBOY_DEVICE_SRCS})
    foreach(_f ${DSP_FX_SRCS})
        file(READ ${_f} _txt)
        string(FIND "${_txt}" "nemesis/dsp/Real.h" _pos)
        if(NOT _pos EQUAL -1)
            list(APPEND FLOAT_CONST_SRCS ${_f})
        endif()
    endforeach()
    set_source_files_properties(${FLOAT_CONST_SRCS} PROPERTIES COMPILE_OPTIONS "-fsingle-precision-constant")
endif()
# They are cold too (start-up, the main loop, what it calls; the I2S callbacks only call AudioEngine::onBlock), but the line above
# replaces its options, so -Os goes back on here. ~5 KB. SongExport.cpp too: it drives an export in main-loop slices (the instrument it
# runs keeps -O2).
if(DBOY_COLD_OS)
    set_property(SOURCE ${DBOY_DEVICE_SRCS} ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/SongExport.cpp APPEND PROPERTY COMPILE_OPTIONS -Os)
endif()

target_compile_options(dboy_cathode.elf PRIVATE ${CPU_FLAGS}
    -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -fno-threadsafe-statics
    # sqrt/etc. inline to one VFP instruction instead of a libm call that sets errno (nothing here reads errno)
    -fno-math-errno
    -Wall -Wno-unused-parameter
    $<$<CONFIG:Release>:${DBOY_OPT_LEVEL}> $<$<CONFIG:Debug>:-Og -g3>)
# Partial redundancy elimination copies code to save a load on one path. Only the files that earn it keep it: the engines (without it STRING's
# string build is 11% dearer), the step (1.5%) and PUNCH's tape (9%). Elsewhere it was flash for at most 0.6% of a block (72 scenes, 2026-12-22).
file(GLOB PRE_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/engines/*.cpp)
list(APPEND PRE_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/src/fx/FxTape.cpp)
foreach(_isr ${DBOY_ISR_APP})
    list(APPEND PRE_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/${_isr})
endforeach()
target_compile_options(dboy_cathode.elf PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-tree-pre>)
set_property(SOURCE ${PRE_SRCS} APPEND PROPERTY COMPILE_OPTIONS -ftree-pre)
# The 16 KB stack at the top of DTCM instead of the end of AXI SRAM (#68). Board-verified in K1 (docs/BOARD_TESTING.md).
option(DBOY_STACK_DTCM "Put the stack in DTCM (verified on the board in K1)" ON)
if(DBOY_STACK_DTCM)
    target_link_options(dboy_cathode.elf PRIVATE -Wl,--defsym=DBOY_STACK_DTCM=1)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_STACK_DTCM=1)
endif()

# Staged for the board (docs/BOARD_TESTING.md): the audio render's IRQs alone on NVIC preempt level 0 (#69). See main.h.
option(DBOY_NVIC_AUDIO_ALONE "Move SDMMC2/FMC/TIM14/I2C4/BDMA off the audio's preempt level (staged: not yet verified on the board)" OFF)
if(DBOY_NVIC_AUDIO_ALONE)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_NVIC_AUDIO_ALONE=1)
endif()

# Staged for the board: the outputs open once the codec's reference is up (0.4 s after its set-up, no thump), and the line input settles
# between passes of the main loop, not in a 150 to 450 ms stop of the panel (#73). See codec/Settle.h.
option(DBOY_CODEC_SETTLE "Wait for the codec without stopping the main loop (staged: not yet verified on the board)" OFF)
if(DBOY_CODEC_SETTLE)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_CODEC_SETTLE=1)
endif()

# Staged for the board (docs/BOARD_TESTING.md): the board gets itself back from a stuck I2C bus (#74) or a stopped I2S transfer (#73) instead of
# staying frozen or silent until the next power-on. The drill causes those faults on a timer, in a session's drill run (board/Session.h LoadRecoveryDrill): test builds only. See board/Recovery.h.
option(DBOY_I2C_RECOVERY "Free a stuck keypad/codec or LED bus and set its chips up again (staged: not yet verified on the board)" OFF)
option(DBOY_I2S_RECOVERY "Restart the audio transfer after a DMA or I2S error (staged: not yet verified on the board)" OFF)
option(DBOY_RECOVERY_DRILL "TEST BUILDS ONLY: a board session can cause a bus or audio fault every 10 s" OFF)
# A crash or a hang restarts the board into the kept song and writes its cause to the card. The drill crashes it once in each way, in a session's drill run. See board/CrashGuard.h.
option(DBOY_CRASH_GUARD "Watchdog, and restart after a crash (staged: not yet verified on the board)" OFF)
option(DBOY_CRASH_DRILL "TEST BUILDS ONLY: a board session can crash the board in each way, one after the other" OFF)
foreach(_opt DBOY_I2C_RECOVERY DBOY_I2S_RECOVERY DBOY_RECOVERY_DRILL DBOY_CRASH_GUARD DBOY_CRASH_DRILL)
    if(${_opt})
        target_compile_definitions(dboy_cathode.elf PRIVATE ${_opt}=1)
    endif()
endforeach()

# The external memory (#71): its burst length as ST sets it up, and a test of all 16 MB at every start under each read timing. See board/SdramTest.h.
option(DBOY_SDRAM_BL1 "SDRAM burst length 1 instead of 2 (staged: not yet verified on the board)" OFF)
option(DBOY_SDRAM_TEST "TEST BUILDS ONLY: test the whole SDRAM at start-up, six read settings, ~20 s" OFF)
foreach(_opt DBOY_SDRAM_BL1 DBOY_SDRAM_TEST)
    if(${_opt})
        target_compile_definitions(dboy_cathode.elf PRIVATE ${_opt}=1)
    endif()
endforeach()

# The keys are read when an expander's line says so, and no more on a 50 ms timer (#74). See board/Input.h PadLine.
option(DBOY_KEY_LEVEL "Read a keypad while its interrupt line is low (staged: not yet verified on the board)" OFF)
if(DBOY_KEY_LEVEL)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_KEY_LEVEL=1)
endif()

# The song is kept while it plays, not only at a STOP: written in 4 KB pieces between passes of the main loop (release review A10). Off until the
# board says how long a card holds the panel for one piece (docs/BOARD_TESTING.md).
option(DBOY_KEEP_PLAYING "Keep the song every 20 s while it plays (staged: not yet verified on the board)" OFF)
if(DBOY_KEEP_PLAYING)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_KEEP_PLAYING=1)
endif()

# The screen's bus (#75, board/Lcd.cpp).
option(DBOY_LCD_ID "TEST BUILDS: read the screen controller's identity at start-up into NEMDIAG.TXT (#75)" OFF)
option(DBOY_LCD_SOFT_EDGES "Slower edges on the screen's lines, for less noise near the codec (staged: not yet verified on the board)" OFF)
foreach(_opt DBOY_LCD_ID DBOY_LCD_SOFT_EDGES)
    if(${_opt})
        target_compile_definitions(dboy_cathode.elf PRIVATE ${_opt}=1)
    endif()
endforeach()

# The screen's and the key lights' brightness, two knobs on INFO's SETUP (release list M25, board/Dimmer.h).
option(DBOY_DIM "Dim the backlight with a timer and the key lights through their pull-ups (staged: not yet verified on the board)" OFF)
if(DBOY_DIM)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_DIM=1)
endif()

# Core at 520 MHz, the in-spec ceiling without the CPUFREQ_BOOST option bit (#66). Units read cpufreq_boost=0, so 550 MHz runs ~6% over
# spec with TCM ECC on. Default since the K0 board session (docs/BOARD_TESTING.md log, 2026-12-19). See board.cpp and docs/HARDWARE_AUDIT.md.
option(DBOY_CPU_520 "Run the core at 520 MHz instead of 550 (OFF = 550 MHz, out of spec without CPUFREQ_BOOST)" ON)
if(DBOY_CPU_520)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_CPU_520=1)
endif()

# SD card bus speed (#70). SDMMC_CK = 240 MHz / (2 x DIV): 32 = 3.75 MHz (stock), 5 = 24 MHz, inside Default Speed's 25. Default since the K7 board
# session's soak (docs/BOARD_TESTING.md log, 2026-12-22). A card that fails: 8 = 15 MHz.
set(DBOY_SD_CLKDIV 5 CACHE STRING "SDMMC2 ClockDiv (5 = 24 MHz; 32 = stock 3.75 MHz)")
option(DBOY_SD_FLOW "SDMMC2 hardware flow control (needed at 24 MHz: the audio interrupt holds the FIFO off)" ON)
if(DBOY_SD_FLOW)
    set(SD_FLOW_VALUE 1)
else()
    set(SD_FLOW_VALUE 0)
endif()
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_SD_CLKDIV=${DBOY_SD_CLKDIV} DBOY_SD_FLOW=${SD_FLOW_VALUE})

# Per-function stack frames (.su next to each object) for the worst-case stack check in docs/HARDWARE_AUDIT.md (playbook step 1).
# No code change: it only writes the report.
option(DBOY_STACK_USAGE "Write -fstack-usage reports (.su) for every object" OFF)
if(DBOY_STACK_USAGE)
    target_compile_options(dboy_cathode.elf PRIVATE -fstack-usage)
endif()
# ST's HAL and CubeMX output are not held to our warning bar. (APPEND: setting the property would drop DBOY_COLD_OS's -Os.)
set_property(SOURCE ${HAL_SRCS} ${PLAT_SRCS} APPEND PROPERTY COMPILE_OPTIONS -w)

# itcm_functions.ld (tools/gen_itcm.py) is INCLUDEd by the linker script: relink when either changes.
set_target_properties(dboy_cathode.elf PROPERTIES LINK_DEPENDS "${PLAT}/STM32H723ZGTX_FLASH.ld;${PLAT}/itcm_functions.ld")
target_link_options(dboy_cathode.elf PRIVATE ${CPU_FLAGS}
    -T${PLAT}/STM32H723ZGTX_FLASH.ld -L${PLAT} -specs=nano.specs -specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=${CMAKE_BINARY_DIR}/dboy_cathode.map -Wl,--print-memory-usage)

add_custom_command(TARGET dboy_cathode.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary dboy_cathode.elf dboy_cathode.bin
    COMMENT "Raw application image (flash at 0x08020000)")
