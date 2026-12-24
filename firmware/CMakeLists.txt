cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake_arm.cmake)
project(dboy_cathode_firmware C CXX ASM)
include(cmake/ccache.cmake)
include(cmake/warnings.cmake)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)   # gnu++17: newlib only defines M_PI in GNU mode (Plaits needs it)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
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

# Screen saver: the display and its backlight go off after this many milliseconds without a key, knob or MIDI action (0 = never). Board scripts (tools/board_script.py)
# do not count as activity, so a script left running for hours lets the panel go dark. The first action wakes it and is not delivered to the UI.
set(DBOY_SCREENSAVER_MS 300000 CACHE STRING "Screen saver delay in ms (0 = off)")


set(CPU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
set(PLAT ${CMAKE_CURRENT_SOURCE_DIR}/platform)
set(HAL  ${PLAT}/Drivers/STM32H7xx_HAL_Driver)

file(GLOB HAL_SRCS CONFIGURE_DEPENDS ${HAL}/Src/*.c)
# Template files shipped by ST that are not meant to be compiled.
list(FILTER HAL_SRCS EXCLUDE REGEX "_template\\.c$")
file(GLOB PLAT_SRCS CONFIGURE_DEPENDS ${PLAT}/Src/*.c)
# What is left of the CATHODE DSP fork (firmware/dsp/, see THIRD_PARTY_NOTICES): the AMP and REVERB effects' cores and what they use.
set(DSP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/dsp)
set(DSP_FX_SRCS ${DSP_DIR}/src/GampEffect.cpp ${DSP_DIR}/src/ReverbCore.cpp ${DSP_DIR}/src/EnvelopeFollower.cpp
    ${DSP_DIR}/src/Svf.cpp)
file(GLOB APP_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/*/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/*/*/*.cpp)
# The redesign's folders (src/core, src/worlds, src/engines) are in APP_SRCS by this glob: a new world or engine is a file in its folder.
# Worlds are integer-only (#pragma GCC poison float double); engines are DSP and take the single-precision literals below.
# FatFs (ChaN's R0.16 with patches 1 and 2, ff.c unmodified after them) and ST's SD glue (FATFS/App, FATFS/Target)
file(GLOB FATFS_SRCS CONFIGURE_DEPENDS ${PLAT}/FatFs/src/*.c ${PLAT}/FatFs/App/*.c ${PLAT}/FatFs/Target/*.c)

# -Os on the code that is never in the audio path (the UI, graphics, board drivers, MIDI, the codec setup, ST's HAL, FatFs): about 88 KB of flash, and
# it does not fit without. The engine, the audio functions and the ITCM list keep -O2 (T5, 2026-10-28).
# The worlds are at -Os too, faces and kernels: a kernel ticks 96 times a beat, one a block at most, so it is no part of the dearest block
# (72 scenes of tests/qemu/scenes.cpp, 2026-12-22: 6.9 KB back, the dearest block +0.0% in the middle scene, +1.0% in the worst).
# DBOY_ISR_APP: the files of app/ where the audio interrupt spends its time. They keep -O2 like the engines; the glob
# below had them at -Os from when app/ was only the UI (QEMU 2026-12-21: seq.step 18,011 -> 15,473 at -O2). What is cold inside them is marked
# DBOY_COLD (core/Cold.h). Harmony.cpp and WorldSlots.cpp run there too, but once a step or a note:
# at -Os they cost a block at most 0.12% (QEMU 2026-12-22), for 2 KB.
set(DBOY_ISR_APP Sequencer.cpp)
file(GLOB _cold CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/app/modes/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/pages/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/scenes/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/views/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/board/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/midi/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/codec/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/board.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/worlds/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/storage/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/memory/*.cpp)
foreach(_isr ${DBOY_ISR_APP})
    list(REMOVE_ITEM _cold ${CMAKE_CURRENT_SOURCE_DIR}/src/app/${_isr})
endforeach()
set_property(SOURCE ${_cold} ${HAL_SRCS} ${PLAT_SRCS} ${FATFS_SRCS} APPEND PROPERTY COMPILE_OPTIONS -Os)
# DBOY_TIGHT: what the audio interrupt never runs also drops passes that trade size for speed, and those that leave code the packer
# (tools/pack_image.py) finds less alike. Pages are drawn as fast without them (0.5%: 27 Starters on 16 pages in QEMU, 2026-12-23).
# Not the app/ files the interrupt calls, the Worlds' ticks (TOMBOLA's a third dearer), the pixels' own files, nor what feeds the sampler.
set(DBOY_TIGHT -fno-schedule-insns2 -fno-tree-loop-im -fno-move-loop-invariants -fno-reorder-blocks -fno-ipa-cp -fno-ipa-sra -fno-caller-saves
    -fno-tree-sra -fno-inline-functions-called-once -fno-code-hoisting -fno-tree-tail-merge -fno-optimize-sibling-calls)
set(_tight ${_cold} ${HAL_SRCS} ${PLAT_SRCS} ${FATFS_SRCS})
set(_faces ${_cold})
list(FILTER _faces INCLUDE REGEX "src/worlds/[A-Za-z]+Face\\.cpp")
list(FILTER _tight EXCLUDE REGEX "src/app/(CostBridge|FxParams|Harmony|WorldSlots|Looper|Model|Params|SampleLib)\\.cpp|src/gfx/(Canvas|Backdrop)\\.cpp|src/worlds/|Lcd|SampleFeed")
list(APPEND _tight ${_faces})
set_property(SOURCE ${_tight} APPEND PROPERTY COMPILE_OPTIONS ${DBOY_TIGHT})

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
# Card builds play the runs that NEMRUN.TXT names (board/Session.h). OFF: compiled in every build, but not linked, which is 13 KB of flash.
option(DBOY_BOARD_SESSION "Card builds: play the runs NEMRUN.TXT names" OFF)
set(DBOY_CARD_BUILD "" CACHE STRING "Card builds: A to E, a build after the first on a card that compares them")
if(DBOY_SEQ_CYCLES OR DBOY_RECOVERY_DRILL OR DBOY_CRASH_DRILL)   # of no use without a session
    set(DBOY_BOARD_SESSION ON)
endif()
target_compile_definitions(dboy_cathode.elf PRIVATE
    USE_HAL_DRIVER STM32H723xx $<$<CONFIG:Debug>:DEBUG>
    DBOY_SEQ_CYCLES=$<BOOL:${DBOY_SEQ_CYCLES}>   # the sequencer's per-block split (app/Sequencer.h): board-session builds only (K3 on)
    DBOY_CARD_BUILD="${DBOY_CARD_BUILD}"
    DBOY_BOARD_SESSION=$<BOOL:${DBOY_BOARD_SESSION}>   # the runner itself (board/Session.h kBoardSessions)
    FX_HALF_RATE=1   # the reverb and delay cores at half the sample rate (fx/FxUtil.h; the owner's choice, 2026-10-29)
    NEMESIS_FORK_APPROX=1
    NEMESIS_DSP_FLOAT=1   # single precision: the M7 does it in hardware (nemesis/dsp/Real.h)
    NEMESIS_DSP_FAST_MATH=1   # nemesis/dsp/FastMath.h in place of newlib's
    SCREENSAVER_MS=${DBOY_SCREENSAVER_MS}
    NEMESIS_FORK_FAST_DATA_DTCM=1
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
# Unsuffixed literals in the DSP are float, so `x * 0.5` is not silently promoted to a double multiply.
# CathodeRenderer.cpp is included because the engine's inline processSample() is compiled there.
# Only files already converted to Real (they include Real.h); the FX sources are still double.
# main.cpp and its files are included too: they pull the engine headers in, and their inline code needs
# the same literal typing as the .cpp files or it fails to compile (float vs double std::clamp).
# The same for every file of ours that includes the engine (src/audio: the renderer, the instrument, the patch map).
file(GLOB _audio_srcs ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/fx/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/fx/lane/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/lean/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/engines/*.cpp)
set(FLOAT_CONST_SRCS ${_audio_srcs} ${DBOY_DEVICE_SRCS})
foreach(_f ${DSP_FX_SRCS})
    file(READ ${_f} _txt)
    string(FIND "${_txt}" "nemesis/dsp/Real.h" _pos)
    if(NOT _pos EQUAL -1)
        list(APPEND FLOAT_CONST_SRCS ${_f})
    endif()
endforeach()
set_source_files_properties(${FLOAT_CONST_SRCS} PROPERTIES COMPILE_OPTIONS "-fsingle-precision-constant")
# They are cold too (start-up, the main loop, what it calls; the I2S callbacks only call AudioEngine::onBlock), but the line above
# replaces its options, so -Os goes back on here. ~5 KB. SongExport.cpp too: it drives an export in main-loop slices (the instrument it
# runs keeps -O2).
set_property(SOURCE ${DBOY_DEVICE_SRCS} ${CMAKE_CURRENT_SOURCE_DIR}/src/audio/SongExport.cpp APPEND PROPERTY COMPILE_OPTIONS -Os)

target_compile_options(dboy_cathode.elf PRIVATE ${CPU_FLAGS}
    -ffunction-sections -fdata-sections -fno-exceptions $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti> $<$<COMPILE_LANGUAGE:CXX>:-fno-threadsafe-statics>
    # sqrt/etc. inline to one VFP instruction instead of a libm call that sets errno (nothing here reads errno)
    -fno-math-errno
    -Wall -Wno-unused-parameter ${DBOY_CLEARED}
    $<$<COMPILE_LANGUAGE:CXX>:-Werror=class-memaccess>   # memset of a type with defaults drops them, as PRISM's froze the board: T(), or new (&x) T()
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

# The other way to room in flash, beside DBOY_PACKED_SOUND: most of what the audio interrupt runs is compiled for size too. It takes no SDRAM. Two things keep it
# from being dear (tools/board_cost.py; everything at a plain -Os gave 66 KB and cost 13 points of a block with effects on four lanes). The effects whose loops
# are small functions called for every sample stay at -O2: at -Os they are calls, and ROOM even grows (ICE took 60% more). So do FM's chords and COLOUR with a mover on it. And where a voice or the mix is made of small functions, they
# are still put inline up to a size. Smaller code also lets more of it fit in ITCM, so it has a list of its own: platform/small_sound/itcm_functions.ld.
option(DBOY_SMALL_SOUND "Compile most of the sound code for size (staged: waits for a card)" OFF)
if(DBOY_SMALL_SOUND)
    set(_small ${_audio_srcs} ${DSP_FX_SRCS})
    foreach(_isr ${DBOY_ISR_APP})
        list(APPEND _small ${CMAKE_CURRENT_SOURCE_DIR}/src/app/${_isr})
    endforeach()
    list(FILTER _small EXCLUDE REGEX "/lane/(Amp|Chorus|Crush|Delay|Ice|LaneFx|Room)\\.cpp|/(Colour|Duck|Fm|FxAmp|FxDelay|FxPlate|FxSection|GampEffect)\\.cpp")
    set_property(SOURCE ${_small} APPEND PROPERTY COMPILE_OPTIONS -Os)
    list(FILTER _small INCLUDE REGEX "/(Drum|EngineLanes|Instrument|Metal|Modal|Sampler)\\.cpp")
    set_property(SOURCE ${_small} APPEND PROPERTY COMPILE_OPTIONS -finline-small-functions --param=max-inline-insns-size=12)
endif()

# Staged for the board: the outputs open once the codec's reference is up (0.4 s after its set-up, no thump), and the line input settles
# between passes of the main loop, not in a 150 to 450 ms stop of the panel (#73). See codec/Settle.h.
option(DBOY_CODEC_SETTLE "Wait for the codec without stopping the main loop (staged: not yet verified on the board)" OFF)
if(DBOY_CODEC_SETTLE)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_CODEC_SETTLE=1)
endif()

# On since K9 (docs/BOARD_TESTING.md): the board gets itself back from a stuck I2C bus (#74) or a stopped I2S transfer (#73) instead of
# staying frozen or silent until the next power-on. The drill causes those faults on a timer, in a session's drill run (board/Session.h LoadRecoveryDrill): test builds only. See board/Recovery.h.
option(DBOY_I2C_RECOVERY "Free a stuck keypad/codec or LED bus and set its chips up again" ON)
option(DBOY_I2S_RECOVERY "Restart the audio transfer after a DMA or I2S error" ON)
option(DBOY_RECOVERY_DRILL "TEST BUILDS ONLY: a board session can cause a bus or audio fault every 10 s" OFF)
# A crash or a hang restarts the board into the kept song and writes its cause to the card. The drill crashes it once in each way, in a session's drill run. See board/CrashGuard.h.
option(DBOY_CRASH_GUARD "Watchdog, and restart after a crash" ON)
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


# A block of sound is rendered one ahead, in an interrupt below the audio DMA's, so a heavy block borrows from the light one after it, for one block (0.73 ms) more
# delay. See audio/BlockAhead.h.
option(DBOY_AUDIO_AHEAD "Render the sound one block ahead" ON)
if(DBOY_AUDIO_AHEAD)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_AUDIO_AHEAD=1)
endif()
# The load control spends that spare block too: it judges the average, not the one heaviest block, and so gives up fewer effects. See audio/AheadLoad.h.
option(DBOY_AHEAD_LOAD "The load control spends the block made ahead; needs DBOY_AUDIO_AHEAD (staged: not yet timed on the board)" OFF)
if(DBOY_AHEAD_LOAD)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_AHEAD_LOAD=1)
endif()

# What the pages and the keys are like when sound takes more of the processor than any song does today: every block that ends sooner than DBOY_FILL_PERCENT of
# its time is waited out. Processor time only, no bus traffic. The load control and the log's load_* do not see it.
option(DBOY_FILL_LOAD "TEST BUILDS: the audio interrupt waits until DBOY_FILL_PERCENT of each block's time is gone" OFF)
set(DBOY_FILL_PERCENT 75 CACHE STRING "DBOY_FILL_LOAD's share of a block, in percent")
if(DBOY_FILL_LOAD)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_FILL_LOAD=${DBOY_FILL_PERCENT})
endif()

# The screen's bus (#75, board/Lcd.cpp).
option(DBOY_LCD_SOFT_EDGES "Slower edges on the screen's lines, for less noise near the codec (staged: not yet verified on the board)" OFF)
if(DBOY_LCD_SOFT_EDGES)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_LCD_SOFT_EDGES=1)
endif()

# The screen's and the key lights' brightness, two knobs on INFO's SETUP (release list M25, board/Dimmer.h).
option(DBOY_DIM "Dim the backlight with a timer and the key lights through their pull-ups (staged: not yet verified on the board)" OFF)
if(DBOY_DIM)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_DIM=1)
endif()

# Two more effects a lane can hold (fx/lane/BadLine.cpp, Ice.cpp; #1612), each on its own: they wait for the flash DBOY_PACKED_SOUND frees (#1608).
option(DBOY_BAD_LINE "BAD LINE, a lane effect: pieces of the sound go missing or stick (staged: not timed on the board, docs/board_checks/bad-line.md)" OFF)
if(DBOY_BAD_LINE)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_BAD_LINE=1)
endif()
option(DBOY_ICE "ICE, a lane effect: a crack that crosses a frozen lake (staged: not timed on the board, docs/board_checks/ice.md)" OFF)
if(DBOY_ICE)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_ICE=1)
endif()
option(DBOY_COMB "COMB, a third MODEL of the CHORUS a lane holds (staged: not timed on the board, docs/board_checks/comb.md)" OFF)
if(DBOY_COMB)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_COMB=1)
endif()

# BOW, an engine: a string that is bowed, a reed, a flute (engines/Bow.cpp; #1612).
option(DBOY_BOW "BOW, an engine: friction and breath (staged: not timed on the board, docs/board_checks/bow.md)" OFF)
if(DBOY_BOW)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_BOW=1)
endif()
include(${CMAKE_CURRENT_SOURCE_DIR}/staged.cmake)
if(STAGED_INCLUDE)   # its Starter, FERRY REEL
    target_include_directories(dboy_cathode.elf BEFORE PRIVATE ${STAGED_INCLUDE})
endif()

# A page where Folly knocks, waits and answers what is played back (app/Knock.h).
option(DBOY_KNOCK "The knock: Folly plays a rhythm and answers the player's (staged: not timed on the board, not tried on people yet)" OFF)
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_KNOCK=$<BOOL:${DBOY_KNOCK}>)


# Things a player finds by trying what the instrument can do (app/Finds.h).
option(DBOY_FINDS "FINDS: notice what a player tries, tell it after STOP and keep it in MY FOLLY/FINDS.TXT, and show it on the third face of INFO (staged)" OFF)
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_FINDS=$<BOOL:${DBOY_FINDS}>)

# STEP as a house (gfx/pages/House.cpp, #1690): in place of its STEPS and CHORD faces, which are then left out.
option(DBOY_HOUSE "STEP as a house: a room for each lane, a window for each step (staged: not timed on the board, docs/board_checks/house.md)" OFF)
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_HOUSE=$<BOOL:${DBOY_HOUSE}>)

# RIDE: a lane reads its own steps in the order a world gives (worlds/World.h `ride`, C2). The groundwork for SWITCHYARD: no world gives an order yet.
option(DBOY_RIDE "RIDE: a lane reads its steps in a world's order (staged: no world rides yet, and its cost is not measured on the board)" OFF)
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_RIDE=$<BOOL:${DBOY_RIDE}>)

# What is packed in flash and unpacked to the end of the SDRAM at start-up (memory/Packed.h): texts, rarely read tables and the code that is copied to ITCM, always.
# Also the code that only the main loop runs, run from there (K10 and K12 passed; DBOY_PACKED_PANEL adds more: K13), and with DBOY_PACKED_SOUND part of the sound's. PACKED_BYTES is one MPU region, less the
# eighths at its start that the heap keeps (memory/Mpu.cpp): 896 KB of 1 MB; the samples' room gives what it takes (Card::allocate), and tools/pack_image.py --check warns when it is nearly full.
option(DBOY_PACKED_PANEL "Pack the lamps and the rest of the panel's helpers too" ON)
option(DBOY_PACKED_SOUND "Pack the sound code that songs seldom wait for too, and run it from SDRAM (waits for a card)" OFF)
set(PACKED_BYTES 917504)   # how much of it is used: docs/PERFORMANCE.md
set(_packed ${PLAT}/packed_code.ld ${PLAT}/packed_more.ld)
if(DBOY_PACKED_PANEL)
    list(APPEND _packed ${PLAT}/packed_panel.ld)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_PACKED_PANEL=1)
endif()
set(_sound "")
if(DBOY_PACKED_SOUND)
    set(_sound ${PLAT}/packed_sound.ld)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_packed} ${_sound})
# Its files are linked last. The linker keeps an inline function in the first object that has it, so one that code outside the list
# uses too, an interrupt's above all, stays in flash with that code. A file listed by function keeps
# its place: its inline functions stay in flash with the rest of it. (That is GNU ld with COMDAT groups; LTO would keep no such order.)
get_target_property(_all dboy_cathode.elf SOURCES)
set(_choice "")
set(_choice_sound "")
foreach(_p ${_packed} ${_sound})
    file(READ ${_p} _text)
    if(_p IN_LIST _sound)
        string(APPEND _choice_sound "${_text}")
    else()
        string(APPEND _choice "${_text}")
    endif()
    file(STRINGS ${_p} _lines REGEX "^ *\\*/(dsp/)?src/.*\\(\\.text ")
    foreach(_l ${_lines})
        string(REGEX REPLACE "^ *\\*/((dsp/)?src/[^(]*)\\(.*" "\\1" _g "${_l}")
        string(REGEX REPLACE "(\\.cpp\\.)?\\*$" "" _g "${_g}")
        file(GLOB _f ${CMAKE_CURRENT_SOURCE_DIR}/${_g}*.cpp)
        list(APPEND _last ${_f})
    endforeach()
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/packed_code_choice.ld CONTENT "${_choice}" @ONLY)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/packed_sound_choice.ld CONTENT "${_choice_sound}" @ONLY)   # (empty without DBOY_PACKED_SOUND; tools/board_cost.py reads it too)
list(REMOVE_ITEM _all ${_last})
set_property(TARGET dboy_cathode.elf PROPERTY SOURCES ${_all} ${_last})
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_PACKED_BYTES=${PACKED_BYTES})
target_link_options(dboy_cathode.elf PRIVATE -Wl,--defsym=PACKED_BYTES=${PACKED_BYTES})
# The flash the image has to fit in: the board's. tools/staged_build.sh, whose image nobody runs, gives it more.
set(DBOY_FLASH_KB 896 CACHE STRING "Flash the image may take, KB (the board has 896; more only for a build that never runs on it)")
math(EXPR _flash_bytes "${DBOY_FLASH_KB} * 1024")
target_link_options(dboy_cathode.elf PRIVATE -Wl,--defsym=FLASH_BYTES=${_flash_bytes})
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Core at 520 MHz, the in-spec ceiling without the CPUFREQ_BOOST option bit (#66). Units read cpufreq_boost=0, so 550 MHz runs ~6% over
# spec with TCM ECC on. Default since the K0 board session (docs/BOARD_TESTING.md log, 2026-12-19). See board.cpp and docs/HARDWARE_AUDIT.md.
option(DBOY_CPU_520 "Run the core at 520 MHz instead of 550 (OFF = 550 MHz, out of spec without CPUFREQ_BOOST)" ON)
if(DBOY_CPU_520)
    target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_CPU_520=1)
