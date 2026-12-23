# The CATHODE reference (host only, #368): the retired engine as it stood at the removal, kept so tools/prism_translate can still grade
# PRISM against it and tools/cathode_migrate.py can re-migrate the card library as PRISM grows. tests/ref/dsp is the DSP fork with
# Plaits (licences: THIRD_PARTY_NOTICES.md), tests/ref/src the lean voice, the patch map, the wave store, the C3 row and the app files
# that still knew CATHODE (its presets, factory lanes and pages, as at the removal); tests/ref/content the CATHODE card presets. Nothing
# else links it: tools/check_ref.py fails if firmware/, web/ or any other target here names tests/ref.
set(REF ${CMAKE_CURRENT_SOURCE_DIR}/ref)
file(GLOB REF_DSP_SRCS CONFIGURE_DEPENDS "${REF}/dsp/src/*.cpp")
file(GLOB_RECURSE REF_DSP_PLAITS CONFIGURE_DEPENDS "${REF}/dsp/thirdparty/plaits/*.cc")
add_library(cathode_ref_dsp STATIC ${REF_DSP_SRCS} ${REF_DSP_PLAITS})
target_include_directories(cathode_ref_dsp PUBLIC "${REF}/dsp/include" "${REF}/dsp/thirdparty/plaits")
target_compile_definitions(cathode_ref_dsp PUBLIC NEMESIS_FORK_EXACT=1 NEMESIS_FORK_APPROX=1 NEMESIS_FORK_MAX_VOICES=8 DSP_IS_FORK=1)
set_source_files_properties(${REF_DSP_PLAITS} PROPERTIES COMPILE_OPTIONS -w)

# The CATHODE -> PRISM translator and its grade (#366, N-C3): offline, not a test (tools/prism_translate.cpp says how to run it).
file(GLOB REF_ENGINES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src/engines/*.cpp)
add_executable(prism_translate ../tools/prism_translate.cpp ../firmware/src/app/OldSynth.cpp ../firmware/src/app/DemoSet.cpp ${REF}/src/lean/LeanPart.cpp ${REF}/src/lean/LeanEngine.cpp
    ${REF}/src/audio/PatchMap.cpp ${REF}/src/audio/WaveStore.cpp ${REF}/src/engines/Cathode.cpp ../firmware/src/audio/HostRows.cpp ../firmware/src/audio/WaveBanks.cpp
    ${REF}/src/app/Params.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ${REF}/src/app/CostBridge.cpp
    ../firmware/src/app/Model.cpp ../firmware/src/app/FactoryKits.cpp ${REF}/src/app/FactoryProjects.cpp ${REF_ENGINES} ${FW_LANE_FX_SRCS})
target_include_directories(prism_translate PRIVATE ${REF}/src ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)   # the reference's app files (as they were at the removal) before the firmware's
target_link_libraries(prism_translate PRIVATE cathode_ref_dsp)
target_compile_definitions(prism_translate PRIVATE DBOY_OLD_SYNTH_GAPS=1 DBOY_COST_LEAN=1 DBOY_WTP_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../content/data/wtp" DBOY_BANKS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../content/data/banks/BANKS.NPK")
target_compile_options(prism_translate PRIVATE -Wall -Wextra -Wno-unused-parameter)

# What a build before the factory's second range of preset numbers does with one (#1490): the old library code reads today's files. It links none of the reference's DSP.
add_executable(old_build_presets_test app/test_old_build_presets.cpp ${REF}/src/app/Params.cpp ${REF}/src/engines/Cathode.cpp ../firmware/src/app/OldSynth.cpp ../firmware/src/app/FxParams.cpp ../firmware/src/app/WaveLib.cpp ../firmware/src/app/SampleLib.cpp ${REF_ENGINES} ${FW_LANE_FX_SRCS})
target_include_directories(old_build_presets_test PRIVATE ${REF}/src ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/src)
target_compile_options(old_build_presets_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME old_build_presets COMMAND old_build_presets_test)

# The wave pyramids the reference reads (content/data/wtp, gitignored): tools/cathode_migrate.py makes them on first run.
add_executable(wt_pyramid ${REF}/tools/wt_pyramid.cpp)
target_link_libraries(wt_pyramid PRIVATE cathode_ref_dsp)
target_compile_options(wt_pyramid PRIVATE -Wall -Wextra)
