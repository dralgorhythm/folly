# The headless play-through (PlayRun.h): the hit-list gate, the interrupt-race harness, and play_run, the same runner as a command.
# From tests/CMakeLists.txt (the host), or on its own under Emscripten for the WASM side (web/test/play.mjs):
#   emcmake cmake -S tests/play -B build-play && cmake --build build-play && node web/test/play.mjs build-play/play_run.js
cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_PROJECT_NAME)
    project(dboy_play CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
endif()
get_filename_component(FW "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/src" ABSOLUTE)
# the app core, the sequencer and the screen: what a play-through runs (no DSP: the hit list is the sequencer's)
file(GLOB FW_ENGINES CONFIGURE_DEPENDS ${FW}/engines/*.cpp)   # the registries the factory builders hand the model (X04)
if(NOT FW_ENGINES_PROPS)   # on its own (the WASM side): the same properties tests/CMakeLists.txt gives the engine sources
    set(FORK_DSP "${FW}/../dsp")
    set(FW_ENGINES_PROPS INCLUDE_DIRECTORIES "${FORK_DSP}/include;${FORK_DSP}/thirdparty/plaits"
        COMPILE_DEFINITIONS "NEMESIS_FORK_EXACT=1;NEMESIS_FORK_APPROX=1;NEMESIS_FORK_MAX_VOICES=8;DSP_IS_FORK=1")
endif()
set_source_files_properties(${FW_ENGINES} PROPERTIES ${FW_ENGINES_PROPS})
file(GLOB FW_WORLDS CONFIGURE_DEPENDS ${FW}/worlds/*.cpp)   # the world registry the sequencer runs (W00)
set(PLAY_SRCS ${FW}/app/Model.cpp ${FW}/app/FactoryProjects.cpp ${FW}/app/Starters.cpp ${FW}/app/FactoryKits.cpp ${FW}/app/DemoSet.cpp ${FW_ENGINES} ${FW}/app/Params.cpp ${FW}/app/SampleLib.cpp ${FW}/app/CostBridge.cpp ${FW}/app/Ui.cpp ${FW}/app/Print.cpp
    ${FW}/app/Panel.cpp ${FW}/app/Bindings.cpp ${FW}/app/modes/StepTracker.cpp ${FW}/app/modes/StepMode.cpp ${FW}/app/modes/SoundMode.cpp ${FW}/app/modes/MixerMode.cpp
    ${FW}/app/modes/PlayMode.cpp ${FW}/app/modes/ProjectMode.cpp ${FW}/app/modes/Views.cpp ${FW}/app/modes/BrowseMode.cpp ${FW}/app/modes/SaveMode.cpp
    ${FW}/app/modes/FxMode.cpp ${FW}/app/modes/HarmonyMode.cpp ${FW}/app/modes/RecordMode.cpp ${FW}/app/modes/WorldMode.cpp ${FW}/app/modes/ListenMode.cpp ${FW}/app/modes/SourceMode.cpp ${FW}/app/FactoryPhrases.cpp ${FW}/app/Sequencer.cpp ${FW}/app/Harmony.cpp ${FW}/app/WorldSlots.cpp ${FW_WORLDS} ${FW}/app/MidiExport.cpp ${FW}/app/Slicer.cpp ${FW}/app/Looper.cpp
    ${FW}/app/ProjectFile.cpp ${FW}/app/MidiMap.cpp ${FW}/app/FxParams.cpp ${FW}/app/WaveLib.cpp ${FW}/gfx/Canvas.cpp ${FW}/gfx/Screen.cpp ${FW}/views/WorldView.cpp ${FW}/gfx/Backdrop.cpp ${FW}/gfx/fonts/Fonts.cpp)
add_library(play_core STATIC ${PLAY_SRCS})
target_include_directories(play_core PUBLIC ${FW} ${CMAKE_CURRENT_SOURCE_DIR}/../app)
target_compile_definitions(play_core PUBLIC DBOY_COST_LEAN=1 DBOY_PLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")   # the firmware's cost table, as the board and the web build run
target_compile_options(play_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_executable(play_run play_run.cpp)
target_link_libraries(play_run PRIVATE play_core)
if(EMSCRIPTEN)
    target_link_options(play_run PRIVATE -sNODERAWFS=1 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
else()
    add_executable(play_test test_play.cpp)
    target_link_libraries(play_test PRIVATE play_core)
    add_test(NAME play COMMAND play_test)
    add_executable(world_lanes_test test_world_lanes.cpp)   # worlds driving lanes (W00): properties on the sequencer alone
    target_link_libraries(world_lanes_test PRIVATE play_core)
    add_test(NAME world_lanes COMMAND world_lanes_test)
    add_executable(harmony_test test_harmony.cpp)   # harmony on the sequencer (H03): progressions, degrees, voicing, WANDER, STRAY marks
    target_link_libraries(harmony_test PRIVATE play_core)
    add_test(NAME harmony COMMAND harmony_test)
    add_executable(phrases_test test_phrases.cpp)   # phrases on the sequencer (F02): ROTATE, RATE, landing on the bar, Energy thinning
    target_link_libraries(phrases_test PRIVATE play_core)
    add_test(NAME phrases COMMAND phrases_test)
    add_executable(demo_harmony_test test_demo_harmony.cpp)   # the demo set's progressions (D03): feel test 7's harmony checks
    target_link_libraries(demo_harmony_test PRIVATE play_core)
    add_test(NAME demo_harmony COMMAND demo_harmony_test)
    add_executable(demo_feel_test test_demo_feel.cpp)   # the demo set's feel tests on its own play-through (D04)
    target_link_libraries(demo_feel_test PRIVATE play_core)
    add_test(NAME demo_feel COMMAND demo_feel_test)
    add_executable(steps_test test_steps.cpp)   # the step side (X03b): pass conditions, FOLLOW, a full queue by rank
    target_link_libraries(steps_test PRIVATE play_core)
    add_test(NAME steps COMMAND steps_test)
    # PRINT and the hit ring (issue #169): feel test 5, timing offsets, locks, undo. Prints "feel 5 pass|fail" for the slice report
    add_executable(print_test test_print.cpp)
    target_link_libraries(print_test PRIVATE play_core)
    add_test(NAME print COMMAND print_test)
    # TEMP (issue #167): feel test 3 for PUNCH and GLIDE at the 16th and PUNCH at the bar, shadow worlds. Prints "feel 3 pass|fail"
    add_executable(temp_test test_temp.cpp)
    target_link_libraries(temp_test PRIVATE play_core)
    add_test(NAME temp COMMAND temp_test)
    # a kit swap on the bar (C07b): lands on the line, sounds only, locks and card offsets follow (app/KitSwap.h)
    add_executable(kit_swap_test test_kit_swap.cpp)
    target_link_libraries(kit_swap_test PRIVATE play_core)
    add_test(NAME kit_swap COMMAND kit_swap_test)
    # cards (issue #170): each card kind lands and lifts exactly on the demo set; ramps reach full N bars on; LIFE lifts on the bar line
    add_executable(cards_play_test test_cards.cpp)
    target_link_libraries(cards_play_test PRIVATE play_core)
    add_test(NAME cards_play COMMAND cards_play_test)
    # the twelve Starters (issue #164): each deals a valid project whose lanes all sound, at its tempo, inside the voice budget (design 16 E7)
    add_executable(starters_test test_starters.cpp)
    target_link_libraries(starters_test PRIVATE play_core)
    add_test(NAME starters COMMAND starters_test)
    # the race harness under the sanitizers (its own copy of the sources, so the gate above stays at full speed)
    add_executable(play_race_test test_race.cpp ${PLAY_SRCS})
    target_include_directories(play_race_test PRIVATE ${FW} ${CMAKE_CURRENT_SOURCE_DIR}/../app)
    target_compile_definitions(play_race_test PRIVATE DBOY_COST_LEAN=1 DBOY_PLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_options(play_race_test PRIVATE -Wno-unused-parameter -Wno-maybe-uninitialized -O1 -g -fsanitize=address,undefined -fno-sanitize=null,nonnull-attribute,returns-nonnull-attribute -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(play_race_test PRIVATE -fsanitize=address,undefined)
    add_test(NAME play_race COMMAND play_race_test)
endif()