endif()

# SD card bus speed (#70). SDMMC_CK = 240 MHz / (2 x DIV): 32 = 3.75 MHz (stock), 5 = 24 MHz, inside Default Speed's 25. Default since the K7 board
# session's soak (docs/BOARD_TESTING.md log, 2026-12-22). A card that fails: 8 = 15 MHz.
set(DBOY_SD_CLKDIV 5 CACHE STRING "SDMMC2 ClockDiv (5 = 24 MHz; 32 = stock 3.75 MHz)")
target_compile_definitions(dboy_cathode.elf PRIVATE DBOY_SD_CLKDIV=${DBOY_SD_CLKDIV})

# The staged options that are on, by name, for a card's log (board/SessionRunner.cpp): two builds of one card must not look alike.
get_cmake_property(_cached CACHE_VARIABLES)
set(_staged "")
foreach(_opt ${_cached})
    get_property(_help CACHE ${_opt} PROPERTY HELPSTRING)
    if(_opt MATCHES "^DBOY_" AND _help MATCHES "staged|waits for a card" AND ${_opt})
        string(REPLACE "DBOY_" "" _opt ${_opt})
        list(APPEND _staged ${_opt})
    endif()
endforeach()
string(REPLACE ";" "," _staged "${_staged}")
set_property(SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/src/board/SessionRunner.cpp APPEND PROPERTY COMPILE_DEFINITIONS "DBOY_STAGED=\"${_staged}\"")

