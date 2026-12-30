cmake_minimum_required(VERSION 3.20)
project(dboy_host_tests CXX)
include(${CMAKE_CURRENT_SOURCE_DIR}/../firmware/cmake/ccache.cmake)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
string(REPLACE "-DNDEBUG" "" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")   # optimised, and an assert still stops the test

# One rounding for every host program: a*b+c is a multiply and then an add, as in the browser, so no inlining changes a result and the exact
# sound goldens hold on the build every test shares. The board fuses the two (Cortex-M7 VFMA): audio_golden_fused holds that to the same goldens.
# -mfma: the code that asks for a fused step by name has one, as on the board.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    add_compile_options(-mfma)
endif()
add_compile_options(-ffp-contract=off)

# A function and a table a section each, so that a program can be linked without what it cannot reach (card_kit and preset_lab, below)
add_compile_options(-ffunction-sections -fdata-sections)

include(${CMAKE_CURRENT_SOURCE_DIR}/../firmware/cmake/warnings.cmake)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(${DBOY_CLEARED})
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Werror=narrowing>)   # GCC only warns where the browser's compiler stops
endif()

# Hardware-independent firmware code, tested on the host. Run: ctest --test-dir build
enable_testing()

# The DSP fork's headers: for fw_dsp below, and the engines (kernels.cmake), which use its headers only.
set(FORK_DSP ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/dsp)
add_library(fw_dsp_config INTERFACE)
target_include_directories(fw_dsp_config INTERFACE "${FORK_DSP}/include" ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)   # src: core/Cold.h

