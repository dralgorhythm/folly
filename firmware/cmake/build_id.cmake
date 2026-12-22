# Writes OUT, the source file with the commit this build is made from (src/board/BuildId.h). Run at every build; the file changes only when the commit does.
#   cmake -DROOT=<repository> -DOUT=<file> -P build_id.cmake
# A source package has no git: `git archive` writes the commit into .commit (.gitattributes), so its image is the tag's, byte for byte.
file(STRINGS ${ROOT}/.commit _id LIMIT_COUNT 1)
set(_changed "")
if(NOT _id MATCHES "^[0-9a-f]+$")
    set(_id "unknown")
    execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY ${ROOT} OUTPUT_VARIABLE _head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _failed)
    if(NOT _failed)
        set(_id ${_head})
        execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY ${ROOT} OUTPUT_VARIABLE _edits ERROR_QUIET)
        if(NOT "${_edits}" STREQUAL "")
            set(_changed "+")
        endif()
    endif()
endif()
string(SUBSTRING "${_id}" 0 12 _id)
file(CONFIGURE OUTPUT ${OUT} CONTENT "#include \"board/BuildId.h\"\nnamespace board { extern const char kBuildId[kBuildIdBytes] = \"${_id}${_changed}\"; }\n" @ONLY)
