cmake_minimum_required(VERSION 3.20)
project(dboy_host_tests CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Fused multiply-add, as the target (Cortex-M7 VFMA) and Apple Silicon (where the goldens began) both contract a*b+c. Baseline x86-64 has no FMA, so
# there the same source rounds differently: 4 waveform pixels on osc1/osc-bank and the fast-tan error past its limit (#61). Every x86-64 CPU a
# runner or a laptop has had since 2013 does FMA.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    add_compile_options(-mfma)
endif()

# Hardware-independent firmware code, tested on the host. Run: ctest --test-dir build
enable_testing()

# The DSP fork's headers and the build it is configured for: fw_dsp and fw_dsp_exact below, and the engines (kernels.cmake), which use its headers only.
set(FORK_DSP ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/dsp)
add_library(fw_dsp_config INTERFACE)
target_include_directories(fw_dsp_config INTERFACE "${FORK_DSP}/include" "${FORK_DSP}/thirdparty/plaits")
target_compile_definitions(fw_dsp_config INTERFACE NEMESIS_FORK_EXACT=1 NEMESIS_FORK_APPROX=1 NEMESIS_FORK_MAX_VOICES=8 DSP_IS_FORK=1)

# Under emcmake: only the kernel folders, the same sources and goldens as the host, run by ctest under node (the toolchain's emulator).
# CI's WASM tier (T3) runs this: a world's hit list or an engine's render that differs from the host's goldens fails there.
#   emcmake cmake -S tests -B build-kernels && cmake --build build-kernels && ctest --test-dir build-kernels --output-on-failure
if(EMSCRIPTEN)
    include(kernels.cmake)
    return()
endif()

# The engine registry and its rows (and what they draw with): the factory builders hand the model engines::paramsOf (X04's flip); the UI targets link them too (X05)
file(GLOB _engine_srcs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/Canvas.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/fonts/Fonts.cpp)
# a UI target builds a factory project, so it links the registry and the DSP the engines draw on
function(with_engines t)
    target_sources(${t} PRIVATE ${_engine_srcs})
    target_link_libraries(${t} PRIVATE fw_dsp)
endfunction()
add_compile_definitions(DBOY_SEQ_WARM=1)   # the sequencer's warm-ahead hints run in every host test that plays (staged OFF on the board; hints never change output)
add_compile_definitions(DBOY_LOCKED_CHECK=1)   # every host test that plays checks the sequencer's skipped lock searches against the pool (Sequencer.h stepRead)
add_compile_definitions(DBOY_PRESET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../content/presets"
    DBOY_PRESET_MORE="${CMAKE_CURRENT_SOURCE_DIR}/../content/presets2:${CMAKE_CURRENT_SOURCE_DIR}/../content/synthwave:${CMAKE_CURRENT_SOURCE_DIR}/../content/techno:${CMAKE_CURRENT_SOURCE_DIR}/../content/synthpop:${CMAKE_CURRENT_SOURCE_DIR}/../content/trance:${CMAKE_CURRENT_SOURCE_DIR}/../content/ebm:${CMAKE_CURRENT_SOURCE_DIR}/../content/royksopp:${CMAKE_CURRENT_SOURCE_DIR}/../content/delerium:${CMAKE_CURRENT_SOURCE_DIR}/../content/voice:${CMAKE_CURRENT_SOURCE_DIR}/../content/prism")   # the library the tests load: content/presets and the folders the card is also given (tests/app/PresetHost.h)
add_executable(midi_test midi/test_midi.cpp)
target_include_directories(midi_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
find_package(Threads REQUIRED)
target_link_libraries(midi_test PRIVATE Threads::Threads)
target_compile_options(midi_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME midi COMMAND midi_test)

# the real SD driver and FatFs on a modelled card, DMA and cache
enable_language(C)
set(FF ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/platform/FatFs)
set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
# The engine registry and its rows: the factory builders and the project file hand the model engines::paramsOf (X04's type flip)
file(GLOB FW_ENGINES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp)
# (they build on the DSP fork's headers, as fw_dsp_config gives them, in whichever target lists them)
set(FW_ENGINES_PROPS INCLUDE_DIRECTORIES "${FORK_DSP}/include;${FORK_DSP}/thirdparty/plaits"
    COMPILE_DEFINITIONS "NEMESIS_FORK_EXACT=1;NEMESIS_FORK_APPROX=1;NEMESIS_FORK_MAX_VOICES=8;DSP_IS_FORK=1")
set_source_files_properties(${FW_ENGINES} PROPERTIES ${FW_ENGINES_PROPS})
# ... and the world registry, which the sequencer runs (W00): every target that lists the engines gets it, faces and the Canvas they draw on included
file(GLOB FW_WORLDS CONFIGURE_DEPENDS ${FW}/worlds/*.cpp)
list(APPEND FW_ENGINES ${FW_WORLDS} ${FW}/gfx/Canvas.cpp ${FW}/gfx/fonts/Fonts.cpp)
add_executable(storage_test storage/test_storage.cpp storage/test_card.cpp storage/SdModel.cpp ${FW}/storage/CardCheck.cpp ${FW}/board/Card.cpp ${FW}/board/CardSoak.cpp ${FW}/app/HotSet.cpp ${FW}/gfx/Backdrop.cpp
    ${FW}/app/Params.cpp ${FW}/app/FxParams.cpp ${FW}/app/WaveLib.cpp ${FW}/app/SampleLib.cpp ${FW}/app/Model.cpp ${FW}/app/FactoryProjects.cpp ${FW}/app/Starters.cpp ${FW}/app/FactoryKits.cpp ${FW_ENGINES} ${FW}/app/CostBridge.cpp ${FW}/app/ProjectFile.cpp
    ${FW}/app/MidiMap.cpp ${FW}/app/MidiPhrase.cpp ${FW}/app/FactoryPhrases.cpp ${FF}/App/fatfs.c ${FF}/Target/sd_diskio.c ${FF}/Target/bsp_driver_sd.c
    ${FF}/src/ff.c ${FF}/src/ff_gen_drv.c ${FF}/src/diskio.c ${FF}/src/ffunicode.c)
target_include_directories(storage_test PRIVATE storage storage/hal ${FW} ${FF}/App ${FF}/Target ${FF}/src)
target_compile_definitions(storage_test PRIVATE ENABLE_DCACHE=1 SD_DMA_REACHES=sd_model_reaches DBOY_COST_LEAN=1 DBOY_BACKDROP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/board/backdrops")
set_source_files_properties(${FF}/App/fatfs.c ${FF}/Target/sd_diskio.c ${FF}/Target/bsp_driver_sd.c ${FF}/src/ff.c ${FF}/src/ff_gen_drv.c ${FF}/src/diskio.c
    ${FF}/src/ffunicode.c PROPERTIES COMPILE_OPTIONS -w)
add_test(NAME storage COMMAND storage_test)

add_executable(cost_test cost/test_cost.cpp)
target_include_directories(cost_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(cost_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cost COMMAND cost_test)
# the same tests on the lean voice's table (the firmware's own, DBOY_COST_LEAN)
add_executable(cost_test_lean cost/test_cost.cpp)
target_include_directories(cost_test_lean PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(cost_test_lean PRIVATE DBOY_COST_LEAN=1)
target_compile_options(cost_test_lean PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cost_lean COMMAND cost_test_lean)

add_executable(dump_cost cost/dump_cost.cpp)
target_include_directories(dump_cost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)

# The panel's app core (firmware/src/app): UI state machine, sequencer, project file. A port of the mockup's test suite.
add_executable(app_test app/test_app.cpp ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Screen.cpp ../firmware/src/gfx/Splash.cpp ../firmware/src/gfx/SplashArt.cpp ../firmware/src/app/DemoSet.cpp ../firmware/src/views/WorldView.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/fonts/Fonts.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Ui.cpp ../firmware/src/app/UiMidi.cpp ../firmware/src/app/Print.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/modes/StepTracker.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/MidiExport.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(app_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(app_test)
target_compile_options(app_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME app COMMAND app_test)
# the app on the lean voice's cost table, as the firmware builds it (DBOY_COST_LEAN)
add_executable(app_test_lean $<TARGET_PROPERTY:app_test,SOURCES>)
target_include_directories(app_test_lean PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(app_test_lean)
target_compile_definitions(app_test_lean PRIVATE DBOY_COST_LEAN=1)
target_compile_options(app_test_lean PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME app_lean COMMAND app_test_lean)

# The firmware's screen drawn on the host (PPM files), to compare with the mockup's reference shots.
add_executable(render_screens app/render_screens.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Ui.cpp ../firmware/src/app/UiMidi.cpp ../firmware/src/app/Print.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/modes/StepTracker.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Screen.cpp ../firmware/src/gfx/Splash.cpp ../firmware/src/gfx/SplashArt.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/DemoSet.cpp ../firmware/src/views/WorldView.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
target_include_directories(render_screens PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(render_screens)
target_compile_options(render_screens PRIVATE -Wall -Wextra -Wno-unused-parameter)
# the same on the lean voice's cost table, as the firmware builds it: the numbers on the screens of the website (web/tools/make_screens.py) are the board's
add_executable(render_screens_lean $<TARGET_PROPERTY:render_screens,SOURCES>)
target_include_directories(render_screens_lean PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(render_screens_lean)
target_compile_definitions(render_screens PRIVATE DBOY_ALL_PHRASES=1)   # the same phrase set as screens_golden_test, so its pictures match the goldens
target_compile_definitions(render_screens_lean PRIVATE DBOY_COST_LEAN=1)
target_compile_options(render_screens_lean PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The toast and the lane flash (firmware/src/app/ToastCenter.h), split out of app::Ui: header only, host timing unit tests.
add_executable(toast_center_test app/test_toast_center.cpp)
target_include_directories(toast_center_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(toast_center_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME toast_center COMMAND toast_center_test)

# DEMO V0, the factory project the scripted play-through runs on until the cutover (tests/demo/, issue #175): its arc, FILL and determinism, on the
# sequencer alone (no audio, a few milliseconds).
add_executable(demo_v0_test demo/test_demo_v0.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES}
    ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(demo_v0_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(demo_v0_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME demo_v0 COMMAND demo_v0_test)

# The one-level undo (firmware/src/app/UndoStack.h), split out of app::Ui: header only, a host unit test for every kind of undo.
add_executable(energy_test app/test_energy.cpp)
target_include_directories(energy_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(energy_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME energy COMMAND energy_test)

add_executable(undo_stack_test app/test_undo_stack.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(undo_stack_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(undo_stack_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME undo_stack COMMAND undo_stack_test)

# The lane / pattern / song clipboard (firmware/src/app/Clipboard.h), split out of app::Ui: header only, a host unit test of its storage.
add_executable(clipboard_test app/test_clipboard.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(clipboard_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(clipboard_test)
target_compile_options(clipboard_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME clipboard COMMAND clipboard_test)

# The REC screen's session (firmware/src/app/RecordSession.h) and the song export's (ExportSession.h), split out of app::Ui: header only, host unit
# tests against a fake Services.
add_executable(record_session_test app/test_record_session.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(record_session_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(record_session_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME record_session COMMAND record_session_test)

add_executable(export_session_test app/test_export_session.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(export_session_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(export_session_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME export_session COMMAND export_session_test)

# The sample knobs' folder -> sample pick subsystem (firmware/src/app/SampleBrowser.h), split out of app::Ui: header only, a host unit test against a fake Services.
add_executable(sample_browser_test app/test_sample_browser.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(sample_browser_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(sample_browser_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME sample_browser COMMAND sample_browser_test)

# The field-binding descriptor table (firmware/src/app/Binding.h, Bindings.cpp): a host unit test driving every row's load / clamp-edit.
add_executable(bindings_test app/test_bindings.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES}
    ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(bindings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(bindings_test)
target_compile_options(bindings_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME bindings COMMAND bindings_test)

# The parameter-id registry (firmware/src/app/ParamIds.h): every row in the committed id list (tests/core/ids/params.ids), every knob has one id.
add_executable(param_ids_test app/test_param_ids.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/SampleLib.cpp
    ../firmware/src/app/WaveLib.cpp)
target_include_directories(param_ids_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(param_ids_test PRIVATE DBOY_PARAM_IDS="${CMAKE_CURRENT_SOURCE_DIR}/core/ids/params.ids")
target_compile_options(param_ids_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME param_ids COMMAND param_ids_test)

# The role table (firmware/src/app/Roles.h, design 16.2, C04): header only, held to tests/core/ids/roles.ids.
add_executable(roles_test app/test_roles.cpp)
target_include_directories(roles_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(roles_test PRIVATE DBOY_ROLE_IDS="${CMAKE_CURRENT_SOURCE_DIR}/core/ids/roles.ids")
target_compile_options(roles_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME roles COMMAND roles_test)

# The SD card's slot cache (firmware/src/app/CardSlots.h), split out of app::Ui: header only, a host unit test against a fake Services.
add_executable(card_slots_test app/test_card_slots.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp)
target_include_directories(card_slots_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(card_slots_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME card_slots COMMAND card_slots_test)

# The v10 model (firmware/src/app/Model.h, app::v10; cutover X01 #135): sanitize's properties and the lock pool. COLOUR's table is the one
# real registry row it reads; the rest is a fake engine (the registries link only for the factory builders, X04).
add_executable(model_v10_test app/test_model_v10.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ${FW_ENGINES})
target_include_directories(model_v10_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(model_v10_test PRIVATE fw_dsp_config)
target_compile_options(model_v10_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME model_v10 COMMAND model_v10_test)

# Cards on the table (firmware/src/app/Cards.h, P05 #170): each kind lands and lifts exactly, covering, ramps, LIFE; the deck table it bakes.
add_executable(cards_test app/test_cards.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ${FW_ENGINES})
target_include_directories(cards_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(cards_test PRIVATE fw_dsp_config)
target_compile_options(cards_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cards COMMAND cards_test)

# NMPJ, the v10 project file (firmware/src/app/ProjectFile.*, app::v10; cutover X02 #136) on the real registries, and its loader fuzzer: a
# deterministic mutation run sized for CI, under the address and undefined-behaviour sanitizers (tests/fuzz/fuzz_project.cpp; DBOY_FUZZ_ITERS).
file(GLOB _v10_file_engines CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp)
set(_v10_file_srcs ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ../firmware/src/app/Params.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ${_v10_file_engines})
add_executable(project_file_v10_test storage/test_project_file_v10.cpp ${_v10_file_srcs})
target_include_directories(project_file_v10_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(project_file_v10_test PRIVATE fw_dsp_config)
target_compile_definitions(project_file_v10_test PRIVATE DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures")
target_compile_options(project_file_v10_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME project_file_v10 COMMAND project_file_v10_test)
# The factory phrases' card files (tools/phrases.py card): every phrase compiled in (DBOY_ALL_PHRASES), the builtin ones read from PhraseTable.inc.
add_executable(phrase_card app/phrase_card.cpp ${_v10_file_srcs})
target_include_directories(phrase_card PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(phrase_card PRIVATE fw_dsp_config)
target_compile_definitions(phrase_card PRIVATE DBOY_ALL_PHRASES=1 DBOY_PHRASE_TABLE="${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/app/PhraseTable.inc")
target_compile_definitions(project_file_v10_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_PHRASE_CARD="${CMAKE_CURRENT_SOURCE_DIR}/../content/phrases/card")
# Phrases from Standard MIDI Files (F05 #311, app/MidiPhrase.*) and their fuzzer (tests/fuzz/fuzz_midi.cpp, under ASan and UBSan).
add_executable(midi_phrase_test app/test_midi_phrase.cpp ../firmware/src/app/MidiPhrase.cpp ${_v10_file_srcs})
target_include_directories(midi_phrase_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(midi_phrase_test PRIVATE fw_dsp_config)
add_test(NAME midi_phrase COMMAND midi_phrase_test)
add_executable(fuzz_midi fuzz/fuzz_midi.cpp ../firmware/src/app/MidiPhrase.cpp ${_v10_file_srcs})
target_include_directories(fuzz_midi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(fuzz_midi PRIVATE fw_dsp_config)
target_compile_options(fuzz_midi PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize=null,nonnull-attribute,returns-nonnull-attribute -fno-sanitize-recover=all -fno-omit-frame-pointer)
target_link_options(fuzz_midi PRIVATE -fsanitize=address,undefined)
add_test(NAME fuzz_midi COMMAND fuzz_midi)
add_executable(fuzz_project fuzz/fuzz_project.cpp ${_v10_file_srcs})
target_include_directories(fuzz_project PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(fuzz_project PRIVATE fw_dsp_config)
# (GCC's null checks make app/ParamIds.h's constexpr table asserts non-constant: those three stay off)
target_compile_options(fuzz_project PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize=null,nonnull-attribute,returns-nonnull-attribute -fno-sanitize-recover=all -fno-omit-frame-pointer)
target_link_options(fuzz_project PRIVATE -fsanitize=address,undefined)
add_test(NAME fuzz_project COMMAND fuzz_project)

# The mode controllers (firmware/src/app/modes/) over the app::Panel boundary, with no app::Ui: a host unit test proving each is constructible from
# PanelState + the Project/Transport/samples + the collaborators + the roles, and driving its bindings/cells and the typed lock transitions (issue #33).
add_executable(panel_modes_test app/test_panel_modes.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp
    ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/StepTracker.cpp
    ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp
    ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp)
target_include_directories(panel_modes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(panel_modes_test)
# The card is present in these tests: all 64 factory phrases, as the card files load them (F04b).
target_compile_definitions(panel_modes_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(panel_modes_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME panel_modes COMMAND panel_modes_test)

# The golden-image gate: every screen state of tests/app/ScreenStates.h against the reference pictures committed in tests/app/golden (see test_screens_golden.cpp:
# DBOY_UPDATE_GOLDEN=1 tests/build/screens_golden_test rewrites them). The extractions out of app::Ui must keep it green with no change to the references.
add_executable(screens_golden_test app/test_screens_golden.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Ui.cpp ../firmware/src/app/UiMidi.cpp ../firmware/src/app/Print.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/modes/StepTracker.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Screen.cpp ../firmware/src/gfx/Splash.cpp ../firmware/src/gfx/SplashArt.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/DemoSet.cpp ../firmware/src/views/WorldView.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
target_include_directories(screens_golden_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(screens_golden_test)
target_compile_definitions(screens_golden_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app/golden")
target_compile_options(screens_golden_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME screens_golden COMMAND screens_golden_test)

# board/Lcd.cpp's presenter on a fake bus (tests/board): the tiles it sends against the plain presenter's, for every screen state, animations, the
# forced full resends, frames over several passes and random display lists. Prints the host time per frame.
add_executable(lcd_test board/test_lcd.cpp board/FakeLcdBus.cpp ../firmware/src/board/Lcd.cpp
    $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(lcd_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(lcd_test PRIVATE DBOY_LCD_FAKE_BUS=1)
target_compile_options(lcd_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME lcd COMMAND lcd_test)

# World backdrops (gfx/Backdrop.h, V01): bit-identical to the visual package's PNGs, a moving mark over one sends only the tiles it changed,
# damaged files refused; prints the SDRAM a full shelf takes (the slice report). The bake tool's refusals: bake_backdrop_rules, below.
add_executable(backdrop_test board/test_backdrop.cpp board/FakeLcdBus.cpp ../firmware/src/board/Lcd.cpp
    ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/Canvas.cpp)
target_include_directories(backdrop_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(backdrop_test PRIVATE DBOY_LCD_FAKE_BUS=1 DBOY_BACKDROP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/board/backdrops")
target_compile_options(backdrop_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME backdrop COMMAND backdrop_test)

# The panel map (app/modes/Views.h): one key one page, the arrows' faces, every key driven through a Ui; docs/SCREENS.md is generated from it and diffed here
# (DBOY_UPDATE_GOLDEN=1 tests/build/views_test rewrites it).
add_executable(views_test app/test_views.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(views_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(views_test)
target_compile_definitions(views_test PRIVATE DBOY_SCREENS_DOC="${CMAKE_CURRENT_SOURCE_DIR}/../docs/SCREENS.md")
target_compile_options(views_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME views COMMAND views_test)

# Every knob a player can reach (control clarity audit 2026-12-21): docs/CONTROLS.md is generated from the cells the screen draws and diffed here;
# a knob with no label, or greyed without saying why, may only be one listed in app/golden/controls_blank.txt, which may only shrink.
add_executable(controls_test app/test_controls.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(controls_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(controls_test)
target_compile_definitions(controls_test PRIVATE DBOY_CONTROLS_DOC="${CMAKE_CURRENT_SOURCE_DIR}/../docs/CONTROLS.md"
    DBOY_CONTROLS_LIST="${CMAKE_CURRENT_SOURCE_DIR}/app/golden/controls_blank.txt")
target_compile_options(controls_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME controls COMMAND controls_test)

# The LED rules (app/LedRules.h, design L18): the lane keys on a real Ui as each page and held key asks, the bar clock and the peak bar.
add_executable(leds_test app/test_leds.cpp ../firmware/src/app/LedRules.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(leds_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(leds_test)
target_compile_options(leds_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME leds COMMAND leds_test)

# The key map (app/KeyMap.h + the panel map, design section 17): docs/KEYMAP.md and the printable docs/keymap.html are generated from them
# and diffed here, so the page cannot go stale (DBOY_UPDATE_GOLDEN=1 tests/build/keymap_test rewrites both).
add_executable(keymap_test app/test_keymap.cpp ../firmware/src/app/modes/Views.cpp)
target_include_directories(keymap_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(keymap_test PRIVATE DBOY_KEYMAP_DOC="${CMAKE_CURRENT_SOURCE_DIR}/../docs/KEYMAP.md"
    DBOY_KEYMAP_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/../docs/keymap.html")
target_compile_options(keymap_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
with_engines(keymap_test)
add_test(NAME keymap COMMAND keymap_test)

# Screen budgets: tiles changed per frame while playing, per view, against docs/LEDGER.md "Screens" (test_screen_budget.cpp).
add_executable(screen_budget_test app/test_screen_budget.cpp board/FakeLcdBus.cpp ../firmware/src/board/Lcd.cpp
    ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(screen_budget_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(screen_budget_test)
target_compile_definitions(screen_budget_test PRIVATE DBOY_LCD_FAKE_BUS=1 DBOY_LEDGER="${CMAKE_CURRENT_SOURCE_DIR}/../docs/LEDGER.md")
target_compile_options(screen_budget_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME screen_budget COMMAND screen_budget_test)

# The whole instrument on the host: the CATHODE fork with the firmware's optimizations and 8-voice pool, in double (clang cannot build the
# float variant; bench/ checks float with GCC), the sampler, the sequencer. render_song plays a project into a WAV file.
file(GLOB FW_DSP_SRCS CONFIGURE_DEPENDS "${FORK_DSP}/src/*.cpp")
file(GLOB_RECURSE FW_DSP_PLAITS CONFIGURE_DEPENDS "${FORK_DSP}/thirdparty/plaits/*.cc")
add_library(fw_dsp STATIC ${FW_DSP_SRCS} ${FW_DSP_PLAITS})
target_link_libraries(fw_dsp PUBLIC fw_dsp_config)
set_source_files_properties(${FW_DSP_PLAITS} PROPERTIES COMPILE_OPTIONS -w)

add_executable(render_song app/render_song.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Ui.cpp ../firmware/src/app/UiMidi.cpp ../firmware/src/app/Print.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/modes/StepTracker.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/MidiExport.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/audio/PatchMap.cpp ../firmware/src/audio/WaveStore.cpp ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxRepeat.cpp)
target_include_directories(render_song PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(render_song PRIVATE fw_dsp)
target_compile_options(render_song PRIVATE -Wall -Wextra -Wno-unused-parameter)
# The plain build says on every run that it is not the board's voice (AGENTS house style: audio for ears comes from the board's voice).
add_test(NAME render_song_warns COMMAND render_song ${CMAKE_CURRENT_BINARY_DIR}/render_song_warns.wav 0.1)
set_tests_properties(render_song_warns PROPERTIES PASS_REGULAR_EXPRESSION "NOT the board's voice")
# Feel test 10's dynamic half (D04): the demo set's STAB brightens with Sandpile TENSION. Listens run only on the lean voice, so it builds as the
# board does (DBOY_LEAN), from render_song's sources.
get_target_property(_render_srcs render_song SOURCES)
list(REMOVE_ITEM _render_srcs app/render_song.cpp)
add_executable(demo_listen_test app/test_demo_listen.cpp ${_render_srcs} ../firmware/src/app/DemoSet.cpp ../firmware/src/lean/LeanPart.cpp
    ../firmware/src/audio/EngineLanes.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/lean/LeanEngine.cpp ../firmware/src/gfx/Screen.cpp
    ../firmware/src/views/WorldView.cpp ../firmware/src/gfx/Backdrop.cpp)
target_include_directories(demo_listen_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(demo_listen_test PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1)
target_link_libraries(demo_listen_test PRIVATE fw_dsp)
target_compile_options(demo_listen_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME demo_listen COMMAND demo_listen_test)
# ... as the board plays it (the lean voice and the C3 host's engine rows: DRUM, METAL, FM, MODAL, STRING, PRISM). The plain build plays an engine
# row as CATHODE's default patch, so listening renders of kits and Starters come from this one.
add_executable(render_song_lean $<TARGET_PROPERTY:render_song,SOURCES> ../firmware/src/lean/LeanPart.cpp ../firmware/src/audio/EngineLanes.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/lean/LeanEngine.cpp)
target_include_directories(render_song_lean PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(render_song_lean PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
target_link_libraries(render_song_lean PRIVATE fw_dsp)
target_compile_options(render_song_lean PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The lean voice (firmware/src/lean, docs/LEAN_VOICE.md) on the host: a library preset through lean::Part, timed per voice-sample, written as a WAV.
add_executable(lean_bench lean/lean_bench.cpp ../firmware/src/lean/LeanPart.cpp ../firmware/src/audio/PatchMap.cpp
    ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES})
target_include_directories(lean_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(lean_bench PRIVATE fw_dsp)
target_compile_options(lean_bench PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The shared synth voice pool (lean::VoicePool, S03 #130): a part sounds the same sharing it; the steal order when it is empty.
add_executable(voice_pool_test lean/test_voice_pool.cpp ../firmware/src/lean/LeanPart.cpp ../firmware/src/audio/PatchMap.cpp
    ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES})
target_include_directories(voice_pool_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(voice_pool_test PRIVATE fw_dsp)
target_compile_options(voice_pool_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME voice_pool COMMAND voice_pool_test)

# The CATHODE engine row (firmware/src/lean/LeanEngine.cpp, X04 #138): the lean voice through C3, bit for bit lean::Part's in sixteens.
add_executable(cathode_row_test lean/test_cathode_row.cpp ../firmware/src/lean/LeanPart.cpp ../firmware/src/lean/LeanEngine.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/audio/PatchMap.cpp
    ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES})
target_include_directories(cathode_row_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(cathode_row_test PRIVATE fw_dsp)
target_compile_definitions(cathode_row_test PRIVATE DBOY_COST_LEAN=1)
target_compile_options(cathode_row_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cathode_row COMMAND cathode_row_test)

add_executable(fastmath_check lean/fastmath_check.cpp)
target_include_directories(fastmath_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(fastmath_check PRIVATE fw_dsp)
target_compile_options(fastmath_check PRIVATE -Wall -Wextra)
add_test(NAME lean_fastmath COMMAND fastmath_check)

# The CATHODE -> PRISM translator and its grade (#366, N-C3): offline, not a test (tools/prism_translate.cpp says how to run it).
add_executable(prism_translate ../tools/prism_translate.cpp ../firmware/src/app/DemoSet.cpp ../firmware/src/lean/LeanPart.cpp ../firmware/src/lean/LeanEngine.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/audio/PatchMap.cpp
    ../firmware/src/audio/WaveStore.cpp ../firmware/src/audio/WaveBanks.cpp ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ${FW_ENGINES})
target_include_directories(prism_translate PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(prism_translate PRIVATE fw_dsp)
target_compile_definitions(prism_translate PRIVATE DBOY_COST_LEAN=1 DBOY_WTP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../content/data/wtp" DBOY_BANKS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../content/data/banks/BANKS.NPK")
target_compile_options(prism_translate PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_executable(wt_pyramid ../tools/wt_pyramid.cpp)
target_link_libraries(wt_pyramid PRIVATE fw_dsp)
target_compile_options(wt_pyramid PRIVATE -Wall -Wextra)

# PRISM's card banks (N-C5): the baker (tools/bake_banks.cpp; check_all.sh makes content/data/banks/BANKS.NPK) and the pack reader + store
add_executable(bake_banks ../tools/bake_banks.cpp)
target_include_directories(bake_banks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(bake_banks PRIVATE -Wall -Wextra)
add_executable(wave_banks_test audio/test_wave_banks.cpp ../firmware/src/audio/WaveBanks.cpp)
target_include_directories(wave_banks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(wave_banks_test PRIVATE -Wall -Wextra)
add_test(NAME wave_banks COMMAND wave_banks_test)
set(_wt_dir ${CMAKE_CURRENT_SOURCE_DIR}/../content/data/wavetables)
add_test(NAME wave_banks_bake COMMAND bake_banks ${_wt_dir} ${CMAKE_CURRENT_BINARY_DIR}/banks_small.npk 0 1 37 77 135 196)   # a bank from each category
set_tests_properties(wave_banks_bake PROPERTIES FIXTURES_SETUP banks_small)
add_test(NAME wave_banks_baked COMMAND wave_banks_test ${CMAKE_CURRENT_BINARY_DIR}/banks_small.npk ${_wt_dir})
set_tests_properties(wave_banks_baked PROPERTIES FIXTURES_REQUIRED banks_small)

add_executable(audio_test app/test_audio.cpp ../firmware/src/audio/Recorder.cpp ../firmware/src/audio/SongExport.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Ui.cpp ../firmware/src/app/UiMidi.cpp ../firmware/src/app/Print.cpp ../firmware/src/app/Panel.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/modes/StepTracker.cpp ../firmware/src/app/modes/StepMode.cpp ../firmware/src/app/modes/SoundMode.cpp ../firmware/src/app/modes/MixerMode.cpp ../firmware/src/app/modes/PlayMode.cpp ../firmware/src/app/modes/ProjectMode.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/modes/BrowseMode.cpp ../firmware/src/app/modes/SaveMode.cpp ../firmware/src/app/modes/FxMode.cpp ../firmware/src/app/modes/HarmonyMode.cpp ../firmware/src/app/modes/RecordMode.cpp ../firmware/src/app/modes/WorldMode.cpp ../firmware/src/app/modes/ListenMode.cpp ../firmware/src/app/modes/SourceMode.cpp ../firmware/src/app/FactoryPhrases.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/MidiExport.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/audio/PatchMap.cpp ../firmware/src/audio/WaveStore.cpp ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxRepeat.cpp)
target_include_directories(audio_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(audio_test PRIVATE fw_dsp)
target_compile_options(audio_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME audio COMMAND audio_test)
add_executable(audio_test_lean $<TARGET_PROPERTY:audio_test,SOURCES> ../firmware/src/lean/LeanPart.cpp ../firmware/src/audio/EngineLanes.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/lean/LeanEngine.cpp)
target_include_directories(audio_test_lean PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(audio_test_lean PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
target_link_libraries(audio_test_lean PRIVATE fw_dsp)
target_compile_options(audio_test_lean PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME audio_lean COMMAND audio_test_lean)

# The preset library on the card: the file format, the index, the lazy loading (firmware/src/app/PresetFile.h, Params.cpp).

add_executable(preset_test app/test_presets.cpp ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ${FW_ENGINES})
target_include_directories(preset_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(preset_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME preset COMMAND preset_test)
# Role scroll's sounds held ready (firmware/src/app/HotSet.h): ALTS.TXT read, and the hot set built from the factory engine presets for a kit.
add_executable(hot_set_test app/test_hot_set.cpp ../firmware/src/app/HotSet.cpp ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES})
target_include_directories(hot_set_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(hot_set_test PRIVATE DBOY_ENGINE_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/../content/engines" DBOY_KIT_ALTS="${CMAKE_CURRENT_SOURCE_DIR}/../content/kits/ALTS.TXT")
target_compile_options(hot_set_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME hot_set COMMAND hot_set_test)
add_test(NAME sound_ids COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/sound_ids.sh)   # S02: nothing outside the model and file code is keyed by kParts
add_test(NAME knob_names COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/knob_names.sh)   # control clarity: knobs are named by label, never numbered (ceiling only goes down)
add_test(NAME toasts COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/toasts.sh)   # design 11.5: every toast is a row of app/Toasts.h (4 words, 24 characters)
# web/www/web-state.js: the page's reading of wb_state, made from web/src/WebState.def (tools/gen_web_state.cpp; check_all.sh checks it)
add_executable(web_state ../tools/gen_web_state.cpp)
target_include_directories(web_state PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/../web/src)
target_compile_options(web_state PRIVATE -Wall -Wextra -Wno-unused-parameter)


# The audio render goldens (tests/audio/test_audio_golden.cpp): the factory projects, the sampler, each effect, library presets through the
# lean voice and bench/render_ref's CATHODE patches, in the firmware's audio configuration. Two builds of the same scenes:
#   audio_golden     the DSP, lean and fx sources built again with -ffp-contract=off, so no inlining context can change the arithmetic:
#                    gated bit for bit (tests/audio/golden). A behaviour-preserving change leaves it identical. Host x86-64 and one glibc only.
#   audio_golden_fw  the production flags (contraction on, as the board): a 60 dB sanity gate that prints every scene that moved
#                    (tests/audio/golden/fw).
# Only these targets get -ffp-contract=off: the screen goldens and the fastmath limits assume FMA contraction. DBOY_UPDATE_GOLDEN=1 rewrites
# the goldens (and needs a line in docs/CHANGE_MANIFEST.md).
set(AUDIO_GOLDEN_SRCS audio/test_audio_golden.cpp ${_engine_srcs} ../firmware/src/lean/LeanPart.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryProjects.cpp ../firmware/src/app/Starters.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/app/CostBridge.cpp
    ../firmware/src/app/Sequencer.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/MidiExport.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp
    ../firmware/src/audio/PatchMap.cpp ../firmware/src/audio/WaveStore.cpp ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp ../firmware/src/audio/EngineLanes.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/lean/LeanEngine.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxRepeat.cpp)
add_library(fw_dsp_exact STATIC ${FW_DSP_SRCS} ${FW_DSP_PLAITS})
target_link_libraries(fw_dsp_exact PUBLIC fw_dsp_config)
target_compile_options(fw_dsp_exact PRIVATE -ffp-contract=off)
foreach(_g audio_golden audio_golden_fw)
    add_executable(${_g}_test ${AUDIO_GOLDEN_SRCS})
    target_include_directories(${_g}_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
    target_compile_definitions(${_g}_test PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
    target_compile_options(${_g}_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME ${_g} COMMAND ${_g}_test)
endforeach()
target_compile_definitions(audio_golden_test PRIVATE DBOY_AUDIO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/audio/golden" DBOY_AUDIO_GOLDEN_TOL="exact")
target_compile_options(audio_golden_test PRIVATE -ffp-contract=off)
target_link_libraries(audio_golden_test PRIVATE fw_dsp_exact)
target_compile_definitions(audio_golden_fw_test PRIVATE DBOY_AUDIO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/audio/golden/fw" DBOY_AUDIO_GOLDEN_TOL="60")
target_link_libraries(audio_golden_fw_test PRIVATE fw_dsp)
# The exact tier for engines and COLOUR (tests/engines/exact_engines.cpp, audit A1-F2): the engine sources built again with -ffp-contract=off
# and -O2 whatever the build type, hashed bit for bit (tests/engines/golden/exact.txt). Host x86-64 and one g++/glibc only, as audio_golden;
# the toleranced WAV goldens (engines_test_drum) stay the cross-target gate.
add_executable(engine_exact_test engines/exact_engines.cpp ${_engine_srcs})
target_include_directories(engine_exact_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engines ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(engine_exact_test PRIVATE -O2 -ffp-contract=off -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(engine_exact_test PRIVATE fw_dsp_exact)
add_test(NAME engine_exact COMMAND engine_exact_test)
# The factory presets' bench (C08 #336): tools/engine_presets.py reads the engines through it (dump) and renders its lints with it. Not a test.
add_executable(preset_lab engines/preset_lab.cpp ${_engine_srcs})
target_include_directories(preset_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engines ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(preset_lab PRIVATE fw_dsp_config)

# What the real content asks of the shared voice pools (S03 #130): every factory project, DEMO V0 and the stress project, 32 bars each; fails on a steal.
set(_pool_srcs ${AUDIO_GOLDEN_SRCS})
list(REMOVE_ITEM _pool_srcs audio/test_audio_golden.cpp)
add_executable(pool_peaks_test audio/test_pool_peaks.cpp ${_pool_srcs})
target_include_directories(pool_peaks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(pool_peaks_test PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
target_compile_options(pool_peaks_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(pool_peaks_test PRIVATE fw_dsp)
add_test(NAME pool_peaks COMMAND pool_peaks_test)

# The shared pool's steal order and the governor's tail rung (audio/VoicePool.h, W13 B), on fake clients.
add_executable(steal_rank_test audio/test_steal_rank.cpp)
target_include_directories(steal_rank_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(steal_rank_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(steal_rank_test PRIVATE fw_dsp_config)
add_test(NAME steal_rank COMMAND steal_rank_test)

# The instrument's C3 host (firmware/src/audio/EngineLanes.h, X04 #138): ten lanes on the registered engines, one shared voice pool, COLOUR after.
add_executable(engine_lanes_test audio/test_engine_lanes.cpp ../firmware/src/audio/EngineLanes.cpp ${_engine_srcs})
target_include_directories(engine_lanes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(engine_lanes_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(engine_lanes_test PRIVATE fw_dsp)
add_test(NAME engine_lanes COMMAND engine_lanes_test)

include(kernels.cmake)   # firmware/src/core, worlds, engines: one test per tests/<folder>/test_*.cpp, also built for WASM
# The append-only id check (tests/core/check_ids.py): its rules on built-in cases, then every committed id list held to main's.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# CI's docs rule (tools/ci_changes.py): the ledger and manifest count as host inputs, other docs don't.
add_test(NAME ci_changes_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/ci_changes.py --self-test)
add_test(NAME core_id_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/core/check_ids.py --self-test)
add_test(NAME bake_backdrop_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/bake_backdrop.py --self-test)
add_test(NAME core_id_lists COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/core/check_ids.py ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The key path's lock-free queue and interrupt stamp (firmware/src/board/Input.h), interleaved across two threads; again under the thread sanitizer.
add_executable(input_queue_test board/test_input_queue.cpp)
target_include_directories(input_queue_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(input_queue_test PRIVATE Threads::Threads)
target_compile_options(input_queue_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME input_queue COMMAND input_queue_test)
add_executable(input_queue_test_tsan board/test_input_queue.cpp)
target_include_directories(input_queue_test_tsan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(input_queue_test_tsan PRIVATE Threads::Threads)
target_compile_options(input_queue_test_tsan PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=thread -O1)
target_link_options(input_queue_test_tsan PRIVATE -fsanitize=thread)
add_test(NAME input_queue_tsan COMMAND input_queue_test_tsan)

# The headless play-through: hit-list goldens, the interrupt-race harness, play_run (tests/play/CMakeLists.txt; the WASM side is web/test/play.mjs)
add_subdirectory(play)

# The effects section on the stress scene in the board's effects configuration (tests/fx/fx_cost.cpp): the DSP in float, the cores at half
# rate as DBOY_FX_HALF_RATE builds them, single-precision literals. A cost bench (ns here, instructions under callgrind) and the render a
# cost change is held to: fx_cost_render compares it with tests/fx/golden (60 dB, the "same sound" line of design section 12.3).
set(FX_SRCS ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp
    ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxRepeat.cpp ../firmware/src/engines/Colour.cpp)
set(FX_DSP_SRCS ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/DelayCore.cpp ${FORK_DSP}/src/CompEffect.cpp ${FORK_DSP}/src/GampEffect.cpp
    ${FORK_DSP}/src/Oversampler.cpp ${FORK_DSP}/src/EnvelopeFollower.cpp ${FORK_DSP}/src/Svf.cpp)
add_library(fw_dsp_float STATIC ${FX_DSP_SRCS})
target_include_directories(fw_dsp_float PUBLIC "${FORK_DSP}/include" "${FORK_DSP}/thirdparty/plaits")
target_compile_definitions(fw_dsp_float PUBLIC NEMESIS_DSP_FLOAT=1 NEMESIS_FORK_EXACT=1 NEMESIS_FORK_APPROX=1 NEMESIS_FORK_MAX_VOICES=8 DSP_IS_FORK=1)
target_compile_options(fw_dsp_float PRIVATE -fsingle-precision-constant)
add_executable(fx_cost fx/fx_cost.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)
target_include_directories(fx_cost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_cost PRIVATE FX_HALF_RATE=1 DBOY_FX_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fx/golden")
target_compile_options(fx_cost PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(fx_cost PRIVATE fw_dsp_float)
add_test(NAME fx_render COMMAND fx_cost --check)
add_test(NAME fx_render_pingpong COMMAND fx_cost --check 1)   # the other delay models (fx/FxDelay.h kDelayModels), one golden each
add_test(NAME fx_render_tape COMMAND fx_cost --check 2)
add_test(NAME fx_render_lores COMMAND fx_cost --check 3)
add_test(NAME fx_render_reverse COMMAND fx_cost --check 4)
add_test(NAME fx_render_pitch COMMAND fx_cost --check 5)
add_executable(fx_pitch fx/fx_pitch.cpp ../firmware/src/fx/FxDelay.cpp)   # PITCH: repeats on the grid, one tap at INTERVAL 0
target_include_directories(fx_pitch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(fx_pitch PRIVATE -fsingle-precision-constant)
add_test(NAME fx_pitch COMMAND fx_pitch)
add_executable(fx_models fx/fx_models.cpp)   # the model registries against tests/core/ids
target_include_directories(fx_models PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src "${FORK_DSP}/include")
target_compile_definitions(fx_models PRIVATE DBOY_IDS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/core/ids")
add_test(NAME fx_models COMMAND fx_models)
add_executable(comp_step fx/comp_step.cpp)   # FIREFORK B15: the compressor's stepped gain computer against K = 1, every path
target_compile_options(comp_step PRIVATE -fsingle-precision-constant)
target_link_libraries(comp_step PRIVATE fw_dsp_float)
add_test(NAME comp_step COMMAND comp_step)
add_test(NAME fx_render_plate COMMAND fx_cost --check 0 1)   # the other reverb models (fx/FxReverb.h kReverbModels)
add_test(NAME fx_render_room COMMAND fx_cost --check 0 2)
add_test(NAME fx_render_spring COMMAND fx_cost --check 0 3)
add_test(NAME fx_render_cloud COMMAND fx_cost --check 0 4)
add_executable(fx_freeze fx/fx_freeze.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp)   # FREEZE holds, in every model
target_include_directories(fx_freeze PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_freeze PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_freeze PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_freeze PRIVATE fw_dsp_float)
add_test(NAME fx_freeze COMMAND fx_freeze)
add_executable(fx_switch fx/fx_switch.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # model changes under sound: no click, no stale tail
target_include_directories(fx_switch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_switch PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_switch PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_switch PRIVATE fw_dsp_float)
add_test(NAME fx_switch COMMAND fx_switch)
add_executable(fx_slots fx/fx_slots.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # send slots A/B: routing, swap, ring-out, the chorus column
target_include_directories(fx_slots PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_slots PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_slots PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_slots PRIVATE fw_dsp_float)
add_test(NAME fx_slots COMMAND fx_slots)
add_executable(fx_plate_flat fx/fx_plate_flat.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # FxPlate's flat loop is the masked loop, bit for bit
target_include_directories(fx_plate_flat PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_plate_flat PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_plate_flat PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_plate_flat PRIVATE fw_dsp_float)
add_test(NAME fx_plate_flat COMMAND fx_plate_flat)
add_executable(fx_amp_lite fx/fx_amp_lite.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the amp's LITE voicing: the full model's loudness, and FxAmp's step to it and back
target_include_directories(fx_amp_lite PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_amp_lite PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_amp_lite PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_amp_lite PRIVATE fw_dsp_float)
add_test(NAME fx_amp_lite COMMAND fx_amp_lite)
add_executable(fx_plate_fused fx/fx_plate_flat.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the same, with the arms fused (DBOY_PLATE_FUSE, W9a)
target_include_directories(fx_plate_fused PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_plate_fused PRIVATE FX_HALF_RATE=1 DBOY_PLATE_FUSE=1)
target_compile_options(fx_plate_fused PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_plate_fused PRIVATE fw_dsp_float)
add_test(NAME fx_plate_fused COMMAND fx_plate_fused)
add_executable(fx_duck fx/fx_duck.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # DUCK: the pump's shape, no click, amount 0 untouched
target_include_directories(fx_duck PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_duck PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_duck PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_duck PRIVATE fw_dsp_float)
add_test(NAME fx_duck COMMAND fx_duck)
add_executable(fx_punch fx/fx_punch.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # PUNCH: untouched at the centre, low pass left, high pass right, the knob glides
target_include_directories(fx_punch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_punch PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_punch PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_punch PRIVATE fw_dsp_float)
add_test(NAME fx_punch COMMAND fx_punch)
add_executable(prebuild_test audio/test_prebuild.cpp ${_pool_srcs})
target_include_directories(prebuild_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(prebuild_test PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
target_compile_options(prebuild_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(prebuild_test PRIVATE fw_dsp)
add_test(NAME prebuild COMMAND prebuild_test)

# LISTEN's host half (firmware/src/audio/Listens.h, U05 #160): columns into ModIn::listen[], the modes, and a DRUM lane that listens.
add_executable(listens_test audio/test_listens.cpp ${_pool_srcs} ../firmware/src/app/DemoSet.cpp)
target_include_directories(listens_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(listens_test PRIVATE DBOY_COST_LEAN=1 DBOY_LEAN=1 DBOY_LEAN_DEFAULT=1 DBOY_OLD_ENGINE=0)
target_compile_options(listens_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(listens_test PRIVATE fw_dsp)
add_test(NAME listens COMMAND listens_test)

# Compile each shared firmware source once per set of flags it can see, not once per test binary (CI's host tier was ~1,300
# compiles a run on two cores; a header change missed ccache in every copy). Must stay last: it rewrites the executables defined
# above. A firmware .cpp that several executables list with the same effective flags becomes one object library they all take
# $<TARGET_OBJECTS> from, so every binary links exactly the objects it did before. Effective flags: compile options (warnings
# aside), include directories (tests/ shadows no firmware header), linked libraries (fw_dsp and fw_dsp_config alike), and only the
# definitions whose name the source or a header it includes can read (tests/share_reach.py; a target's DBOY_COST_LEAN does not split
# an engine that never reads it). Proof that this changes no object: the objects compare identical against a build without it
# (PR #314 and its follow-up). Any firmware edit reconfigures (CMAKE_CONFIGURE_DEPENDS), so the reach never goes stale. A target
# whose SOURCES name another's through a generator expression this can't expand keeps its own compiles.
function(share_firmware_objects)
    get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    set(_exes "")
    set(_frozen "")
    foreach(_t ${_targets})
        get_target_property(_type ${_t} TYPE)
        if(_type STREQUAL "EXECUTABLE")
            list(APPEND _exes ${_t})
        endif()
    endforeach()
    # 1. expand $<TARGET_PROPERTY:x,SOURCES> (and its EXCLUDE filter) to x's literal list, before x is rewritten
    foreach(_t ${_exes})
        get_target_property(_srcs ${_t} SOURCES)
        set(_out "")
        foreach(_s ${_srcs})
            if(_s MATCHES "^\\$<TARGET_PROPERTY:([A-Za-z0-9_]+),SOURCES>$")
                get_target_property(_ref ${CMAKE_MATCH_1} SOURCES)
                list(APPEND _out ${_ref})
            elseif(_s MATCHES "^\\$<FILTER:\\$<TARGET_PROPERTY:([A-Za-z0-9_]+),SOURCES>,EXCLUDE,([^>]+)>$")
                get_target_property(_ref ${CMAKE_MATCH_1} SOURCES)
                list(FILTER _ref EXCLUDE REGEX "${CMAKE_MATCH_2}")
                list(APPEND _out ${_ref})
            elseif(_s MATCHES "\\$<")
                list(APPEND _frozen ${_t})
                if(_s MATCHES "TARGET_PROPERTY:([A-Za-z0-9_]+),SOURCES")
                    list(APPEND _frozen ${CMAKE_MATCH_1})
                endif()
                list(APPEND _out ${_s})
            else()
                list(APPEND _out ${_s})
            endif()
        endforeach()
        set(_lit_${_t} "${_out}")
    endforeach()
    # 2. per executable: its definitions, and the rest of the flags that can change an object
    set(_all_macros "")
    set(_all_srcs "")
    set(_all_incs "")
    foreach(_t ${_exes})
        foreach(_p d o i l)
            set(_${_p} "")
        endforeach()
        get_target_property(_d ${_t} COMPILE_DEFINITIONS)
        list(FILTER _d EXCLUDE REGEX "-NOTFOUND$")
        get_target_property(_o ${_t} COMPILE_OPTIONS)
        list(FILTER _o EXCLUDE REGEX "^-W")                                  # warnings don't change the object
        get_target_property(_i ${_t} INCLUDE_DIRECTORIES)
        if(_i)
            list(APPEND _all_incs ${_i})
        endif()
        list(FILTER _i EXCLUDE REGEX "^${CMAKE_CURRENT_SOURCE_DIR}(/|$)")     # tests/ shadows no firmware header
        get_target_property(_l ${_t} LINK_LIBRARIES)
        list(FILTER _l EXCLUDE REGEX "^(fw_dsp|fw_dsp_config|Threads::Threads)$")   # the fork's headers and defines change no object outside it
        foreach(_p d o i l)
            if(NOT _${_p})
                set(_${_p} "")
            endif()
        endforeach()
        set(_defs_${_t} "${_d}")
        set(_rest_${_t} "${_o}|${_i}|${_l}")
        foreach(_x ${_d})
            string(REGEX REPLACE "=.*" "" _x "${_x}")
            list(APPEND _all_macros ${_x})
        endforeach()
        if(NOT _t IN_LIST _frozen)
            foreach(_s ${_lit_${_t}})
                get_filename_component(_a ${_s} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
                if(_a MATCHES "/firmware/src/.*\\.(cpp|c)$")
                    list(APPEND _all_srcs ${_a})
                endif()
            endforeach()
        endif()
    endforeach()
    # which of those definitions each source can read
    list(REMOVE_DUPLICATES _all_macros)
    list(REMOVE_DUPLICATES _all_srcs)
    string(REPLACE ";" "\n" _m "${_all_macros}")
    string(REPLACE ";" "\n" _s "${_all_srcs}")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share_macros.txt "${_m}\n")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share_sources.txt "${_s}\n")
    list(REMOVE_DUPLICATES _all_incs)
    list(FILTER _all_incs EXCLUDE REGEX "^\\$<")   # generator expressions: none today
    string(REPLACE ";" "\n" _inc "${_all_incs}")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share_incdirs.txt "${_inc}\n")
    execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/share_reach.py ${CMAKE_CURRENT_BINARY_DIR}/share_reach.cmake
        ${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_BINARY_DIR}/share_macros.txt ${CMAKE_CURRENT_BINARY_DIR}/share_sources.txt
        ${CMAKE_CURRENT_BINARY_DIR}/share_incdirs.txt RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "tests/share_reach.py failed")
    endif()
    include(${CMAKE_CURRENT_BINARY_DIR}/share_reach.cmake)
    file(GLOB_RECURSE _fw_all CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/*.h ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/dsp/include/*.h)   # an edit can change what reaches what: reconfigure
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_fw_all} ${CMAKE_CURRENT_SOURCE_DIR}/share_reach.py)
    # the key of (executable, source): the definitions that reach the source, and the rest of the executable's flags
    function(_share_key _t _a _outvar)
        string(MAKE_C_IDENTIFIER "${_a}" _sid)
        set(_k "")
        foreach(_x ${_defs_${_t}})
            string(REGEX REPLACE "=.*" "" _n "${_x}")
            if(_n IN_LIST _reach_${_sid})
                list(APPEND _k ${_x})
            endif()
        endforeach()
        string(SHA1 _h "${_k}|${_rest_${_t}}|${_a}")
        string(SUBSTRING ${_h} 0 16 _h)
        set(${_outvar} ${_h} PARENT_SCOPE)
    endfunction()
    # 3. count each (firmware source, key) pair over the executables
    foreach(_t ${_exes})
        if(_t IN_LIST _frozen)
            continue()
        endif()
        foreach(_s ${_lit_${_t}})
            get_filename_component(_a ${_s} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
            if(_a MATCHES "/firmware/src/.*\\.(cpp|c)$")
                _share_key(${_t} ${_a} _id)
                if(NOT DEFINED _n_${_id})
                    set(_n_${_id} 0)
                endif()
                math(EXPR _n_${_id} "${_n_${_id}} + 1")
            endif()
        endforeach()
    endforeach()
    # 4. rewrite: a pair listed twice or more becomes one object library with the first user's flags
    set(_made 0)
    foreach(_t ${_exes})
        if(_t IN_LIST _frozen)
            continue()
        endif()
        set(_out "")
        foreach(_s ${_lit_${_t}})
            get_filename_component(_a ${_s} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
            set(_id none)
            if(_a MATCHES "/firmware/src/.*\\.(cpp|c)$")
                _share_key(${_t} ${_a} _id)
            endif()
            if(_a MATCHES "/firmware/src/.*\\.(cpp|c)$" AND _n_${_id} GREATER 1)
                string(SUBSTRING ${_id} 0 12 _h)
                set(_lib fwobj_${_h})
                if(NOT TARGET ${_lib})
                    add_library(${_lib} OBJECT ${_a})
                    foreach(_p COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES)
                        get_target_property(_v ${_t} ${_p})
                        if(_v)
                            set_property(TARGET ${_lib} PROPERTY ${_p} "${_v}")
                        endif()
                    endforeach()
                    get_target_property(_v ${_t} LINK_LIBRARIES)
                    if(NOT _v)
                        set(_v "")
                    endif()
                    list(FILTER _v EXCLUDE REGEX "^(fw_dsp|fw_dsp_config)$")
                    target_link_libraries(${_lib} PRIVATE fw_dsp_config ${_v})   # usage requirements; the fork's for any user that had them
                    math(EXPR _made "${_made} + 1")
                endif()
                list(APPEND _out $<TARGET_OBJECTS:${_lib}>)
            else()
                list(APPEND _out ${_s})
            endif()
        endforeach()
        set_property(TARGET ${_t} PROPERTY SOURCES "${_out}")
    endforeach()
    message(STATUS "shared firmware objects: ${_made} object libraries")
endfunction()
if(NOT DBOY_NO_SHARE)   # -DDBOY_NO_SHARE=ON: every target compiles its own copy (the baseline the identity proof compares with)
    share_firmware_objects()
endif()
