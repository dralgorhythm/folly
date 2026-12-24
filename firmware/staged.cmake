# The Starters, phrases and deck of staged options (tools/staged_content.py): their tables are made in the build directory, and that folder, in front
# of firmware/src, makes the headers find those. The firmware, the host tests and the web read this.
function(staged_tables out dir)   # the sets named after DIR, merged into DIR; `out` is DIR, or empty with no set
    set(${out} "" PARENT_SCOPE)
    if(NOT ARGN)
        return()
    endif()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    get_filename_component(_root ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.. ABSOLUTE)
    execute_process(COMMAND ${Python3_EXECUTABLE} ${_root}/tools/staged_content.py tables ${dir} ${ARGN} RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "the staged content does not go in (tools/staged_content.py says why, above)")
    endif()
    foreach(_f content/deck/cards.json content/kits/card.json content/kits/factory.json content/phrases/factory.json tools/staged_content.py tools/starters.py tools/deck.py tools/phrases.py)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_root}/${_f})
    endforeach()
    foreach(_s ${ARGN})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_root}/content/staged/${_s}/set.json)
    endforeach()
    set(${out} ${dir} PARENT_SCOPE)
endfunction()

# STAGED_INCLUDE: the folder for the options that are on in this build, empty with none
set(_sets "")
if(DBOY_BOW)
    list(APPEND _sets bow)
endif()
staged_tables(STAGED_INCLUDE ${CMAKE_BINARY_DIR}/staged ${_sets})
