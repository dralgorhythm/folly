# A compile that was done before is not done again: ccache, when it is installed and nobody has chosen a launcher (CI has).
# Not CCACHE_BASEDIR, which would let a second checkout share the first one's objects: it makes __FILE__ relative, and tests find their goldens and pictures by it.
find_program(DBOY_CCACHE ccache)
if(DBOY_CCACHE AND NOT EMSCRIPTEN AND NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
    set(CMAKE_C_COMPILER_LAUNCHER ${DBOY_CCACHE})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${DBOY_CCACHE})
endif()
