cmake_minimum_required(VERSION 3.20)
project(dboy_web CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
# For size: the module is most of what a first visit loads. Against -O3 it is a fifth smaller, and the sound is the same and takes a tenth more time (1.6% of a core)
set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG")

# The Drumboy's instrument in the browser. Same sources as the host tests (tests/CMakeLists.txt): the app core, the engines, the sampler, the effects. Build with Emscripten:  emcmake cmake -S web -B build-web && cmake --build build-web
# Nothing here changes the firmware's build.
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(FW ${ROOT}/firmware)
set(FORK_DSP ${FW}/dsp)

# What is left of the CATHODE DSP fork (firmware/CMakeLists.txt DSP_FX_SRCS): the AMP and REVERB effects' cores and what they use.
add_library(fw_dsp STATIC ${FORK_DSP}/src/GampEffect.cpp ${FORK_DSP}/src/ReverbCore.cpp ${FORK_DSP}/src/Svf.cpp)
target_include_directories(fw_dsp PUBLIC "${FORK_DSP}/include" PRIVATE ${FW}/src)   # src: core/Cold.h

include(${FW}/src/sources.cmake)   # FW_APP_SRCS and FW_GFX_SRCS: the same lists as the host tests
set(FW_AUDIO ${FW}/src/audio/Sampler.cpp ${FW}/src/audio/Instrument.cpp ${FW}/src/audio/InstrumentMovers.cpp ${FW}/src/audio/EngineLanes.cpp ${FW}/src/audio/Recorder.cpp ${FW}/src/audio/SongExport.cpp ${FW}/src/audio/WaveBanks.cpp
    ${FW}/src/fx/FxDelay.cpp ${FW}/src/fx/FxReverb.cpp ${FW}/src/fx/FxPlate.cpp ${FW}/src/fx/FxSpring.cpp ${FW}/src/fx/FxChorus.cpp ${FW}/src/fx/FxComp.cpp ${FW}/src/fx/FxAmp.cpp ${FW}/src/fx/FxSection.cpp ${FW}/src/fx/Duck.cpp ${FW}/src/fx/FxPunch.cpp ${FW}/src/fx/FxLimit.cpp ${FW}/src/fx/FxTone.cpp ${FW}/src/fx/FxRepeat.cpp ${FW}/src/fx/FxTape.cpp ${FW}/src/fx/MixGrit.cpp)

# The redesign's folders: a new world, engine or lane effect is a file in its folder, picked up here with no CMake change.
file(GLOB FW_KERNELS CONFIGURE_DEPENDS ${FW}/src/core/*.cpp ${FW}/src/worlds/*.cpp ${FW}/src/engines/*.cpp ${FW}/src/fx/lane/*.cpp)

include(${CMAKE_CURRENT_SOURCE_DIR}/backdrops.cmake)   # gen/WebBackdrops.inc

# One module for a Web Worker (web/www/engine-worker.js), with the reverb and delay cores at half the sample rate as on the board (firmware/CMakeLists.txt).
# The browser has no card, so every factory phrase is in the module, as the backdrops are (the board reads the ones that are not built in off its card).
add_executable(drumboy ${CMAKE_CURRENT_SOURCE_DIR}/src/web_api.cpp ${FW_APP_SRCS} ${FW_AUDIO} ${FW_GFX_SRCS} ${FW_KERNELS})
target_include_directories(drumboy PRIVATE ${FW}/src ${ROOT}/tests/app ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_link_libraries(drumboy PRIVATE fw_dsp)
target_compile_definitions(drumboy PRIVATE FX_HALF_RATE=1 DBOY_ALL_PHRASES=1)
target_compile_options(drumboy PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(drumboy PRIVATE -sMODULARIZE=1 -sEXPORT_NAME=createDrumboy -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=96MB -sSTACK_SIZE=2MB
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString -sEXPORTED_FUNCTIONS=_malloc,_free)
set_target_properties(drumboy PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/www)
add_custom_command(TARGET drumboy POST_BUILD COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/pack.py $<TARGET_FILE_DIR:drumboy>/drumboy.wasm VERBATIM)   # what the page loads
