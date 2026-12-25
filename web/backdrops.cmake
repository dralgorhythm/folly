# The world backdrops (gfx/Backdrop.h): the board reads them off the card at boot; the browser has no card, so the same baked bytes go into the
# module (V01's rule: otherwise the web screens and the demo differ from the board). Named by world (fireflies.nbd is the world "Fireflies").
# Writes gen/WebBackdrops.inc in the build folder of whoever includes this: the web build, and tests/ for the filming tool.
file(GLOB _web_nbd CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/../tests/board/backdrops/*.nbd)
file(GLOB _shore ${CMAKE_CURRENT_LIST_DIR}/../content/art/evening*.nbd ${CMAKE_CURRENT_LIST_DIR}/../content/art/finds_*.nbd ${CMAKE_CURRENT_LIST_DIR}/../content/art/porch*.nbd)
list(APPEND _web_nbd ${_shore})   # (the evening shore, which lies under HOME too, and FINDS' places)
set(_bd "")
set(_rows "")
set(_i 0)
foreach(f ${_web_nbd})
    get_filename_component(_name ${f} NAME_WE)
    file(READ ${f} _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(APPEND _bd "static const uint8_t kBackdrop${_i}[] = {${_bytes}};\n")
    string(APPEND _rows "{\"${_name}\", kBackdrop${_i}, sizeof(kBackdrop${_i})},\n")
    math(EXPR _i "${_i} + 1")
endforeach()
string(APPEND _bd "static const WebBackdrop kWebBackdrops[] = {\n${_rows}};\n")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/WebBackdrops.inc CONTENT "${_bd}" @ONLY)
