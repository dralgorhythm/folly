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
add_library(fw_dsp STATIC ${FORK_DSP}/src/GampEffect.cpp ${FORK_DSP}/src/CompEffect.cpp ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/EnvelopeFollower.cpp
    ${FORK_DSP}/src/Oversampler.cpp ${FORK_DSP}/src/Svf.cpp)
target_include_directories(fw_dsp PUBLIC "${FORK_DSP}/include" PRIVATE ${FW}/src)   # src: core/Cold.h
target_compile_definitions(fw_dsp PUBLIC NEMESIS_FORK_EXACT=1 NEMESIS_FORK_APPROX=1 NEMESIS_FORK_MAX_VOICES=8 DSP_IS_FORK=1)

include(${FW}/src/sources.cmake)   # FW_APP_SRCS and FW_GFX_SRCS: the same lists as the host tests
set(FW_AUDIO ${FW}/src/audio/Sampler.cpp ${FW}/src/audio/Instrument.cpp ${FW}/src/audio/EngineLanes.cpp ${FW}/src/audio/HostRows.cpp ${FW}/src/audio/Recorder.cpp ${FW}/src/audio/SongExport.cpp ${FW}/src/audio/WaveBanks.cpp
    ${FW}/src/fx/FxDelay.cpp ${FW}/src/fx/FxReverb.cpp ${FW}/src/fx/FxPlate.cpp ${FW}/src/fx/FxSpring.cpp ${FW}/src/fx/FxChorus.cpp ${FW}/src/fx/FxComp.cpp ${FW}/src/fx/FxAmp.cpp ${FW}/src/fx/FxSection.cpp ${FW}/src/fx/Duck.cpp ${FW}/src/fx/FxPunch.cpp ${FW}/src/fx/FxLimit.cpp ${FW}/src/fx/FxRepeat.cpp ${FW}/src/fx/FxTape.cpp)

# The redesign's folders: a new world or engine is a file in its folder, picked up here with no CMake change.
file(GLOB FW_KERNELS CONFIGURE_DEPENDS ${FW}/src/core/*.cpp ${FW}/src/worlds/*.cpp ${FW}/src/engines/*.cpp)

# The world backdrops (gfx/Backdrop.h): the board reads them off the card at boot; the browser has no card, so the same baked bytes go into the
# module (V01's rule: otherwise the web screens and the demo differ from the board). Named by world (fireflies.nbd is the world "Fireflies").
file(GLOB WEB_BACKDROPS CONFIGURE_DEPENDS ${ROOT}/tests/board/backdrops/*.nbd)
set(WEB_BD_INC ${CMAKE_CURRENT_BINARY_DIR}/gen/WebBackdrops.inc)
set(_bd "")
set(_rows "")
set(_i 0)
foreach(f ${WEB_BACKDROPS})
    get_filename_component(_name ${f} NAME_WE)
    file(READ ${f} _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(APPEND _bd "static const uint8_t kBackdrop${_i}[] = {${_bytes}};\n")
    string(APPEND _rows "{\"${_name}\", kBackdrop${_i}, sizeof(kBackdrop${_i})},\n")
    math(EXPR _i "${_i} + 1")
endforeach()
string(APPEND _bd "static const WebBackdrop kWebBackdrops[] = {\n${_rows}};\n")
file(CONFIGURE OUTPUT ${WEB_BD_INC} CONTENT "${_bd}" @ONLY)

# The instrument for the browser: one module for a Web Worker (web/www/engine-worker.js); the page, the worklet and the data are in web/www.
add_executable(drumboy ${CMAKE_CURRENT_SOURCE_DIR}/src/web_api.cpp ${FW_APP_SRCS} ${FW_AUDIO} ${FW_GFX_SRCS} ${FW_KERNELS})
target_include_directories(drumboy PRIVATE ${FW}/src ${ROOT}/tests/app ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(drumboy PRIVATE fw_dsp)
target_compile_options(drumboy PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(drumboy PRIVATE -sMODULARIZE=1 -sEXPORT_NAME=createDrumboy -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=2MB
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString -sEXPORTED_FUNCTIONS=_malloc,_free)
set_target_properties(drumboy PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/www)

# The same instrument with the reverb and delay cores at half the sample rate (src/fx/FxUtil.h, FX_HALF_RATE): the page switches between the two modules to hear what it costs in sound.
add_executable(drumboy_hr ${CMAKE_CURRENT_SOURCE_DIR}/src/web_api.cpp ${FW_APP_SRCS} ${FW_AUDIO} ${FW_GFX_SRCS} ${FW_KERNELS})
target_include_directories(drumboy_hr PRIVATE ${FW}/src ${ROOT}/tests/app ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(drumboy_hr PRIVATE fw_dsp)
target_compile_definitions(drumboy_hr PRIVATE FX_HALF_RATE=1)
# The browser has no card, so every factory phrase is in the module, as the backdrops are (the board reads the ones that are not built in off its card).
foreach(t drumboy drumboy_hr)
    target_compile_definitions(${t} PRIVATE DBOY_ALL_PHRASES=1)
endforeach()
target_compile_options(drumboy_hr PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(drumboy_hr PRIVATE -sMODULARIZE=1 -sEXPORT_NAME=createDrumboy -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=2MB
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString -sEXPORTED_FUNCTIONS=_malloc,_free)
set_target_properties(drumboy_hr PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/www)

# The null test: the host's render_song, compiled to WebAssembly and run in Node against the repo's files (web/check_web.sh compares its WAV with the native one).
set(PRESETS ${ROOT}/content)
add_executable(render_song_wasm ${ROOT}/tests/app/render_song.cpp ${FW_APP_SRCS} ${FW_AUDIO} ${FW_KERNELS} ${FW}/src/gfx/Canvas.cpp ${FW}/src/gfx/fonts/Fonts.cpp ${FW}/src/gfx/FontBits.cpp)   # (the world faces the sequencer links draw on the Canvas)
target_include_directories(render_song_wasm PRIVATE ${FW}/src)
target_link_libraries(render_song_wasm PRIVATE fw_dsp)
target_compile_definitions(render_song_wasm PRIVATE
    DBOY_PRESET_DIR="${PRESETS}/presets"
    DBOY_PRESET_MORE="${PRESETS}/presets2:${PRESETS}/synthwave:${PRESETS}/techno:${PRESETS}/synthpop:${PRESETS}/trance:${PRESETS}/ebm:${PRESETS}/royksopp:${PRESETS}/delerium:${PRESETS}/voice")
target_compile_options(render_song_wasm PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(render_song_wasm PRIVATE -sNODERAWFS=1 -sENVIRONMENT=node -sINITIAL_MEMORY=256MB -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
