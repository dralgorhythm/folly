cmake_minimum_required(VERSION 3.20)
project(dboy_web CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# The Drumboy's instrument in the browser. Same sources as the host tests (tests/CMakeLists.txt): the app core, the engines, the sampler, the effects. Build with Emscripten:  emcmake cmake -S web -B build-web && cmake --build build-web
# Nothing here changes the firmware's build.
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(FW ${ROOT}/firmware)
set(FORK_DSP ${FW}/dsp)

# What is left of the CATHODE DSP fork (firmware/CMakeLists.txt DSP_FX_SRCS): the AMP, COMP and REVERB effects' cores and what they use.
add_library(fw_dsp STATIC ${FORK_DSP}/src/GampEffect.cpp ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/EnvelopeFollower.cpp
    ${FORK_DSP}/src/Svf.cpp)
target_include_directories(fw_dsp PUBLIC "${FORK_DSP}/include" PRIVATE ${FW}/src)   # src: core/Cold.h
target_compile_definitions(fw_dsp PUBLIC NEMESIS_FORK_EXACT=1 NEMESIS_FORK_APPROX=1 NEMESIS_FORK_MAX_VOICES=8 DSP_IS_FORK=1)

option(DBOY_BOW "BOW, its presets and its Starter in the browser, as a firmware with the option has them" OFF)
if(DBOY_BOW)
    add_compile_definitions(DBOY_BOW=1)
endif()
option(DBOY_RIDE "SWITCHYARD and its Starter in the browser, as a firmware with the option has them" OFF)
if(DBOY_RIDE)
    add_compile_definitions(DBOY_RIDE=1)
endif()
include(${FW}/staged.cmake)
if(STAGED_INCLUDE)
    include_directories(BEFORE ${STAGED_INCLUDE})
endif()
include(${FW}/src/sources.cmake)   # FW_APP_SRCS and FW_GFX_SRCS: the same lists as the host tests
set(FW_AUDIO ${FW}/src/audio/Sampler.cpp ${FW}/src/audio/Instrument.cpp ${FW}/src/audio/EngineLanes.cpp ${FW}/src/audio/HostRows.cpp ${FW}/src/audio/Recorder.cpp ${FW}/src/audio/SongExport.cpp ${FW}/src/audio/WaveBanks.cpp
    ${FW}/src/fx/FxDelay.cpp ${FW}/src/fx/FxReverb.cpp ${FW}/src/fx/FxPlate.cpp ${FW}/src/fx/FxSpring.cpp ${FW}/src/fx/FxChorus.cpp ${FW}/src/fx/FxComp.cpp ${FW}/src/fx/FxAmp.cpp ${FW}/src/fx/FxSection.cpp ${FW}/src/fx/Duck.cpp ${FW}/src/fx/FxPunch.cpp ${FW}/src/fx/FxLimit.cpp ${FW}/src/fx/FxTone.cpp ${FW}/src/fx/FxRepeat.cpp ${FW}/src/fx/FxTape.cpp ${FW}/src/fx/MixGrit.cpp)

# The redesign's folders: a new world, engine or lane effect is a file in its folder, picked up here with no CMake change.
file(GLOB FW_KERNELS CONFIGURE_DEPENDS ${FW}/src/core/*.cpp ${FW}/src/worlds/*.cpp ${FW}/src/engines/*.cpp ${FW}/src/fx/lane/*.cpp)

include(${CMAKE_CURRENT_SOURCE_DIR}/backdrops.cmake)   # gen/WebBackdrops.inc

# The firmware files the programs below compile alike are compiled once: half of this build was the same objects again. A file has a copy of
# its own only where it can read a definition that sets one program apart (tests/share_reach.py finds which, as for the host tests).
set(_songs ${FW_APP_SRCS} ${FW_AUDIO} ${FW_KERNELS} ${FW}/src/gfx/Canvas.cpp ${FW}/src/gfx/fonts/Fonts.cpp ${FW}/src/gfx/FontBits.cpp)   # render_song_wasm's (the world faces the sequencer links draw on the Canvas)
set(_all ${FW_APP_SRCS} ${FW_AUDIO} ${FW_GFX_SRCS} ${FW_KERNELS})
find_package(Python3 COMPONENTS Interpreter REQUIRED)
string(REPLACE ";" "\n" _lines "${_all}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share_sources.txt "${_lines}\n")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share_macros.txt "FX_HALF_RATE\nDBOY_ALL_PHRASES\nDBOY_PRESET_DIR\nDBOY_PRESET_MORE\n")   # every definition below that not all of them have
execute_process(COMMAND ${Python3_EXECUTABLE} ${ROOT}/tests/share_reach.py ${CMAKE_CURRENT_BINARY_DIR}/share_reach.cmake ${ROOT}
    ${CMAKE_CURRENT_BINARY_DIR}/share_macros.txt ${CMAKE_CURRENT_BINARY_DIR}/share_sources.txt RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "tests/share_reach.py failed")
endif()
include(${CMAKE_CURRENT_BINARY_DIR}/share_reach.cmake)
file(GLOB_RECURSE _read CONFIGURE_DEPENDS ${FW}/src/*.h ${FW}/src/*.cpp ${FORK_DSP}/include/*.h)   # an edit can change what reads what
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_read} ${ROOT}/tests/share_reach.py)
set(_every "")     # no program sets them apart
set(_page "")      # the page's two modules alike
set(_own "")       # a copy for each module
set(_song_own "")  # what render_song_wasm still compiles itself
foreach(_s ${_all})
    get_filename_component(_a ${_s} ABSOLUTE)
    string(MAKE_C_IDENTIFIER "${_a}" _id)
    if(NOT DEFINED _reach_${_id})
        message(FATAL_ERROR "tests/share_reach.py did not read ${_a}")
    endif()
    if("FX_HALF_RATE" IN_LIST _reach_${_id})
        list(APPEND _own ${_s})
    elseif(_s IN_LIST _songs AND "${_reach_${_id}}" STREQUAL "")
        list(APPEND _every ${_s})
        continue()
    else()
        list(APPEND _page ${_s})
    endif()
    if(_s IN_LIST _songs)
        list(APPEND _song_own ${_s})
    endif()
endforeach()
add_library(folly_every OBJECT ${_every})
add_library(folly_page OBJECT ${_page})
foreach(t folly_every folly_page)
    target_include_directories(${t} PRIVATE ${FW}/src)
    target_link_libraries(${t} PRIVATE fw_dsp)
    target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
endforeach()

# The instrument for the browser: one module for a Web Worker (web/www/engine-worker.js); the page, the worklet and the data are in web/www.
add_executable(drumboy ${CMAKE_CURRENT_SOURCE_DIR}/src/web_api.cpp ${_own} $<TARGET_OBJECTS:folly_page> $<TARGET_OBJECTS:folly_every>)
target_include_directories(drumboy PRIVATE ${FW}/src ${ROOT}/tests/app ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(drumboy PRIVATE fw_dsp)
target_compile_options(drumboy PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(drumboy PRIVATE -sMODULARIZE=1 -sEXPORT_NAME=createDrumboy -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=2MB
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString -sEXPORTED_FUNCTIONS=_malloc,_free)
set_target_properties(drumboy PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/www)

# The same instrument with the reverb and delay cores at half the sample rate (src/fx/FxUtil.h, FX_HALF_RATE): the page switches between the two modules to hear what it costs in sound.
add_executable(drumboy_hr ${CMAKE_CURRENT_SOURCE_DIR}/src/web_api.cpp ${_own} $<TARGET_OBJECTS:folly_page> $<TARGET_OBJECTS:folly_every>)
target_include_directories(drumboy_hr PRIVATE ${FW}/src ${ROOT}/tests/app ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(drumboy_hr PRIVATE fw_dsp)
target_compile_definitions(drumboy_hr PRIVATE FX_HALF_RATE=1)
# The browser has no card, so every factory phrase is in the module, as the backdrops are (the board reads the ones that are not built in off its card).
foreach(t drumboy drumboy_hr folly_page)
    target_compile_definitions(${t} PRIVATE DBOY_ALL_PHRASES=1)
endforeach()
target_compile_options(drumboy_hr PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(drumboy_hr PRIVATE -sMODULARIZE=1 -sEXPORT_NAME=createDrumboy -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=2MB
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString -sEXPORTED_FUNCTIONS=_malloc,_free)
set_target_properties(drumboy_hr PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/www)

# The null test: the host's render_song, compiled to WebAssembly and run in Node against the repo's files (web/check_web.sh compares its WAV with the native one).
set(PRESETS ${ROOT}/content)
add_executable(render_song_wasm ${ROOT}/tests/app/render_song.cpp ${_song_own} $<TARGET_OBJECTS:folly_every>)
target_include_directories(render_song_wasm PRIVATE ${FW}/src)
target_link_libraries(render_song_wasm PRIVATE fw_dsp)
target_compile_definitions(render_song_wasm PRIVATE
    DBOY_PRESET_DIR="${PRESETS}/presets"
    DBOY_PRESET_MORE="${PRESETS}/presets2:${PRESETS}/synthwave:${PRESETS}/techno:${PRESETS}/synthpop:${PRESETS}/trance:${PRESETS}/ebm:${PRESETS}/royksopp:${PRESETS}/delerium:${PRESETS}/voice")
target_compile_options(render_song_wasm PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(render_song_wasm PRIVATE -sNODERAWFS=1 -sENVIRONMENT=node -sINITIAL_MEMORY=256MB -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