# ST's HAL and CubeMX output are not held to our warning bar. (APPEND: setting the property would drop their -Os.)
set_property(SOURCE ${HAL_SRCS} ${PLAT_SRCS} APPEND PROPERTY COMPILE_OPTIONS -w)

# itcm_functions.ld (tools/gen_itcm.py) is INCLUDEd by the linker script: relink when either changes.
set(_itcm ${PLAT})
if(DBOY_SMALL_SOUND)
    set(_itcm ${PLAT}/small_sound)   # (tools/gen_itcm.py list_of() looks for it there too)
endif()
set_target_properties(dboy_cathode.elf PROPERTIES LINK_DEPENDS "${PLAT}/STM32H723ZGTX_FLASH.ld;${_itcm}/itcm_functions.ld;${CMAKE_BINARY_DIR}/packed_code_choice.ld;${CMAKE_BINARY_DIR}/packed_sound_choice.ld")
target_link_options(dboy_cathode.elf PRIVATE ${CPU_FLAGS}
    -T${PLAT}/STM32H723ZGTX_FLASH.ld -L${_itcm} -L${PLAT} -L${CMAKE_BINARY_DIR} -specs=nano.specs -specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=${CMAKE_BINARY_DIR}/dboy_cathode.map -Wl,--print-memory-usage)

add_custom_command(TARGET dboy_cathode.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary -R .itcm -R .tables -R .packed dboy_cathode.elf dboy_cathode.bin
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/pack_image.py dboy_cathode.elf
    COMMENT "Raw application image (flash at 0x08020000)")
