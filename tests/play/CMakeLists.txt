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
include(${FW}/sources.cmake)
# the app core, the sequencer and the screen: what a play-through runs (no DSP: the hit list is the sequencer's)
file(GLOB FW_ENGINES CONFIGURE_DEPENDS ${FW}/engines/*.cpp)   # the registries the factory builders hand the model (X04)
if(NOT FW_ENGINES_PROPS)   # on its own (the WASM side): the same properties tests/CMakeLists.txt gives the engine sources
    set(FORK_DSP "${FW}/../dsp")
    set(FW_ENGINES_PROPS INCLUDE_DIRECTORIES "${FORK_DSP}/include")   # (the target's fw_dsp_config gives the fork's definitions)
endif()
file(GLOB FW_WORLDS CONFIGURE_DEPENDS ${FW}/worlds/*.cpp)   # the world registry the sequencer runs (W00)
set(PLAY_SRCS ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES} ${FW_LANE_FX_SRCS} ${FW_WORLDS})
set_source_files_properties(${PLAY_SRCS} PROPERTIES ${FW_ENGINES_PROPS})   # all of them: a list of the few that read the fork's headers broke the WASM build six times in a week
add_library(play_core STATIC ${PLAY_SRCS})
target_include_directories(play_core PUBLIC ${FW} ${CMAKE_CURRENT_SOURCE_DIR}/../app)
target_compile_definitions(play_core PUBLIC DBOY_PLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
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
    add_executable(thin_test test_thin.cpp)   # THIN: which hits of a lane rest, whatever plays it
    target_link_libraries(thin_test PRIVATE play_core)
    add_test(NAME thin COMMAND thin_test)
    add_executable(harmony_test test_harmony.cpp)   # harmony on the sequencer (H03): progressions, degrees, voicing, WANDER, STRAY marks
    target_link_libraries(harmony_test PRIVATE play_core)
    add_test(NAME harmony COMMAND harmony_test)
    add_executable(phrases_test test_phrases.cpp)   # phrases on the sequencer (F02): ROTATE, RATE, landing on the bar, Energy thinning
    target_link_libraries(phrases_test PRIVATE play_core)
    add_test(NAME phrases COMMAND phrases_test)
    add_executable(speed_test test_speed.cpp)   # a lane at half or double time, held to the same lane as written
    target_link_libraries(speed_test PRIVATE play_core)
    add_test(NAME speed COMMAND speed_test)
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
    # Replay (M18): lanes a card repeats play their last bars again, tick for tick; mischief, PRINT and PLAY with the card down
    add_executable(replay_test test_replay.cpp)
    target_link_libraries(replay_test PRIVATE play_core)
    add_test(NAME replay COMMAND replay_test)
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
    # the Starters: each deals a valid project whose lanes all sound, at its tempo, inside the voice budget
    add_executable(starters_test test_starters.cpp)
    target_link_libraries(starters_test PRIVATE play_core)
    add_test(NAME starters COMMAND starters_test)
    # Rounds (issue #172): a dealt song is a valid row with every hold let go, and plays with an arc and no dead bar (prints its hits per bar)
    add_executable(round_test test_round.cpp)
    target_link_libraries(round_test PRIVATE play_core)
    add_test(NAME round COMMAND round_test)
    # the race harness under the sanitizers (its own copy of the sources, so the gate above stays at full speed; -O1 costs 20 s of compiling when nothing is cached, and saves 40 s of long_play's run every time)
    set(SAN_FLAGS -Wno-unused-parameter -Wno-maybe-uninitialized -O1 -g1 -fsanitize=address,undefined -fno-sanitize=null,nonnull-attribute,returns-nonnull-attribute -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    if(DBOY_LONG_PLAY)   # tools/long_play.sh: hours of it, so what it plays is compiled to run
        list(TRANSFORM SAN_FLAGS REPLACE "^-O1$" "-O2")
    endif()
    add_library(play_checked OBJECT ${PLAY_SRCS})
    target_include_directories(play_checked PUBLIC ${FW} ${FW}/../dsp/include ${CMAKE_CURRENT_SOURCE_DIR}/../app)
    target_compile_definitions(play_checked PUBLIC DBOY_PLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(play_checked PUBLIC fw_dsp_config)   # (the lanes' effects hold a FxAmp: its size hangs on the fork's settings, #1330)
    target_compile_options(play_checked PUBLIC ${SAN_FLAGS})
    target_link_options(play_checked INTERFACE -fsanitize=address,undefined)
    add_executable(play_race_test test_race.cpp)
    target_link_libraries(play_race_test PRIVATE play_checked)
    add_test(NAME play_race COMMAND play_race_test)
    add_executable(lane_edges_test test_lane_edges.cpp)   # a lane effect's knob to its neighbour and back within two blocks (#1578)
    target_link_libraries(lane_edges_test PRIVATE play_checked)
    add_test(NAME lane_edges COMMAND lane_edges_test)
    add_executable(world_pages_test test_world_pages.cpp)   # every World's picture, from a song's slot and over minutes of playing (#1845, #1847)
    target_link_libraries(world_pages_test PRIVATE play_checked)
    add_test(NAME world_pages COMMAND world_pages_test)
    add_executable(live_page_test test_live_page.cpp)   # LIVE's page over what Folly hears: every knob, a take of mouth sounds, STOP
    target_link_libraries(live_page_test PRIVATE play_checked)
    add_test(NAME live_page COMMAND live_page_test)
    add_executable(tune_page_test test_tune_page.cpp)   # VOICE TUNE's page over the effect itself: a house a note, PLAY off, rest
    target_link_libraries(tune_page_test PRIVATE play_checked)
    add_test(NAME tune_page COMMAND tune_page_test)
    # the whole instrument played at random with the same checks on, sound engine, effects, MIDI, recorder, EXPORT and card with it; tools/long_play.sh plays it for hours
    get_target_property(_sound_srcs audio_test SOURCES)
    list(FILTER _sound_srcs INCLUDE REGEX "firmware/src/(audio|fx)/")
    list(TRANSFORM _sound_srcs REPLACE "^.*/firmware/src" "${FW}")
    list(REMOVE_ITEM _sound_srcs ${FW_LANE_FX_SRCS} ${FW}/audio/Strip.cpp ${FW}/audio/Marks.cpp)   # (play_checked has them)
    add_executable(take_bars_live_test ../app/test_take_bars.cpp ${FW}/audio/KeepLast.cpp ${_sound_srcs})   # take_bars with the dot that keeps what was played last
    target_link_libraries(take_bars_live_test PRIVATE play_checked fw_dsp)
    add_test(NAME take_bars_live COMMAND take_bars_live_test)
    add_executable(rec_page_test test_rec_page.cpp ${FW}/audio/KeepLast.cpp ${_sound_srcs})   # REC's page over a real recorder: what comes in, the dot, a take, every knob, STOP
    target_link_libraries(rec_page_test PRIVATE play_checked fw_dsp)
    add_test(NAME rec_page COMMAND rec_page_test)
    add_executable(long_play_test test_long_play.cpp ${FW}/audio/KeepLast.cpp ${FW}/audio/Hearing.cpp ${_sound_srcs})
    target_link_libraries(long_play_test PRIVATE play_checked fw_dsp)
    add_test(NAME long_play COMMAND long_play_test)
    # a sample tried in the beat: the panel, the card and its driver, the feed and the instrument, with the audio interrupt in the middle of a read
    set(_ff ${FW}/../platform/FatFs)
    add_executable(sample_trial_test ../board/test_sample_trial.cpp ../board/trial/SdModelInterrupted.cpp ${FW}/board/SampleFeed.cpp ${FW}/board/Card.cpp
        ${FW}/storage/CardCheck.cpp ${FW}/audio/WaveBanks.cpp ${FW}/audio/KeepLast.cpp ${FW}/audio/Hearing.cpp ${_sound_srcs}
        ${_ff}/App/fatfs.c ${_ff}/Target/sd_diskio.c ${_ff}/Target/bsp_driver_sd.c ${_ff}/src/ff.c ${_ff}/src/ff_gen_drv.c ${_ff}/src/diskio.c ${_ff}/src/ffunicode.c)
    set_source_files_properties(${_ff}/App/fatfs.c ${_ff}/Target/sd_diskio.c ${_ff}/Target/bsp_driver_sd.c ${_ff}/src/ff.c ${_ff}/src/ff_gen_drv.c ${_ff}/src/diskio.c
        ${_ff}/src/ffunicode.c PROPERTIES COMPILE_OPTIONS -w)
    target_include_directories(sample_trial_test BEFORE PRIVATE ../board/trial ../storage/hal ${_ff}/App ${_ff}/Target ${_ff}/src)
    target_compile_definitions(sample_trial_test PRIVATE SD_DMA_REACHES=sd_model_reaches)
    target_link_libraries(sample_trial_test PRIVATE play_checked fw_dsp)
    add_test(NAME sample_trial COMMAND sample_trial_test)
    # what a player changed reaches the card whatever the samples are doing: the same, with the packing of songs and the power off and on
    add_executable(song_safe_test ../board/test_song_safe.cpp ../board/trial/SdModelInterrupted.cpp ${FW}/board/SampleFeed.cpp ${FW}/board/Card.cpp
        ${FW}/storage/CardCheck.cpp ${FW}/audio/WaveBanks.cpp ${FW}/audio/KeepLast.cpp ${FW}/audio/Hearing.cpp ${_sound_srcs}
        ${_ff}/App/fatfs.c ${_ff}/Target/sd_diskio.c ${_ff}/Target/bsp_driver_sd.c ${_ff}/src/ff.c ${_ff}/src/ff_gen_drv.c ${_ff}/src/diskio.c ${_ff}/src/ffunicode.c)
    target_include_directories(song_safe_test BEFORE PRIVATE ../board/trial ../storage/hal ${_ff}/App ${_ff}/Target ${_ff}/src)
    target_compile_definitions(song_safe_test PRIVATE SD_DMA_REACHES=sd_model_reaches)
    target_link_libraries(song_safe_test PRIVATE play_checked fw_dsp)
    add_test(NAME song_safe COMMAND song_safe_test)
    # another song landing in the middle of a picture or a turn, on every page (#1576)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")   # (POSIX timers)
        add_executable(mid_picture_test test_mid_picture.cpp ${FW}/audio/KeepLast.cpp ${FW}/audio/Hearing.cpp ${_sound_srcs})
        target_link_libraries(mid_picture_test PRIVATE play_checked fw_dsp)
        add_test(NAME mid_picture COMMAND mid_picture_test)
    endif()
endif()
