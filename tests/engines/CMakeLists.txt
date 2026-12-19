# The engines folder (firmware/src/engines): pure kernels and the COLOUR stage, tested on the host and, unchanged, in WASM under node.
# Built from tests/CMakeLists.txt (add_subdirectory(engines), S00 #118) or on its own: cmake -S tests/engines -B tests/engines/build
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dboy_engine_tests CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT EMSCRIPTEN)
        add_compile_options(-mfma)   # as tests/CMakeLists.txt: the target contracts a*b+c
    endif()
    enable_testing()
endif()

get_filename_component(DBOY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ENG ${DBOY_ROOT}/firmware/src/engines)
file(GLOB ENGINE_SRCS CONFIGURE_DEPENDS "${ENG}/*.cpp")

add_executable(drum_test test_drum.cpp ${ENGINE_SRCS})
target_include_directories(drum_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${DBOY_ROOT}/firmware/src ${DBOY_ROOT}/firmware/dsp/include)
target_compile_options(drum_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(EMSCRIPTEN)
    target_link_options(drum_test PRIVATE -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1)   # reads the goldens straight off the disk under node
endif()
add_test(NAME drum COMMAND drum_test)

# The cost bench and the audition WAV (bench/engine_cost.cpp): not a test.
if(NOT EMSCRIPTEN)
    add_executable(engine_cost ${DBOY_ROOT}/bench/engine_cost.cpp ${ENGINE_SRCS})
    target_include_directories(engine_cost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${DBOY_ROOT}/firmware/src ${DBOY_ROOT}/firmware/dsp/include)
endif()