# Under emcmake: only the kernel folders, the same sources and goldens as the host, run by ctest under node (the toolchain's emulator).
# CI's web job runs this: a world's hit list or an engine's render that differs from the host's goldens fails there.
#   emcmake cmake -S tests -B build-kernels && cmake --build build-kernels && ctest --test-dir build-kernels --output-on-failure
include(${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/sources.cmake)   # FW_MODEL_SRCS, FW_APP_SRCS, FW_GFX_SRCS, FW_LANE_FX_SRCS
if(EMSCRIPTEN)
    include(kernels.cmake)
    return()
endif()

# The engine registry and its rows (and what they draw with): the factory builders hand the model engines::paramsOf (X04's flip); the UI targets link them too (X05)
file(GLOB _engine_srcs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/Canvas.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/fonts/Fonts.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/FontBits.cpp)
list(APPEND _engine_srcs ${FW_LANE_FX_SRCS})
# a UI target builds a factory project, so it links the registry and the DSP the engines draw on
function(with_engines t)
    target_sources(${t} PRIVATE ${_engine_srcs})
    target_link_libraries(${t} PRIVATE fw_dsp)
endfunction()
add_compile_definitions(DBOY_LOCKED_CHECK=1)   # every host test that plays checks the sequencer's skipped lock searches against the pool (Sequencer.h stepRead)
add_compile_definitions(DBOY_PRESET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../content/presets"
    DBOY_PRESET_MORE="${CMAKE_CURRENT_SOURCE_DIR}/../content/presets2:${CMAKE_CURRENT_SOURCE_DIR}/../content/synthwave:${CMAKE_CURRENT_SOURCE_DIR}/../content/techno:${CMAKE_CURRENT_SOURCE_DIR}/../content/synthpop:${CMAKE_CURRENT_SOURCE_DIR}/../content/trance:${CMAKE_CURRENT_SOURCE_DIR}/../content/ebm:${CMAKE_CURRENT_SOURCE_DIR}/../content/downtempo:${CMAKE_CURRENT_SOURCE_DIR}/../content/ambient:${CMAKE_CURRENT_SOURCE_DIR}/../content/voice:${CMAKE_CURRENT_SOURCE_DIR}/../content/prism")   # the library the tests load: content/presets and the folders the card is also given (tests/app/PresetHost.h)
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
set(FW_ENGINES_PROPS INCLUDE_DIRECTORIES "${FORK_DSP}/include")
set_source_files_properties(${FW_ENGINES} ${FW_LANE_FX_SRCS} PROPERTIES ${FW_ENGINES_PROPS})
# ... and the world registry, which the sequencer runs (W00): every target that lists the engines gets it, faces and the Canvas they draw on included
file(GLOB FW_WORLDS CONFIGURE_DEPENDS ${FW}/worlds/*.cpp)
list(APPEND FW_ENGINES ${FW_LANE_FX_SRCS} ${FW_WORLDS} ${FW}/gfx/Canvas.cpp ${FW}/gfx/fonts/Fonts.cpp ${FW}/gfx/FontBits.cpp)
add_executable(storage_test ${FW}/audio/Strip.cpp storage/test_storage.cpp storage/test_card.cpp storage/SdModel.cpp ${FW}/storage/CardCheck.cpp ${FW}/board/Card.cpp ${FW}/board/CardSoak.cpp ${FW}/board/CardTimes.cpp ${FW}/board/Session.cpp ${FW}/app/HotSet.cpp ${FW}/app/SampleCache.cpp ${FW}/gfx/Backdrop.cpp ${FW_MODEL_SRCS} ${FW_ENGINES} ${FW}/app/ProjectFile.cpp
    ${FW}/app/MidiMap.cpp ${FW}/app/MidiPhrase.cpp ${FW}/app/Workroom.cpp ${FF}/App/fatfs.c ${FF}/Target/sd_diskio.c ${FF}/Target/bsp_driver_sd.c
    ${FF}/src/ff.c ${FF}/src/ff_gen_drv.c ${FF}/src/diskio.c ${FF}/src/ffunicode.c)
target_include_directories(storage_test PRIVATE storage storage/hal ${FW} ${FF}/App ${FF}/Target ${FF}/src)
target_compile_definitions(storage_test PRIVATE DBOY_BOARD_SESSION=1 DBOY_TEST_CARDS DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures" SD_DMA_REACHES=sd_model_reaches DBOY_BACKDROP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/board/backdrops"
    DBOY_ENGINE_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/../content/engines" DBOY_KIT_ALTS="${CMAKE_CURRENT_SOURCE_DIR}/../content/kits/ALTS.TXT")
set_source_files_properties(${FF}/App/fatfs.c ${FF}/Target/sd_diskio.c ${FF}/Target/bsp_driver_sd.c ${FF}/src/ff.c ${FF}/src/ff_gen_drv.c ${FF}/src/diskio.c
    ${FF}/src/ffunicode.c PROPERTIES COMPILE_OPTIONS -w)
add_test(NAME storage COMMAND storage_test)
add_test(NAME storage_saves COMMAND storage_test saves)

add_executable(cost_test cost/test_cost.cpp)
target_include_directories(cost_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(cost_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cost COMMAND cost_test)


# The panel's app core (firmware/src/app): UI state machine, sequencer, project file. A port of the mockup's test suite.
add_executable(app_test app/test_app.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(app_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(app_test)
target_compile_options(app_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME app COMMAND app_test)
# the song row's player
add_executable(move_test app/test_move.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})   # MOVE: a song's part up or down the scale
target_include_directories(move_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(move_test)
add_test(NAME move COMMAND move_test)
add_executable(song_test app/test_song.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(song_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(song_test)
target_compile_options(song_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME song COMMAND song_test)
# a sound knob turned while a song or a kit lands: the landing at every instruction of the turn
add_executable(knob_landing_test app/test_knob_landing.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(knob_landing_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(knob_landing_test)
target_compile_options(knob_landing_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME knob_landing COMMAND knob_landing_test)
# a song chosen while another plays (W35)
add_executable(song_change_test app/test_song_change.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(song_change_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(song_change_test)
target_compile_definitions(song_change_test PRIVATE DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures")
target_compile_options(song_change_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME song_change COMMAND song_change_test)
add_executable(song_names_test app/test_song_names.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(song_names_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(song_names_test)
target_compile_options(song_names_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME song_names COMMAND song_names_test)
# the demo by itself, and the player's song back
add_executable(show_test app/test_show.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(show_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(show_test)
target_compile_options(show_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME show COMMAND show_test)
add_executable(take_test app/test_take.cpp app/test_take_play.cpp app/test_round_live.cpp app/test_keep.cpp app/test_take_sampler.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(take_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(take_test)
target_compile_options(take_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME take COMMAND take_test)
add_executable(play_keys_test app/test_play_keys.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(play_keys_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(play_keys_test)
target_compile_options(play_keys_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME play_keys COMMAND play_keys_test)
add_executable(row_edit_test app/test_row_edit.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(row_edit_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(row_edit_test)
target_compile_options(row_edit_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME row_edit COMMAND row_edit_test)
# the next part of a song, made from one Ground (NEXT PART)
add_executable(next_part_test app/test_next_part.cpp ${FW}/app/NextPart.cpp ${FW}/app/Print.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(next_part_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(next_part_test)
target_compile_options(next_part_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME next_part COMMAND next_part_test)

# The firmware's screen drawn on the host (PPM files), to compare with the mockup's reference shots.
add_executable(render_screens app/render_screens.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(render_screens PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(render_screens)
target_compile_options(render_screens PRIVATE -Wall -Wextra -Wno-unused-parameter)
# the same with the phrases a release holds: the pictures of the manual (web/tools/make_manual_page.py --shots, make_splash.py)
add_executable(render_shots $<TARGET_PROPERTY:render_screens,SOURCES>)
target_include_directories(render_shots PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(render_shots)
target_compile_definitions(render_screens PRIVATE DBOY_ALL_PHRASES=1)   # the same phrase set as screens_golden_test, so its pictures match the goldens
target_compile_options(render_shots PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The toast and the lane flash (firmware/src/app/ToastCenter.h), split out of app::Ui: header only, host timing unit tests.
add_executable(toast_center_test app/test_toast_center.cpp ${FW}/app/Toasts.cpp)
target_include_directories(toast_center_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(toast_center_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME toast_center COMMAND toast_center_test)

# DEMO V0, the factory project the scripted play-through runs on until the cutover (tests/demo/, issue #175): its arc, FILL and determinism, on the
# sequencer alone (no audio, a few milliseconds).
add_executable(demo_v0_test demo/test_demo_v0.cpp ../firmware/src/app/Sequencer.cpp ../firmware/src/app/SequencerRide.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(demo_v0_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(demo_v0_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME demo_v0 COMMAND demo_v0_test)

add_executable(energy_test app/test_energy.cpp)
target_include_directories(energy_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(energy_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME energy COMMAND energy_test)

# The undo journal (firmware/src/app/UndoJournal.h): header only, no model
add_executable(undo_journal_test app/test_undo_journal.cpp)
target_include_directories(undo_journal_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(undo_journal_test PRIVATE -Wall -Wextra)
add_test(NAME undo_journal COMMAND undo_journal_test)

# The lane / pattern / song clipboard (firmware/src/app/Clipboard.h), split out of app::Ui: header only, a host unit test of its storage.
add_executable(clipboard_test app/test_clipboard.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(clipboard_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(clipboard_test)
target_compile_options(clipboard_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME clipboard COMMAND clipboard_test)

# The REC screen's session (firmware/src/app/RecordSession.h) and the song export's (ExportSession.h), split out of app::Ui: header only, host unit
# tests against a fake Services.
add_executable(record_session_test app/test_record_session.cpp ${FW}/app/Toasts.cpp ${FW}/app/PanelSessions.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(record_session_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(record_session_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME record_session COMMAND record_session_test)

add_executable(export_session_test app/test_export_session.cpp ${FW}/app/Toasts.cpp ${FW}/app/PanelSessions.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(export_session_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(export_session_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME export_session COMMAND export_session_test)

# The sample knobs' folder -> sample pick subsystem (firmware/src/app/SampleBrowser.h), split out of app::Ui: header only, a host unit test against a fake Services.
add_executable(sample_browser_test app/test_sample_browser.cpp ${FW}/app/Toasts.cpp ${FW}/app/PanelSessions.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(sample_browser_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(sample_browser_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME sample_browser COMMAND sample_browser_test)

# The field-binding descriptor table (firmware/src/app/Binding.h, Bindings.cpp): a host unit test driving every row's load / clamp-edit.
add_executable(bindings_test app/test_bindings.cpp ../firmware/src/app/Bindings.cpp ../firmware/src/app/StepNote.cpp ../firmware/src/app/LaneNotes.cpp ${FW_MODEL_SRCS} ${FW_ENGINES} ../firmware/src/app/MidiMap.cpp)
target_include_directories(bindings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(bindings_test)
target_compile_options(bindings_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME bindings COMMAND bindings_test)

# The parameter-id registry (firmware/src/app/ParamIds.h): every row in the committed id list (tests/core/ids/params.ids), every knob has one id.
add_executable(param_ids_test app/test_param_ids.cpp ${FW_ENGINES} ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/SampleLib.cpp)
target_include_directories(param_ids_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(param_ids_test PRIVATE DBOY_PARAM_IDS="${CMAKE_CURRENT_SOURCE_DIR}/core/ids/params.ids")
target_compile_options(param_ids_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME param_ids COMMAND param_ids_test)

# The role table (firmware/src/app/Roles.h): header only, held to tests/core/ids/roles.ids.
add_executable(roles_test app/test_roles.cpp)
target_include_directories(roles_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(roles_test PRIVATE DBOY_ROLE_IDS="${CMAKE_CURRENT_SOURCE_DIR}/core/ids/roles.ids")
target_compile_options(roles_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME roles COMMAND roles_test)

# The SD card's slot cache (firmware/src/app/CardSlots.h), split out of app::Ui: header only, a host unit test against a fake Services.
add_executable(card_slots_test app/test_card_slots.cpp ${FW_MODEL_SRCS} ${FW_ENGINES})
target_include_directories(card_slots_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(card_slots_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME card_slots COMMAND card_slots_test)

# The song model (firmware/src/app/Model.h): sanitize's properties and the lock pool. COLOUR's table is the one
# real registry row it reads; the rest is a fake engine (the registries link only for the factory builders, X04).
add_executable(model_v10_test app/test_model_v10.cpp ${FW_MODEL_SRCS}
    ${FW_ENGINES})
target_include_directories(model_v10_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(model_v10_test PRIVATE fw_dsp_config)
target_compile_options(model_v10_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME model_v10 COMMAND model_v10_test)

# Cards on the table (firmware/src/app/Cards.h, P05 #170): each kind lands and lifts exactly, covering, ramps, LIFE; the deck table it bakes.
add_executable(cards_test app/test_cards.cpp ${FW_MODEL_SRCS}
    ${FW_ENGINES})
target_include_directories(cards_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(cards_test PRIVATE fw_dsp_config)
target_compile_options(cards_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME cards COMMAND cards_test)

# NMPJ, the project file (firmware/src/app/ProjectFile.*) on the real registries, and its loader fuzzer: a
# deterministic mutation run sized for CI, under the address and undefined-behaviour sanitizers (tests/fuzz/fuzz_project.cpp; DBOY_FUZZ_ITERS).
file(GLOB _v10_file_engines CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp)
set(_v10_file_srcs ../firmware/src/app/ProjectFile.cpp ${FW_MODEL_SRCS} ${_v10_file_engines} ${FW_LANE_FX_SRCS})
add_executable(project_file_v10_test storage/test_project_file_v10.cpp ../firmware/src/app/Take.cpp ${_v10_file_srcs})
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
target_compile_definitions(project_file_v10_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_PHRASE_CARD="${CMAKE_CURRENT_SOURCE_DIR}/../content/made/phrases")
# A keyboard on MIDI IN sets the chord (M15, app/ChordKeys.h).
add_executable(chord_keys_test app/test_chord_keys.cpp)
target_include_directories(chord_keys_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(chord_keys_test PRIVATE -Wall -Wextra)
add_test(NAME chord_keys COMMAND chord_keys_test)
# The knock (app/Knock.h), a staged option: it waits, and answers what was played back
add_executable(knock_test app/test_knock.cpp ../firmware/src/app/Knock.cpp)
target_include_directories(knock_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(knock_test PRIVATE -Wall -Wextra)
add_test(NAME knock COMMAND knock_test)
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
set(_panel_srcs ${FW_APP_SRCS})
list(FILTER _panel_srcs EXCLUDE REGEX "/(Ui|UiBand|UiFinds|UiKeys|UiKnock|UiMarks|UiMidi|UiMovers|UiShow|LedRules)\\.cpp$")   # the point of this test: the pages work without the Ui
add_executable(panel_modes_test app/test_panel_modes.cpp ${FW}/audio/Marks.cpp ${FW}/audio/Strip.cpp ${_panel_srcs} ${FW_ENGINES})
target_include_directories(panel_modes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(panel_modes_test)
# The card is present in these tests: all 64 factory phrases, as the card files load them (F04b).
target_compile_definitions(panel_modes_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(panel_modes_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME panel_modes COMMAND panel_modes_test)

# The golden-image gate: every screen state of tests/app/ScreenStates.h against the reference pictures committed in tests/app/golden (see test_screens_golden.cpp:
# DBOY_UPDATE_GOLDEN=1 tests/build/screens_golden_test rewrites them). The extractions out of app::Ui must keep it green with no change to the references.
add_executable(screens_golden_test app/test_screens_golden.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES})
target_include_directories(screens_golden_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(screens_golden_test)
target_compile_definitions(screens_golden_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app/golden")
target_compile_options(screens_golden_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
find_package(ZLIB REQUIRED)   # the references are PNG files (app/GreyPng.h)
target_link_libraries(screens_golden_test PRIVATE ZLIB::ZLIB)
add_test(NAME screens_golden COMMAND screens_golden_test)

# The evening shore (app/UiKnock.cpp), the knock's page, a staged option (tests/app/test_knock_page.cpp). Every test of a staged page has all of them on,
# as the build that is tried on the board does: one more copy of the whole panel, not one an option
add_executable(knock_page_test app/test_knock_page.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(knock_page_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(knock_page_test)
target_compile_definitions(knock_page_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_KNOCK_FILE="${CMAKE_CURRENT_SOURCE_DIR}/../content/KNOCK.TXT")
target_compile_options(knock_page_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME knock_page COMMAND knock_page_test)

# What the shore shows once everything is found: it takes both staged options (tests/app/test_porch.cpp)
add_executable(porch_test app/test_porch.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(porch_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(porch_test)
target_compile_definitions(porch_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(porch_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME porch COMMAND porch_test)

# Someone's first song on the panel, and every key once on every page: no slip loses a song (tests/app/test_first_time.cpp)
add_executable(fonts_test app/test_fonts.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(fonts_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(fonts_test)
target_compile_definitions(fonts_test PRIVATE DBOY_ALL_PHRASES=1)
add_test(NAME fonts COMMAND fonts_test)

# Every text on every screen has room round it, whatever its value (tests/app/test_text_fit.cpp)
add_executable(text_fit_test app/test_text_fit.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(text_fit_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(text_fit_test)
target_compile_definitions(text_fit_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(text_fit_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME text_fit COMMAND text_fit_test)

# The footer tells the truth: NEXT against what lands when, REC against where a lane key writes (tests/app/test_footer.cpp)
add_executable(footer_test app/test_footer.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(footer_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(footer_test)
target_compile_definitions(footer_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(footer_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME footer COMMAND footer_test)

add_executable(first_time_test app/test_first_time.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(first_time_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(first_time_test)
target_compile_definitions(first_time_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_MANUAL="${CMAKE_CURRENT_SOURCE_DIR}/../web/manual/manual.md"
    DBOY_MANUAL_OWED="${CMAKE_CURRENT_SOURCE_DIR}/../web/manual/owed.txt"
    DBOY_WEB="${CMAKE_CURRENT_SOURCE_DIR}/../web")
target_compile_options(first_time_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME first_time COMMAND first_time_test)

# FINDS (app/Finds.h), a staged option: what a player tries is noticed once, told after STOP, kept on the card (tests/app/test_finds.cpp)
add_executable(finds_test app/test_finds.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(finds_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(finds_test)
target_compile_definitions(finds_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(finds_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME finds COMMAND finds_test)

# How every knob on every page turns: slow, quick, and with the knob key held (app/KeyFeel.h), and that one a held key can do nothing for stays put
foreach(_t knob_feel knob_still two_hands)
    add_executable(${_t}_test app/test_${_t}.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
    target_include_directories(${_t}_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
    with_engines(${_t}_test)
    target_compile_definitions(${_t}_test PRIVATE DBOY_ALL_PHRASES=1)
    target_compile_options(${_t}_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME ${_t} COMMAND ${_t}_test)
endforeach()

# Someone's first song on the panel, and every key once on every page: no slip loses a song (tests/app/test_key_answers.cpp)
add_executable(key_answers_test app/test_key_answers.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(key_answers_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(key_answers_test)
target_compile_definitions(key_answers_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(key_answers_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME key_answers COMMAND key_answers_test)

# The song must end as it began: cards, TEMP, saves, loads and UNDO, every table card and random sets (tests/app/test_performers.cpp)
add_executable(performers_test app/test_performers.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(performers_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(performers_test)
target_compile_options(performers_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME performers COMMAND performers_test)
# TEMP held, by its key or the pedal, and a kit lands or the Ground changes inside a knob's turn, or a kit as TEMP is let go: the landing at every instruction (tests/app/test_temp_landing.cpp)
add_executable(temp_landing_test app/test_temp_landing.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(temp_landing_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(temp_landing_test)
target_compile_options(temp_landing_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME temp_landing COMMAND temp_landing_test)
set_tests_properties(temp_landing PROPERTIES TIMEOUT 600)   # minutes long, and right
# UNDO covers every change (app/Undo.h): every key and knob on every page, and long random sessions
add_executable(undo_sweep_test app/test_undo_sweep.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(undo_sweep_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(undo_sweep_test)
target_compile_definitions(undo_sweep_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(undo_sweep_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME undo_sweep COMMAND undo_sweep_test)
add_executable(knob_words_test app/test_knob_words.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(knob_words_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(knob_words_test)
target_compile_definitions(knob_words_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(knob_words_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME knob_words COMMAND knob_words_test)
# A song outlives the build that saved it, and SAVE, KEEP, copies between songs, a slot's kit, UNDO and REDO (#1113)
add_executable(song_keeps_test app/test_song_keeps.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(song_keeps_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(song_keeps_test)
target_compile_definitions(song_keeps_test PRIVATE DBOY_ALL_PHRASES=1 DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures")
target_compile_options(song_keeps_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME song_keeps COMMAND song_keeps_test)

# RIDE: a lane reads its steps in a world's order (C2 `ride`; tests/app/test_ride.cpp brings the world)
add_executable(ride_test app/test_ride.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(ride_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(ride_test)
target_compile_definitions(ride_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(ride_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME ride COMMAND ride_test)
# ... and SWITCHYARD, the World they ride, on its page
add_executable(yard_test app/test_yard.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(yard_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(yard_test)
target_compile_definitions(yard_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(yard_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME yard COMMAND yard_test)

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
    ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/FontBits.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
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

# Every engine and World in the registries has all its parts, or a reasoned exception; a failure names the unit and the part.
add_executable(units_test app/test_units.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(units_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(units_test)
target_compile_options(units_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME units COMMAND units_test)

# Every knob a player can reach (control clarity audit 2026-12-21): docs/CONTROLS.md is generated from the cells the screen draws and diffed here;
# a knob with no label, or greyed without saying why, may only be one listed in app/golden/controls_blank.txt, which may only shrink.
add_executable(controls_test app/test_controls.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(controls_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(controls_test)
target_compile_definitions(controls_test PRIVATE DBOY_CONTROLS_DOC="${CMAKE_CURRENT_SOURCE_DIR}/../docs/CONTROLS.md"
    DBOY_CONTROLS_LIST="${CMAKE_CURRENT_SOURCE_DIR}/app/golden/controls_blank.txt")
target_compile_options(controls_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME controls COMMAND controls_test)

# The LED rules (app/LedRules.h): the lane keys on a real Ui as each page and held key asks, the bar clock and the peak bar.
add_executable(leds_test app/test_leds.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(leds_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(leds_test)
target_compile_options(leds_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME leds COMMAND leds_test)

# The key map (app/KeyMap.h): docs/KEYMAP.md and the printable docs/keymap.html are generated from them
# and diffed here, so the page cannot go stale (DBOY_UPDATE_GOLDEN=1 tests/build/keymap_test rewrites both).
add_executable(keymap_test app/test_keymap.cpp ../firmware/src/app/modes/Views.cpp ../firmware/src/app/SampleLib.cpp)
target_include_directories(keymap_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(keymap_test PRIVATE DBOY_KEYMAP_DOC="${CMAKE_CURRENT_SOURCE_DIR}/../docs/KEYMAP.md" DBOY_PANEL_JS="${CMAKE_CURRENT_SOURCE_DIR}/../web/www/panel.js"
    DBOY_KEYMAP_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/../docs/keymap.html")
target_compile_options(keymap_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
with_engines(keymap_test)
add_test(NAME keymap COMMAND keymap_test)

# What the manual fills its key names and tables from: web/manual/facts.json, generated from the firmware's tables and diffed here
# (DBOY_UPDATE_GOLDEN=1 tests/build/manual_facts_test rewrites it; web/tools/make_manual_page.py makes the page, which is not in git).
add_executable(manual_facts_test app/test_manual_facts.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(manual_facts_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(manual_facts_test PRIVATE DBOY_MANUAL_FACTS="${CMAKE_CURRENT_SOURCE_DIR}/../web/manual/facts.json")
target_compile_options(manual_facts_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
with_engines(manual_facts_test)
add_test(NAME manual_facts COMMAND manual_facts_test)

# Screen budgets: tiles changed per frame while playing, per view, against docs/LEDGER.md "Screens" (test_screen_budget.cpp).
add_executable(screen_budget_test app/test_screen_budget.cpp board/FakeLcdBus.cpp ../firmware/src/board/Lcd.cpp
    $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(screen_budget_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(screen_budget_test)
target_compile_definitions(screen_budget_test PRIVATE DBOY_LCD_FAKE_BUS=1 DBOY_LEDGER="${CMAKE_CURRENT_SOURCE_DIR}/../docs/LEDGER.md")
target_compile_options(screen_budget_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME screen_budget COMMAND screen_budget_test)
# Every page on the fullest songs, against the board's display list (test_full_pages.cpp)
add_executable(full_pages_test app/test_full_pages.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(full_pages_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(full_pages_test)
target_compile_options(full_pages_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME full_pages COMMAND full_pages_test)
# STEP as a house (#1690): what its pictures cost, that each knob is seen in it, and what each key does
# (its files listed as screen_budget_test's are: one list named through another's is linked with the objects of the option's off side, see share_firmware_objects)
add_executable(screen_budget_house_test app/test_screen_budget.cpp board/FakeLcdBus.cpp ../firmware/src/board/Lcd.cpp
    $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(house_test app/test_house.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(house_keys_test app/test_house_keys.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(arrows_test app/test_arrows.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(lane_keys_test app/test_lane_keys.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(everybody_test app/test_everybody.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(house_hands_test app/test_house_hands.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
add_executable(house_edits_test app/test_house_edits.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
foreach(_t screen_budget_house house house_keys arrows lane_keys everybody house_hands house_edits)
    target_include_directories(${_t}_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
    with_engines(${_t}_test)
    target_compile_definitions(${_t}_test PRIVATE $<$<STREQUAL:${_t},screen_budget_house>:DBOY_LCD_FAKE_BUS=1> $<$<STREQUAL:${_t},screen_budget_house>:BUDGET_HOUSE=1> DBOY_LEDGER="${CMAKE_CURRENT_SOURCE_DIR}/../docs/LEDGER.md")
    target_compile_options(${_t}_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME ${_t} COMMAND ${_t}_test)
endforeach()

# A page filmed as the board shows it while it plays, for looking at motion (film.cpp says how); no test runs it.
add_executable(film $<FILTER:$<TARGET_PROPERTY:screen_budget_test,SOURCES>,EXCLUDE,test_screen_budget> app/film.cpp)
target_include_directories(film PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(film)
target_compile_definitions(film PRIVATE DBOY_LCD_FAKE_BUS=1)
target_compile_options(film PRIVATE -Wall -Wextra -Wno-unused-parameter)

# The paper theatre the effects are shown on (gfx/scenes/Theatre.h), and the spectrum its ridges are (gfx/Spectrum.h).
add_executable(theatre_test app/test_theatre.cpp ../firmware/src/gfx/Spectrum.cpp ../firmware/src/gfx/Heard.cpp ../firmware/src/gfx/Ensemble.cpp ../firmware/src/gfx/Moves.cpp ../firmware/src/gfx/scenes/Theatre.cpp ../firmware/src/gfx/scenes/TheatrePlay.cpp ../firmware/src/gfx/scenes/Shapes.cpp ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/FontBits.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
target_include_directories(theatre_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(theatre_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME theatre COMMAND theatre_test)
# SCOPE beside MIX (gfx/scenes/Scope.h) and the wave it holds still (gfx/Trace.h)
add_executable(scope_test app/test_scope.cpp ../firmware/src/gfx/Trace.cpp ../firmware/src/gfx/scenes/Scope.cpp ../firmware/src/gfx/scenes/Shapes.cpp ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/FontBits.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
target_include_directories(scope_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(scope_test PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=float-cast-overflow -fno-sanitize-recover=float-cast-overflow)
target_link_options(scope_test PRIVATE -fsanitize=float-cast-overflow)
add_test(NAME scope COMMAND scope_test)

# The effects' own places (gfx/scenes/EffectScenes.h).
add_executable(effect_scenes_test app/test_effect_scenes.cpp ../firmware/src/gfx/Spectrum.cpp ../firmware/src/gfx/Heard.cpp ../firmware/src/gfx/Moves.cpp ../firmware/src/gfx/scenes/Television.cpp ../firmware/src/gfx/scenes/Forge.cpp ../firmware/src/gfx/scenes/CiderPress.cpp ../firmware/src/gfx/scenes/SunField.cpp ../firmware/src/gfx/scenes/Fountains.cpp ../firmware/src/gfx/scenes/Lavender.cpp ../firmware/src/gfx/scenes/Orchard.cpp ../firmware/src/gfx/scenes/WindowSill.cpp ../firmware/src/gfx/scenes/Wharf.cpp ../firmware/src/gfx/scenes/IceShip.cpp ../firmware/src/gfx/scenes/LampRoom.cpp ../firmware/src/gfx/scenes/Chapel.cpp ../firmware/src/gfx/scenes/FoldCliff.cpp ../firmware/src/gfx/scenes/Wireless.cpp ../firmware/src/gfx/scenes/HillTown.cpp ../firmware/src/gfx/scenes/Theatre.cpp ../firmware/src/gfx/scenes/TheatrePlay.cpp ../firmware/src/gfx/Ensemble.cpp ../firmware/src/gfx/scenes/Shapes.cpp ../firmware/src/gfx/Canvas.cpp ../firmware/src/gfx/Backdrop.cpp ../firmware/src/gfx/FontBits.cpp ../firmware/src/gfx/fonts/Fonts.cpp)
target_include_directories(effect_scenes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
# float-cast-overflow: a number that is none (the root of less than nothing) becomes column 0 on the board and far off the page here, so only this sees it
target_compile_options(effect_scenes_test PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=float-cast-overflow -fno-sanitize-recover=float-cast-overflow)
target_link_options(effect_scenes_test PRIVATE -fsanitize=float-cast-overflow)
add_test(NAME effect_scenes COMMAND effect_scenes_test)
# BAD LINE, ICE, COMB, LAMP and CREASE on their pages: every knob moves the place
add_executable(effect_pages_test app/test_effect_pages.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(effect_pages_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(effect_pages_test)
target_compile_options(effect_pages_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME effect_pages COMMAND effect_pages_test)

# A set's big moments (gfx/Moments.h): nothing jumps or blinks, and each comes once.
add_executable(moments_test app/test_moments.cpp ../firmware/src/gfx/Moments.cpp)
target_include_directories(moments_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(moments_test PRIVATE -Wall -Wextra)
add_test(NAME moments COMMAND moments_test)

# The engines' scenes (gfx/scenes): every click of every knob on a scene's page changes the scene.
add_executable(scenes_test app/test_scenes.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(scenes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(scenes_test)
target_compile_options(scenes_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME scenes COMMAND scenes_test)

# A quick turn on MIX goes further (firmware/src/app/QuickTurn.h): turned through the board's own knob reader, at a hand's speeds.
add_executable(quick_turn_test app/test_quick_turn.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(quick_turn_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(quick_turn_test)
target_compile_options(quick_turn_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME quick_turn COMMAND quick_turn_test)

# The pages beside MIX: their faces, every knob, MODEL, TIME, RESET and the lane's share
add_executable(mix_pages_test app/test_mix_pages.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(mix_pages_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(mix_pages_test)
target_compile_options(mix_pages_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME mix_pages COMMAND mix_pages_test)
add_executable(picker_test app/test_picker.cpp $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
target_include_directories(picker_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(picker_test)
target_compile_options(picker_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME picker COMMAND picker_test)

# The whole instrument on the host: the CATHODE fork with the firmware's optimizations and 8-voice pool, in double (clang cannot build the
# float variant), the sampler, the sequencer. render_song plays a project into a WAV file.
# What is left of the CATHODE fork: the AMP and REVERB effects' cores (firmware/CMakeLists.txt DSP_FX_SRCS)
set(FW_DSP_SRCS ${FORK_DSP}/src/GampEffect.cpp ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/Svf.cpp)
add_library(fw_dsp STATIC ${FW_DSP_SRCS})
target_link_libraries(fw_dsp PUBLIC fw_dsp_config)

file(GLOB FX_LANE_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/fx/lane/*.cpp)   # a lane's effects: a new one is a file
add_executable(render_song app/render_song.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES}
    ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp ../firmware/src/audio/InstrumentMovers.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ${FX_LANE_SRCS} ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxLimit.cpp ../firmware/src/fx/FxTone.cpp ../firmware/src/fx/FxRepeat.cpp ../firmware/src/fx/FxTape.cpp ../firmware/src/fx/MixGrit.cpp)
target_sources(render_song PRIVATE ../firmware/src/audio/EngineLanes.cpp)
target_include_directories(render_song PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(render_song PRIVATE fw_dsp)
target_compile_options(render_song PRIVATE -Wall -Wextra -Wno-unused-parameter)
# Feel test 10's dynamic half (D04): the demo set's STAB brightens with Sandpile TENSION. It builds as the
# board does, from render_song's sources.
get_target_property(_render_srcs render_song SOURCES)
list(REMOVE_ITEM _render_srcs app/render_song.cpp)
add_executable(demo_listen_test app/test_demo_listen.cpp app/test_audible.cpp ${_render_srcs})
target_include_directories(demo_listen_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(demo_listen_test PRIVATE fw_dsp)
target_compile_options(demo_listen_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME demo_listen COMMAND demo_listen_test)
add_executable(vary_test app/test_vary.cpp ${_render_srcs})   # VARY on the sounds we ship: they still sound, about as loud, in tune
target_include_directories(vary_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(vary_test PRIVATE fw_dsp)
target_compile_definitions(vary_test PRIVATE DBOY_ENGINE_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/../content/engines")
target_compile_options(vary_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME vary COMMAND vary_test)
add_executable(slot_pages_test app/test_slot_pages.cpp ${_render_srcs})   # FX: a lane's three effects, chosen, swapped, locked and heard
target_include_directories(slot_pages_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(slot_pages_test PRIVATE fw_dsp)
target_compile_options(slot_pages_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME slot_pages COMMAND slot_pages_test)
add_executable(take_bars_test app/test_take_bars.cpp ${FW}/audio/KeepLast.cpp ${FW}/audio/Marks.cpp ${FW}/audio/Strip.cpp ${FW}/audio/Recorder.cpp ${_render_srcs})   # REC with BARS: a take from bar line to bar line, heard before it is kept
target_include_directories(take_bars_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(take_bars_test PRIVATE fw_dsp)
target_compile_options(take_bars_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME take_bars COMMAND take_bars_test)
# THREE LANES: a take becomes a lane each for its low, middle and high sounds (app/Spread.h)
add_executable(spread_test app/test_spread.cpp ${FW}/app/Spread.cpp ${FW}/audio/Marks.cpp ${FW}/audio/Strip.cpp ${_render_srcs})
target_include_directories(spread_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(spread_test PRIVATE fw_dsp)
target_compile_options(spread_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME spread COMMAND spread_test)
add_executable(released_test app/test_released.cpp ${FW}/audio/Hearing.cpp ${FW}/audio/Marks.cpp ${FW}/audio/Strip.cpp ${_render_srcs})
target_include_directories(released_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(released_test PRIVATE DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures")
target_link_libraries(released_test PRIVATE fw_dsp)
target_compile_options(released_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME released COMMAND released_test)
# What each first-face knob and effect value does to the ear, third by third: a report (app/knob_reach.cpp), not a test. Built with the tests, so that it keeps compiling.
add_executable(knob_reach app/knob_reach.cpp ${_render_srcs})
target_include_directories(knob_reach PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(knob_reach PRIVATE fw_dsp)
target_compile_options(knob_reach PRIVATE -Wall -Wextra -Wno-unused-parameter)
# the twelve Starters, equally loud (release review D11)
add_executable(starter_level_test app/test_starter_level.cpp $<FILTER:$<TARGET_PROPERTY:demo_listen_test,SOURCES>,EXCLUDE,test_demo_listen>)
target_include_directories(starter_level_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(starter_level_test PRIVATE DBOY_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app/golden")
target_link_libraries(starter_level_test PRIVATE fw_dsp)
target_compile_options(starter_level_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME starter_level COMMAND starter_level_test)
# the demo's drums from the card, and the firmware's own without it: equally loud, and KICK is heard in bar 1
add_executable(demo_drums_test app/test_demo_drums.cpp ${_render_srcs})
target_include_directories(demo_drums_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(demo_drums_test PRIVATE DBOY_PACKS="${CMAKE_CURRENT_SOURCE_DIR}/../content/packs")
target_link_libraries(demo_drums_test PRIVATE fw_dsp)
target_compile_options(demo_drums_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME demo_drums COMMAND demo_drums_test)
# the knock is heard across the water in every Starter, on a small speaker too
add_executable(knock_level_test app/test_knock_level.cpp ${_render_srcs})
target_include_directories(knock_level_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(knock_level_test PRIVATE fw_dsp)
target_compile_options(knock_level_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME knock_level COMMAND knock_level_test)
# RIDE: a whole break that rides SWITCHYARD, as it is heard
add_executable(ride_break_test app/test_ride_break.cpp ${_render_srcs})
target_include_directories(ride_break_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(ride_break_test PRIVATE fw_dsp)
target_compile_options(ride_break_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME ride_break COMMAND ride_break_test)
# Songs saved by the builds that have been on a card open and sound the same (O2).
add_executable(old_songs_test app/test_old_songs.cpp ${_render_srcs})
target_include_directories(old_songs_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(old_songs_test PRIVATE DBOY_STORAGE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/storage/fixtures")
target_link_libraries(old_songs_test PRIVATE fw_dsp)
target_compile_options(old_songs_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME old_songs COMMAND old_songs_test)
# The card kits' bench (M27): tools/card_kits.py writes, levels and plays content/kits/card.json through it. Not a test.
add_executable(card_kit app/card_kit.cpp ../firmware/src/audio/WaveBanks.cpp ../firmware/src/audio/Hearing.cpp $<FILTER:$<TARGET_PROPERTY:demo_listen_test,SOURCES>,EXCLUDE,test_demo_listen>)
target_include_directories(card_kit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(card_kit PRIVATE fw_dsp)
target_compile_options(card_kit PRIVATE -Wall -Wextra -Wno-unused-parameter)
# What writes those kits, without the instrument (app/kit_card.cpp)
add_executable(kit_card app/kit_card.cpp ${_v10_file_srcs})
target_include_directories(kit_card PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(kit_card PRIVATE fw_dsp_config)
target_compile_options(kit_card PRIVATE -Wall -Wextra -Wno-unused-parameter)
# The card's made files, which are not in git (content/made): made again when their data or the format moves, before
# whatever reads them. Outside this build, tools/card_files.py asks for them. The tools write .made, the list of what they made, last.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_repo ${CMAKE_CURRENT_SOURCE_DIR}/..)
file(GLOB _pack_tags CONFIGURE_DEPENDS ${_repo}/content/packs/*/Sample/*/TAGS.TXT)
add_custom_command(OUTPUT ${_repo}/content/made/kits/.made
    COMMAND ${CMAKE_COMMAND} -E env CARD_KIT=$<TARGET_FILE:kit_card> PRESET_LAB=$<TARGET_FILE:preset_lab> ${Python3_EXECUTABLE} ${_repo}/tools/card_kits.py gen
    DEPENDS kit_card preset_lab ${_repo}/content/kits/card.json ${_repo}/content/kits/factory.json ${_repo}/content/deck/cards.json ${_repo}/content/engines/presets.json
            ${_repo}/content/phrases/factory.json ${_pack_tags} ${_repo}/tools/card_kits.py ${_repo}/tools/starters.py ${_repo}/tools/engine_presets.py
            ${_repo}/tools/phrase_level.py ${_repo}/tools/kept.py ${_repo}/tools/prs.py ${_repo}/tools/sound_places.py ${_repo}/tools/movers.py
    VERBATIM)
add_custom_command(OUTPUT ${_repo}/content/made/phrases/.made
    COMMAND ${CMAKE_COMMAND} -E env PHRASE_CARD=$<TARGET_FILE:phrase_card> ${Python3_EXECUTABLE} ${_repo}/tools/phrases.py card
    DEPENDS phrase_card ${_repo}/content/phrases/factory.json ${_repo}/content/deck/cards.json ${_repo}/tools/phrases.py
    VERBATIM)
add_custom_target(card_kit_files DEPENDS ${_repo}/content/made/kits/.made)
add_custom_target(card_phrase_files DEPENDS ${_repo}/content/made/phrases/.made)
add_custom_target(card_files DEPENDS card_kit_files card_phrase_files)
add_dependencies(project_file_v10_test card_phrase_files)
add_dependencies(storage_test card_files)
# GRAIN's samples (N06 #155): projects, kits and presets keep a sample's lasting name, and no grain reads the cache while it moves
add_executable(grain_samples_test app/test_grain_samples.cpp $<FILTER:$<TARGET_PROPERTY:demo_listen_test,SOURCES>,EXCLUDE,test_demo_listen>)
target_include_directories(grain_samples_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(grain_samples_test PRIVATE fw_dsp)
target_compile_options(grain_samples_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME grain_samples COMMAND grain_samples_test)
# A chord step on a sound that is a chord already plays its root (app/ChordSound.h)
add_executable(chord_sound_test app/test_chord_sound.cpp $<FILTER:$<TARGET_PROPERTY:demo_listen_test,SOURCES>,EXCLUDE,test_demo_listen>)
target_include_directories(chord_sound_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(chord_sound_test PRIVATE fw_dsp)
target_compile_options(chord_sound_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME chord_sound COMMAND chord_sound_test)
add_executable(fastmath_check lean/fastmath_check.cpp)
target_include_directories(fastmath_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(fastmath_check PRIVATE fw_dsp)
target_compile_options(fastmath_check PRIVATE -Wall -Wextra)
set_property(SOURCE lean/fastmath_check.cpp APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=fast)   # its limits are the board's: a*b+c in one rounding
add_test(NAME lean_fastmath COMMAND fastmath_check)


# PRISM's card banks (N-C5): the baker (tools/bake_banks.cpp; check_all.sh makes content/data/banks/BANKS.NPK) and the pack reader + store
add_executable(bake_banks ../tools/bake_banks.cpp)
target_include_directories(bake_banks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(bake_banks PRIVATE -Wall -Wextra)
add_executable(wave_banks_test audio/test_wave_banks.cpp ../firmware/src/audio/WaveBanks.cpp)
target_include_directories(wave_banks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(wave_banks_test PRIVATE -Wall -Wextra)
add_test(NAME wave_banks COMMAND wave_banks_test)
set(_wt_dir ${CMAKE_CURRENT_SOURCE_DIR}/../content/data/wavetables)
add_test(NAME wave_banks_bake COMMAND bake_banks ${_wt_dir} ${CMAKE_CURRENT_BINARY_DIR}/banks_small.npk 0 1 16 37 77 100 135 196)   # a bank from each category, and bank_preset's two
set_tests_properties(wave_banks_bake PROPERTIES FIXTURES_SETUP banks_small)
add_test(NAME wave_banks_baked COMMAND wave_banks_test ${CMAKE_CURRENT_BINARY_DIR}/banks_small.npk ${_wt_dir})
set_tests_properties(wave_banks_baked PROPERTIES FIXTURES_REQUIRED banks_small)
# A preset on two card banks as the board plays it; web/test/banks.cjs holds the WASM build to the same golden. FX_HALF_RATE: the board's build, and the page's
get_target_property(_bank_srcs render_song SOURCES)
list(REMOVE_ITEM _bank_srcs app/render_song.cpp)
add_executable(bank_preset app/bank_preset.cpp ${_bank_srcs} ../firmware/src/audio/WaveBanks.cpp)
target_include_directories(bank_preset PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_definitions(bank_preset PRIVATE FX_HALF_RATE=1)
target_link_libraries(bank_preset PRIVATE fw_dsp)
target_compile_options(bank_preset PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME bank_preset COMMAND bank_preset ${CMAKE_CURRENT_BINARY_DIR}/banks_small.npk ${CMAKE_CURRENT_SOURCE_DIR}/app/golden/bank_preset.i16)
set_tests_properties(bank_preset PROPERTIES FIXTURES_REQUIRED banks_small)

add_executable(audio_test app/test_audio.cpp ../firmware/src/audio/Recorder.cpp ../firmware/src/audio/SongExport.cpp ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES}
    ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp ../firmware/src/audio/InstrumentMovers.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ${FX_LANE_SRCS} ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxLimit.cpp ../firmware/src/fx/FxTone.cpp ../firmware/src/fx/FxRepeat.cpp ../firmware/src/fx/FxTape.cpp ../firmware/src/fx/MixGrit.cpp)
target_sources(audio_test PRIVATE ../firmware/src/audio/EngineLanes.cpp)
target_include_directories(audio_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(audio_test PRIVATE fw_dsp)
target_compile_options(audio_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME audio COMMAND audio_test)
# Folly beside another machine on a MIDI cable, heard by the bytes: clock out and in, songs, tempos, STOP and CONTINUE, held notes
get_target_property(_gear_srcs audio_test SOURCES)
list(REMOVE_ITEM _gear_srcs app/test_audio.cpp)
# The last seconds heard (audio/Strip.h)
add_executable(strip_test audio/test_strip.cpp ../firmware/src/audio/KeepLast.cpp ../firmware/src/audio/Strip.cpp)
target_include_directories(strip_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(strip_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME strip COMMAND strip_test)

# The baker's scale (gfx/Tuner.h): known notes, strings, chords, noise and hum
add_executable(tuner_test audio/test_tuner.cpp ../firmware/src/gfx/Tuner.cpp ../firmware/src/audio/Strip.cpp)
target_include_directories(tuner_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(tuner_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME tuner COMMAND tuner_test)
# Where each sound on it begins (audio/Marks.h)
add_executable(marks_test audio/test_marks.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp)
target_include_directories(marks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(marks_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME marks COMMAND marks_test)

# The engine that plays it (engines/Live.h), driven alone: registered or not
add_executable(live_test audio/test_live.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ${_engine_srcs})
target_include_directories(live_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engines ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(live_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(live_test PRIVATE fw_dsp)
add_test(NAME live COMMAND live_test)
# SLIDE through the whole instrument, on every engine; with an argument, a line for each preset
add_executable(slide_test audio/test_slide.cpp ${_gear_srcs})
target_include_directories(slide_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(slide_test PRIVATE fw_dsp)
target_compile_options(slide_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME slide COMMAND slide_test)
# its own engines/Registry.cpp, with DRUM's start() listened to
set(_value_srcs ${_gear_srcs})
list(FILTER _value_srcs EXCLUDE REGEX "engines/Registry\\.cpp$")
add_executable(hit_value_test audio/test_hit_value.cpp ${_value_srcs})
target_include_directories(hit_value_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${FORK_DSP}/include)
target_link_libraries(hit_value_test PRIVATE fw_dsp)
target_compile_options(hit_value_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME hit_value COMMAND hit_value_test)
# A lane that stays open on what comes in (engines/Live.h), with its own registry too: it is staged
add_executable(open_lane_test audio/test_open_lane.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ${_value_srcs})
target_include_directories(open_lane_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${FORK_DSP}/include)
target_link_libraries(open_lane_test PRIVATE fw_dsp)
target_compile_options(open_lane_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME open_lane COMMAND open_lane_test)
# ... and the order in which a block's input, sound and hearing come, with a cable between LINE OUT and LINE IN
add_executable(turn_test audio/test_turn.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/KeepLast.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Recorder.cpp ../firmware/src/audio/Strip.cpp ${_value_srcs})
target_include_directories(turn_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${FORK_DSP}/include)
target_link_libraries(turn_test PRIVATE fw_dsp)
target_compile_options(turn_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME turn COMMAND turn_test)
# ... and the sounds it finds, told to the Worlds
add_executable(told_test audio/test_told.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ${_value_srcs})
target_include_directories(told_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${FORK_DSP}/include)
target_link_libraries(told_test PRIVATE fw_dsp)
target_compile_options(told_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME told COMMAND told_test)
# ... and a lane heard in place of the line input
add_executable(hears_test audio/test_hears.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ${_value_srcs})
target_include_directories(hears_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${FORK_DSP}/include)
target_link_libraries(hears_test PRIVATE fw_dsp)
target_compile_options(hears_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME hears COMMAND hears_test)
add_executable(midi_gear_test app/test_midi_gear.cpp ${_gear_srcs} ../firmware/src/board/SessionParts.cpp ../firmware/src/board/SessionViews.cpp ../firmware/src/board/RandomHands.cpp)
target_include_directories(midi_gear_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(midi_gear_test PRIVATE fw_dsp)
target_compile_options(midi_gear_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME midi_gear COMMAND midi_gear_test)

# The preset library on the card: the file format, the index, the lazy loading (firmware/src/app/PresetFile.h, Params.cpp).

add_executable(preset_test app/test_presets.cpp ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/SampleLib.cpp ${FW_ENGINES})
target_include_directories(preset_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(preset_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME preset COMMAND preset_test)
add_test(NAME preset_owners COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/preset_owner_lint.py --against $<TARGET_FILE:preset_test>)
# Role scroll's sounds held ready (firmware/src/app/HotSet.h): ALTS.TXT read, and the hot set built from the factory engine presets for a kit.
add_executable(hot_set_test app/test_hot_set.cpp ../firmware/src/app/HotSet.cpp ../firmware/src/app/Params.cpp ../firmware/src/app/FxParams.cpp
    ../firmware/src/app/SampleLib.cpp ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryKits.cpp ${FW_ENGINES})
target_include_directories(hot_set_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(hot_set_test PRIVATE DBOY_ENGINE_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/../content/engines" DBOY_KIT_ALTS="${CMAKE_CURRENT_SOURCE_DIR}/../content/kits/ALTS.TXT")
target_compile_options(hot_set_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME hot_set COMMAND hot_set_test)
add_test(NAME sound_ids COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/sound_ids.sh)   # S02: nothing outside the model and file code is keyed by kParts
add_test(NAME knob_names COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/knob_names.sh)   # control clarity: knobs are named by label, never numbered (ceiling only goes down)
add_test(NAME key_names COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/key_names.sh)   # the device names a key by the symbol printed on it
add_test(NAME fx_params_reach COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/fx_params_reach.sh)   # #1429: no header includes app/FxParams.h, which changes most days
add_test(NAME toasts COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/toasts.sh)   # every toast is a row of app/Toasts.h (4 words, 24 characters)
add_test(NAME sync_gate COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/sync_gate.sh)   # #2126: SYNC OUT's ring stays low, so a mono plug joins two low pins
add_test(NAME amber COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/lint/amber.sh)   # amber means only that something waits
# web/www/web-state.js: the page's reading of wb_state, made from web/src/WebState.def (tools/gen_web_state.cpp; check_all.sh checks it)
add_executable(web_state ../tools/gen_web_state.cpp)
target_include_directories(web_state PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/../web/src)
target_compile_options(web_state PRIVATE -Wall -Wextra -Wno-unused-parameter)


# The audio render goldens (tests/audio/test_audio_golden.cpp): the factory projects, the sampler, each effect, library presets through the
# lean voice, in the firmware's audio configuration, bit for bit. A change that keeps behaviour leaves them identical. Host x86-64 and one glibc
# only. DBOY_UPDATE_GOLDEN=1 rewrites them (and needs its reason in the pull request).
set(AUDIO_GOLDEN_SRCS audio/test_audio_golden.cpp ${_engine_srcs} ${FW_MODEL_SRCS} ${FW_ENGINES}
    ../firmware/src/app/Sequencer.cpp ../firmware/src/app/SequencerRide.cpp ../firmware/src/app/Harmony.cpp ../firmware/src/app/WorldSlots.cpp ../firmware/src/app/MidiExport.cpp ../firmware/src/app/Workroom.cpp ../firmware/src/app/Slicer.cpp ../firmware/src/app/Looper.cpp ../firmware/src/app/ProjectFile.cpp ../firmware/src/app/MidiMap.cpp
    ../firmware/src/audio/Sampler.cpp ../firmware/src/audio/Instrument.cpp ../firmware/src/audio/InstrumentMovers.cpp ../firmware/src/audio/EngineLanes.cpp
    ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ${FX_LANE_SRCS} ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxLimit.cpp ../firmware/src/fx/FxTone.cpp ../firmware/src/fx/FxRepeat.cpp ../firmware/src/fx/FxTape.cpp ../firmware/src/fx/MixGrit.cpp)
add_executable(audio_golden_test ${AUDIO_GOLDEN_SRCS})
target_include_directories(audio_golden_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_options(audio_golden_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_compile_definitions(audio_golden_test PRIVATE DBOY_AUDIO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/audio/golden" DBOY_AUDIO_GOLDEN_TOL="exact")
target_link_libraries(audio_golden_test PRIVATE fw_dsp)
add_test(NAME audio_golden COMMAND audio_golden_test)
# The same scenes rounded as the board rounds them, against the same goldens at 60 dB
add_library(fw_dsp_fused STATIC ${FW_DSP_SRCS})
target_link_libraries(fw_dsp_fused PUBLIC fw_dsp_config)
target_compile_options(fw_dsp_fused PRIVATE -ffp-contract=fast)
add_executable(audio_golden_fused_test ${AUDIO_GOLDEN_SRCS})
target_include_directories(audio_golden_fused_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_options(audio_golden_fused_test PRIVATE -ffp-contract=fast -Wall -Wextra -Wno-unused-parameter)
target_compile_definitions(audio_golden_fused_test PRIVATE DBOY_AUDIO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/audio/golden" DBOY_AUDIO_GOLDEN_TOL="exact" DBOY_AUDIO_GOLDEN_FUSED=60.0)
target_link_libraries(audio_golden_fused_test PRIVATE fw_dsp_fused)
add_test(NAME audio_golden_fused COMMAND audio_golden_fused_test)
# The same for each engine and COLOUR (tests/engines/exact_engines.cpp, audit A1-F2; tests/engines/golden/exact.txt). The toleranced WAV goldens
# (engines_test_drum) stay the cross-target gate, and a staged engine's only one until it is on.
add_executable(engine_exact_test engines/exact_engines.cpp ../firmware/src/app/SampleLib.cpp ${_engine_srcs})
target_include_directories(engine_exact_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engines ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(engine_exact_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(engine_exact_test PRIVATE fw_dsp)
add_test(NAME engine_exact COMMAND engine_exact_test)
# The factory presets' bench (C08 #336): tools/engine_presets.py reads the engines through it (dump) and renders its lints with it. Not a test.
add_executable(preset_lab engines/preset_lab.cpp ../firmware/src/app/SampleLib.cpp ../firmware/src/audio/WaveBanks.cpp ${_engine_srcs})
target_include_directories(preset_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engines ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(preset_lab PRIVATE fw_dsp_config)

# What the real content asks of the shared voice pools (S03 #130): every factory project, DEMO V0 and the stress project, 32 bars each; fails on a steal.
set(_pool_srcs ${AUDIO_GOLDEN_SRCS})
list(REMOVE_ITEM _pool_srcs audio/test_audio_golden.cpp)
add_executable(pool_peaks_test audio/test_pool_peaks.cpp ${_pool_srcs})
target_include_directories(pool_peaks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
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
add_executable(engine_lanes_test audio/test_engine_lanes.cpp ../firmware/src/audio/EngineLanes.cpp ../firmware/src/app/SampleLib.cpp ${_engine_srcs})
target_include_directories(engine_lanes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
# float-cast-overflow: a value outside its knob's range that becomes a count or a width saturates on the board and is anything here and in the browser, so only this sees it
target_compile_options(engine_lanes_test PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=float-cast-overflow -fno-sanitize-recover=float-cast-overflow)
target_link_options(engine_lanes_test PRIVATE -fsanitize=float-cast-overflow)
target_link_libraries(engine_lanes_test PRIVATE fw_dsp)
add_test(NAME engine_lanes COMMAND engine_lanes_test)

include(kernels.cmake)   # firmware/src/core, worlds, engines: one test per tests/<folder>/test_*.cpp, also built for WASM
# The append-only id check (tests/core/check_ids.py): its rules on built-in cases, then every committed id list held to main's.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# CI's docs rule (tools/ci_changes.py): the ledger and the manual count as host inputs, other docs don't.
add_test(NAME ci_changes_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/ci_changes.py --self-test)
add_test(NAME core_id_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/core/check_ids.py --self-test)
add_test(NAME bake_backdrop_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/bake_backdrop.py --self-test)
add_test(NAME core_id_lists COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/core/check_ids.py ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The key path's lock-free queue and interrupt stamp (firmware/src/board/Input.h), interleaved across two threads; again under the thread sanitizer.
add_executable(knob_test board/test_knob.cpp)
target_include_directories(knob_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(knob_test PRIVATE -Wall -Wextra)
add_test(NAME knob COMMAND knob_test)
# board/Input.cpp itself on a model of the panel's port expanders (tests/board/keypads: the HAL, the pins and the panel it talks to)
add_executable(keypads_test board/test_keypads.cpp ../firmware/src/board/Input.cpp)
target_include_directories(keypads_test BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/board/keypads ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(keypads_test PRIVATE -Wall -Wextra)
add_test(NAME keypads COMMAND keypads_test)
add_executable(input_queue_test board/test_input_queue.cpp)
target_include_directories(input_queue_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(input_queue_test PRIVATE Threads::Threads)
target_compile_options(input_queue_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME input_queue COMMAND input_queue_test)
# The main loop reads what the audio interrupt writes (audio/Resolver.h moved() against lay()): the interrupt at every instruction of the read
# (app/AtEveryInstruction.h; x86-64 Linux, elsewhere it says it was not run). At -O2: a place a host instruction, a copy of the process each.
add_executable(resolver_reads_test app/test_resolver_reads.cpp)
target_include_directories(resolver_reads_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(resolver_reads_test PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
add_test(NAME resolver_reads COMMAND resolver_reads_test)
add_executable(input_queue_test_tsan board/test_input_queue.cpp)
target_include_directories(input_queue_test_tsan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_link_libraries(input_queue_test_tsan PRIVATE Threads::Threads)
target_compile_options(input_queue_test_tsan PRIVATE -Wall -Wextra -Wno-unused-parameter -fsanitize=thread -O1)
target_link_options(input_queue_test_tsan PRIVATE -fsanitize=thread)
add_test(NAME input_queue_tsan COMMAND input_queue_test_tsan)

# Getting back from bus and audio faults (firmware/src/board/Recovery.h): freeing a bus from a chip stopped at every point of a transfer, and
# when the audio transfer is restarted.
add_executable(recovery_test board/test_recovery.cpp)
target_include_directories(recovery_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(recovery_test PRIVATE -Wall -Wextra)
add_test(NAME recovery COMMAND recovery_test)

# The late-block counter (firmware/src/audio/LateBlocks.h) against a DMA that goes round whatever the CPU does, held for every length up to six blocks
add_executable(late_blocks_test board/test_late_blocks.cpp)
target_include_directories(late_blocks_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(late_blocks_test PRIVATE -Wall -Wextra)
add_test(NAME late_blocks COMMAND late_blocks_test)
# Where a long pass of the main loop was, for a card's log (firmware/src/board/PassLog.h)
add_executable(pass_log_test board/test_pass_log.cpp)
target_include_directories(pass_log_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(pass_log_test PRIVATE -Wall -Wextra)
add_test(NAME pass_log COMMAND pass_log_test)
# The spare block of DBOY_AUDIO_AHEAD (firmware/src/audio/BlockAhead.h) against the same DMA: order, what is late, which input goes with which block
add_executable(block_ahead_test board/test_block_ahead.cpp)
target_include_directories(block_ahead_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(block_ahead_test PRIVATE -Wall -Wextra)
add_test(NAME block_ahead COMMAND block_ahead_test)

# The SDRAM test's march (firmware/src/memory/MemoryTest.h) finds every broken bit and address line
add_executable(memory_march_test board/test_memory_test.cpp)
target_include_directories(memory_march_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(memory_march_test PRIVATE -Wall -Wextra)
add_test(NAME memory_march COMMAND memory_march_test)

# A board session: which run a start goes on with, and the view tour (firmware/src/board/SessionViews.h) walked on the host panel
add_executable(session_views_test board/test_session_views.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/board/SessionViews.cpp ../firmware/src/fx/FxAmp.cpp ${FX_LANE_SRCS}
    ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/board/SessionParts.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/board/RandomHands.cpp
               $<FILTER:$<TARGET_PROPERTY:screens_golden_test,SOURCES>,EXCLUDE,test_screens_golden>)
# the instrument, for the parts whose voices run out
set(_sound_srcs ${_render_srcs})
list(REMOVE_ITEM _sound_srcs ${FW_APP_SRCS} ${FW_GFX_SRCS} ${FW_ENGINES} ${FX_LANE_SRCS} ../firmware/src/fx/FxAmp.cpp)
target_sources(session_views_test PRIVATE ${_sound_srcs})
target_include_directories(session_views_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
with_engines(session_views_test)
target_compile_options(session_views_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME session_views COMMAND session_views_test)

# The board's small library routines (firmware/src/board/SmallLibc.h) against the host's
add_executable(small_libc_test board/test_small_libc.cpp)
target_include_directories(small_libc_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
add_test(NAME small_libc COMMAND small_libc_test)

# A crash's record over a restart, and what the next start makes of it (release review A9)
add_executable(crash_log_test board/test_crash_log.cpp)
target_include_directories(crash_log_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(crash_log_test PRIVATE -Wall -Wextra)
add_test(NAME crash_log COMMAND crash_log_test)

# The headless play-through: hit-list goldens, the interrupt-race harness, play_run (tests/play/CMakeLists.txt; the WASM side is web/test/play.mjs)
add_subdirectory(play)
if(TARGET long_play_test)
    add_dependencies(long_play_test card_kit_files)
endif()
if(TARGET kit_swap_test)
    add_dependencies(kit_swap_test card_kit_files)
endif()

# The effects section on the stress scene in the board's effects configuration (tests/fx/fx_cost.cpp): the DSP in float, the cores at half
# rate as the board has them, single-precision literals. A cost bench (ns here, instructions under callgrind) and the render a
# cost change is held to: fx_cost_render compares it with tests/fx/golden (60 dB, the "same sound" line).
set(FX_SRCS ../firmware/src/fx/FxDelay.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/fx/FxComp.cpp
    ../firmware/src/fx/FxAmp.cpp ../firmware/src/fx/FxSection.cpp ${FX_LANE_SRCS} ../firmware/src/fx/Duck.cpp ../firmware/src/fx/FxPunch.cpp ../firmware/src/fx/FxLimit.cpp ../firmware/src/fx/FxTone.cpp ../firmware/src/fx/FxRepeat.cpp ../firmware/src/fx/FxTape.cpp ../firmware/src/fx/MixGrit.cpp ../firmware/src/engines/Colour.cpp)
set(FX_DSP_SRCS ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/GampEffect.cpp ${FORK_DSP}/src/Svf.cpp)
add_library(fw_dsp_float STATIC ${FX_DSP_SRCS})
target_include_directories(fw_dsp_float PUBLIC "${FORK_DSP}/include" ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fw_dsp_float PUBLIC NEMESIS_DSP_FLOAT=1)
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
add_executable(fx_models fx/fx_models.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the model registries against tests/core/ids, and the models' levels
target_include_directories(fx_models PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src "${FORK_DSP}/include")
target_compile_definitions(fx_models PRIVATE FX_HALF_RATE=1 DBOY_IDS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/core/ids")
target_compile_options(fx_models PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_models PRIVATE fw_dsp_float)
add_test(NAME fx_models COMMAND fx_models)
add_executable(fx_comp fx/fx_comp.cpp ../firmware/src/fx/FxComp.cpp)
target_compile_options(fx_comp PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_comp PRIVATE fw_dsp_float)
add_test(NAME fx_comp COMMAND fx_comp)
add_executable(lane_fx fx/lane_fx.cpp ../firmware/src/fx/FxAmp.cpp ${FX_LANE_SRCS})   # the effects a lane holds: any order, any WET, no click, as loud as dry
target_compile_definitions(lane_fx PRIVATE DBOY_IDS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/core/ids")
target_compile_options(lane_fx PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_fx PRIVATE fw_dsp_float)
add_test(NAME lane_fx COMMAND lane_fx)
set_tests_properties(lane_fx PROPERTIES TIMEOUT 600)   # minutes long, and right
add_executable(lane_shortwave fx/lane_shortwave.cpp ../firmware/src/fx/FxAmp.cpp ${FX_LANE_SRCS})   # SHORTWAVE: the chord, AFTERGLOW, hum, a broken sample
target_compile_options(lane_shortwave PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_shortwave PRIVATE fw_dsp_float)
add_test(NAME lane_shortwave COMMAND lane_shortwave)
add_executable(lane_voice_tune fx/lane_voice_tune.cpp ../firmware/src/fx/FxAmp.cpp ${FX_LANE_SRCS})   # VOICE TUNE: on the note, the mouth, the others, how late, a broken sample
target_compile_options(lane_voice_tune PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_voice_tune PRIVATE fw_dsp_float)
add_test(NAME lane_voice_tune COMMAND lane_voice_tune)
add_executable(lane_rack fx/lane_rack.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the slots in the section: only their lane, before the fader and the sends
target_include_directories(lane_rack PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(lane_rack PRIVATE FX_HALF_RATE=1)
target_compile_options(lane_rack PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_rack PRIVATE fw_dsp_float)
add_test(NAME lane_rack COMMAND lane_rack)
add_executable(lane_scope fx/lane_scope.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp ../firmware/src/gfx/Spectrum.cpp)   # the sound a page reads: each lane's own, before the fader; nothing runs unasked
target_include_directories(lane_scope PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(lane_scope PRIVATE FX_HALF_RATE=1)
target_compile_options(lane_scope PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_scope PRIVATE fw_dsp_float)
add_test(NAME lane_scope COMMAND lane_scope)
add_executable(lane_strip fx/lane_strip.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # LOW, MID, HIGH and COMP of a lane: untouched at 0, each its own part, no click, as loud as before
target_include_directories(lane_strip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(lane_strip PRIVATE FX_HALF_RATE=1)
target_compile_options(lane_strip PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(lane_strip PRIVATE fw_dsp_float)
add_test(NAME lane_strip COMMAND lane_strip)
add_executable(mix_finish fx/mix_finish.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the mix's DRIVE, BITS and RATE, and INTO REVERB: off nothing runs, a turn never clicks
target_include_directories(mix_finish PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(mix_finish PRIVATE FX_HALF_RATE=1)
target_compile_options(mix_finish PRIVATE -fsingle-precision-constant -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(mix_finish PRIVATE fw_dsp_float)
add_test(NAME mix_finish COMMAND mix_finish)
add_executable(fx_tone fx/fx_tone.cpp ../firmware/src/fx/FxTone.cpp ../firmware/src/app/FxParams.cpp)   # LOW, MID and HIGH: untouched at 0, each its own part, no click
target_include_directories(fx_tone PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
add_test(NAME fx_tone COMMAND fx_tone)
add_executable(fx_chorus_turn fx/fx_chorus_turn.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/app/FxParams.cpp)   # CHORUS with DELAY turned from stop to stop at once: never louder than what went in
target_include_directories(fx_chorus_turn PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(fx_chorus_turn PRIVATE -fsingle-precision-constant)
add_test(NAME fx_chorus_turn COMMAND fx_chorus_turn)
add_executable(fx_chorus fx/fx_chorus.cpp ../firmware/src/fx/FxChorus.cpp ../firmware/src/app/FxParams.cpp)   # CHORUS's line is as long as DELAY's top asks, and no longer
target_include_directories(fx_chorus PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(fx_chorus PRIVATE -fsingle-precision-constant)
add_test(NAME fx_chorus COMMAND fx_chorus)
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
add_executable(fx_tails fx/fx_tails.cpp ../firmware/src/fx/FxReverb.cpp ../firmware/src/fx/FxPlate.cpp ../firmware/src/fx/FxSpring.cpp)   # no metallic repeat, an even fall, two wide sides, in every model
target_include_directories(fx_tails PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_tails PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_tails PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_tails PRIVATE fw_dsp_float)
add_test(NAME fx_tails COMMAND fx_tails)
add_executable(fx_presets fx/fx_presets.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp ../firmware/src/app/FxPresets.cpp)   # the shared effects' presets: as loud as each other, and each another sound
target_include_directories(fx_presets PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_presets PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_presets PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_presets PRIVATE fw_dsp_float)
add_test(NAME fx_presets COMMAND fx_presets)
add_executable(fx_switch fx/fx_switch.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # model changes under sound: no click, no stale tail
target_include_directories(fx_switch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_switch PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_switch PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_switch PRIVATE fw_dsp_float)
add_test(NAME fx_switch COMMAND fx_switch)
add_executable(fx_reverb_room fx/fx_reverb_room.cpp ${FX_SRCS} ../firmware/src/app/FxParams.cpp)   # the reverb's engines share one room: none hears another, and none needs more
target_include_directories(fx_reverb_room PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_definitions(fx_reverb_room PRIVATE FX_HALF_RATE=1)
target_compile_options(fx_reverb_room PRIVATE -fsingle-precision-constant)
target_link_libraries(fx_reverb_room PRIVATE fw_dsp_float)
add_test(NAME fx_reverb_room COMMAND fx_reverb_room)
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
add_executable(fx_limit fx/fx_limit.cpp ../firmware/src/fx/FxLimit.cpp ../firmware/src/fx/FxTone.cpp)   # the master limiter: untouched under the knee, never past full scale, turned down rather than bent
target_include_directories(fx_limit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(fx_limit PRIVATE -fsingle-precision-constant)
add_test(NAME fx_limit COMMAND fx_limit)
add_executable(prebuild_test audio/test_prebuild.cpp ${_pool_srcs})
target_include_directories(prebuild_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_options(prebuild_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(prebuild_test PRIVATE fw_dsp)
add_test(NAME prebuild COMMAND prebuild_test)

# The movers on the instrument's lanes (firmware/src/audio/Movers.h, W100): readings and waves into every kind of target, heard.
add_executable(mover_lanes_test audio/test_mover_lanes.cpp ${_pool_srcs} ../firmware/src/app/DemoSet.cpp)
target_include_directories(mover_lanes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_compile_options(mover_lanes_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(mover_lanes_test PRIVATE fw_dsp)
add_test(NAME mover_lanes COMMAND mover_lanes_test)

# A mover's waves (firmware/src/audio/MoverWave.h, W100): range, joins, the transport's place, runs from a note, the counted dice.
add_executable(mover_wave_test audio/test_mover_wave.cpp)
target_include_directories(mover_wave_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(mover_wave_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(mover_wave_test PRIVATE fw_dsp)
add_test(NAME mover_wave COMMAND mover_wave_test)

# The movers played, four a lane (firmware/src/audio/Movers.h, W100): what they add up to, when a hit counts, and that no click of a knob is one in the sound.
add_executable(movers_test audio/test_movers.cpp)
target_include_directories(movers_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(movers_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(movers_test PRIVATE fw_dsp)
add_test(NAME movers COMMAND movers_test)

# The filming tool for the site's lessons and demos (web/film/film.cpp): the browser's instrument (web/src/web_api.cpp) built for this computer. The test
# plays every script in web/film and films nothing, so a change that breaks a lesson fails here and not on the site.
include(${CMAKE_CURRENT_SOURCE_DIR}/../web/backdrops.cmake)
add_executable(film_lessons ../web/film/film.cpp ${_render_srcs} ../firmware/src/audio/Recorder.cpp ../firmware/src/audio/KeepLast.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ../firmware/src/audio/SongExport.cpp ../firmware/src/audio/WaveBanks.cpp)
target_include_directories(film_lessons PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
# The browser's folders are for film.cpp alone: on the whole target they made it compile its own copy of 138 firmware files (share_firmware_objects)
set_property(SOURCE ../web/film/film.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
    ${CMAKE_CURRENT_SOURCE_DIR}/../web/film/host ${CMAKE_CURRENT_SOURCE_DIR}/../web/src ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(film_lessons PRIVATE fw_dsp)
target_compile_definitions(film_lessons PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(film_lessons PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME films COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../web/tools/film.py --check --tool $<TARGET_FILE:film_lessons>)

# What a player makes in the browser is there the next time (web/src/web_api.cpp, wb_kept_next): the same instrument, closed and opened again.
add_executable(web_keeps_test app/test_web_keeps.cpp ${_render_srcs} ../firmware/src/audio/Recorder.cpp ../firmware/src/audio/KeepLast.cpp ../firmware/src/audio/Hearing.cpp ../firmware/src/audio/Marks.cpp ../firmware/src/audio/Strip.cpp ../firmware/src/audio/SongExport.cpp ../firmware/src/audio/WaveBanks.cpp)
target_include_directories(web_keeps_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ${CMAKE_CURRENT_SOURCE_DIR}/app)
set_property(SOURCE app/test_web_keeps.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
    ${CMAKE_CURRENT_SOURCE_DIR}/../web/film/host ${CMAKE_CURRENT_SOURCE_DIR}/../web/src ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(web_keeps_test PRIVATE fw_dsp)
target_compile_definitions(web_keeps_test PRIVATE DBOY_ALL_PHRASES=1)
target_compile_options(web_keeps_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME web_keeps COMMAND web_keeps_test)

# The two sound benches hold only code they can reach, and nothing that names the build: the same bytes give the same answers, so CI can keep them (tools/kept.py)
if(NOT APPLE)
    foreach(_t card_kit preset_lab)
        target_link_options(${_t} PRIVATE -Wl,--gc-sections,--strip-all,--build-id=none)
    endforeach()
endif()

# The tests' own files at -O1: they are most of a build and little of a run. The firmware they judge stays at -O3, and so
# does the check that carries the maths it measures in its own file
file(GLOB_RECURSE _own CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
list(FILTER _own EXCLUDE REGEX "/tests/build[^/]*/|/fastmath_check\\.cpp$")
set_property(SOURCE ${_own} DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/play APPEND PROPERTY COMPILE_OPTIONS -O1)
# ... and the bench that plays every sound for four minutes of a check: a quarter of that was its own loops
set_property(SOURCE app/card_kit.cpp APPEND PROPERTY COMPILE_OPTIONS -O2)

# Compile each shared firmware source once per set of flags it can see, not once per test binary (CI's host tier was ~1,300
# compiles a run on two cores; a header change missed ccache in every copy). Must stay last: it rewrites the executables defined
# above. A firmware .cpp that several executables list with the same effective flags becomes one object library they all take
# $<TARGET_OBJECTS> from, so every binary links exactly the objects it did before. Effective flags: compile options (warnings
# aside), include directories (tests/ shadows no firmware header), linked libraries (fw_dsp and fw_dsp_config alike), and only the
# definitions whose name the source or a header it includes can read (tests/share_reach.py; a target's DBOY_GOLDEN_DIR does not split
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
    list(APPEND _exes play_core)   # tests/play's library: the same firmware files again, in another folder's targets
    get_filename_component(_fw_abs ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src ABSOLUTE)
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
        list(REMOVE_ITEM _i ${FW} ${_fw_abs})                                  # every one of these sources sees firmware/src, however it is spelled
        get_target_property(_l ${_t} LINK_LIBRARIES)
        list(FILTER _l EXCLUDE REGEX "^(fw_dsp|fw_dsp_config|Threads::Threads|ZLIB::ZLIB)$")   # the fork's headers and defines change no object outside it; zlib is the references' (app/GreyPng.h)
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
# Every program a plain build makes, for tools/test_part.py (CI builds and tests in two parts), and "staged" after one that turns on an option the
# firmware still calls "(staged": it compiles its own copy of what sees the option. The kernels' tests (kernels.cmake) are small enough not to count.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/CMakeLists.txt _options REGEX "^option\\(DBOY_[A-Z0-9_]+ .*\\(staged.* OFF\\)")
list(TRANSFORM _options REPLACE "^option\\((DBOY_[A-Z0-9_]+) .*" "\\1=1")
list(JOIN _options "|" _options)
get_property(_programs DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
get_property(_play DIRECTORY play PROPERTY BUILDSYSTEM_TARGETS)
set(_out "")
foreach(_t ${_programs} ${_play})
    get_target_property(_type ${_t} TYPE)
    get_target_property(_off ${_t} EXCLUDE_FROM_ALL)
    if(_type STREQUAL "EXECUTABLE" AND NOT _off)
        get_target_property(_defs ${_t} COMPILE_DEFINITIONS)
        if(NOT _t MATCHES "^(core|worlds|engines)_test_" AND "${_defs}" MATCHES "(^|;)(${_options})(;|$)")
            string(APPEND _t " staged")
        endif()
        string(APPEND _out "${_t}\n")
    endif()
endforeach()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/programs.txt "${_out}")
