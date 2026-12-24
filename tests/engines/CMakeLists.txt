# The engines folder on its own, host only: the tests and the cost bench (bench/engine_cost.cpp). cmake -S tests/engines -B tests/engines/build
# CI runs the same tests from tests/kernels.cmake, on the host and in WASM under node against the host goldens.
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dboy_engine_tests CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        add_compile_options(-mfma)
    endif()
    add_compile_options(-ffp-contract=off)   # as tests/CMakeLists.txt
    enable_testing()
endif()

get_filename_component(DBOY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ENG ${DBOY_ROOT}/firmware/src/engines)
file(GLOB ENGINE_SRCS CONFIGURE_DEPENDS "${ENG}/*.cpp")
list(APPEND ENGINE_SRCS ${DBOY_ROOT}/firmware/src/app/SampleLib.cpp ${DBOY_ROOT}/firmware/src/audio/WaveBanks.cpp)   # Grain plays the sample library; PRISM's test loads card banks

foreach(_e drum metal fm modal string prism grain listen_law)
    add_executable(${_e}_test test_${_e}.cpp ${ENGINE_SRCS})
    target_include_directories(${_e}_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${DBOY_ROOT}/firmware/src ${DBOY_ROOT}/firmware/dsp/include)
    target_compile_options(${_e}_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME ${_e} COMMAND ${_e}_test)
endforeach()

# The cost bench and the audition WAV (bench/engine_cost.cpp): not a test.
add_executable(engine_cost ${DBOY_ROOT}/bench/engine_cost.cpp ${ENGINE_SRCS})
target_include_directories(engine_cost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${DBOY_ROOT}/firmware/src ${DBOY_ROOT}/firmware/dsp/include)
