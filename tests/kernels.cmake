# The redesign's folders (firmware/src/core, worlds, engines): every tests/<folder>/test_*.cpp is its own test, built
# with core's sources and its own folder's, so a new world or engine adds files in its folders and touches no CMake.
# Included by tests/CMakeLists.txt for the host and, alone, for WASM (emcmake): one list, so the two builds can't drift.
foreach(_dir core worlds engines)
    file(GLOB _srcs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/core/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/${_dir}/*.cpp)
    if(_dir STREQUAL "worlds" OR _dir STREQUAL "engines")   # a world's face and an engine's live graph draw through gfx::Canvas
        list(APPEND _srcs ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/Canvas.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/fonts/Fonts.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/gfx/FontBits.cpp)
    endif()
    if(_dir STREQUAL "engines")   # PRISM's tests load card banks (the store's main-loop half; the engine reads through its inline Ref)
        list(APPEND _srcs ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/audio/WaveBanks.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/app/SampleLib.cpp)   # (and Grain plays the sample library)
    endif()
    list(REMOVE_DUPLICATES _srcs)
    file(GLOB _tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/test_*.cpp)
    foreach(_t ${_tests})
        get_filename_component(_n ${_t} NAME_WE)
        set(_exe ${_dir}_${_n})
        add_executable(${_exe} ${_t} ${_srcs})
        target_include_directories(${_exe} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
        target_compile_definitions(${_exe} PRIVATE DBOY_CORE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/core/fixtures")
        target_compile_options(${_exe} PRIVATE -Wall -Wextra -Wno-unused-parameter)
        if(_dir STREQUAL "engines")
            target_link_libraries(${_exe} PRIVATE fw_dsp_config)   # the fork's headers and defines; a kernel links none of its code
        endif()
        if(EMSCRIPTEN)   # node reads the goldens and fixtures straight off the disk; main's return is the exit code
            target_link_options(${_exe} PRIVATE -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1)
        endif()
        add_test(NAME ${_exe} COMMAND ${_exe})
    endforeach()
endforeach()
