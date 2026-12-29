# The app's portable sources, for every build that is not the board (tests/, tests/play/, web/): one list per layer, so a new file in app/ or
# gfx/ is picked up here and no other CMake file changes. The board's build globs all of src/ (firmware/CMakeLists.txt).
set(_fw_src ${CMAKE_CURRENT_LIST_DIR})

# The song model and what builds a song: no panel, no screen, no sequencer. Listed, because the small tests link just this.
set(FW_MODEL_SRCS ${_fw_src}/app/Model.cpp ${_fw_src}/app/Thin.cpp ${_fw_src}/app/Deck.cpp ${_fw_src}/app/Cards.cpp ${_fw_src}/app/Clipboard.cpp ${_fw_src}/app/FactoryProjects.cpp ${_fw_src}/app/DemoSet.cpp ${_fw_src}/app/Starters.cpp ${_fw_src}/app/FactoryPhrases.cpp ${_fw_src}/app/FactoryKits.cpp
    ${_fw_src}/app/Params.cpp ${_fw_src}/app/SampleLib.cpp ${_fw_src}/app/CostBridge.cpp ${_fw_src}/app/FxParams.cpp)

# The whole app: the model, the sequencer, the panel and its pages.
file(GLOB FW_APP_SRCS CONFIGURE_DEPENDS ${_fw_src}/app/*.cpp ${_fw_src}/app/modes/*.cpp)

# What draws the screen.
file(GLOB FW_GFX_SRCS CONFIGURE_DEPENDS ${_fw_src}/gfx/*.cpp ${_fw_src}/gfx/pages/*.cpp ${_fw_src}/gfx/scenes/*.cpp ${_fw_src}/gfx/fonts/*.cpp ${_fw_src}/views/*.cpp)
list(APPEND FW_GFX_SRCS ${CMAKE_CURRENT_LIST_DIR}/audio/Strip.cpp ${CMAKE_CURRENT_LIST_DIR}/audio/Marks.cpp)   # what LIVE's page and REC's read, and what app/Spread listens with

# A lane's own effects. The registry answers for their values (engines::paramsOf), so whatever links engines/ links these; LaneRack.cpp is the instrument's.
file(GLOB FW_LANE_FX_SRCS CONFIGURE_DEPENDS ${_fw_src}/fx/lane/*.cpp)
list(REMOVE_ITEM FW_LANE_FX_SRCS ${_fw_src}/fx/lane/LaneRack.cpp)
get_filename_component(_no_amp ${_fw_src}/../../tests/fx/NoAmp.cpp ABSOLUTE)
list(APPEND FW_LANE_FX_SRCS ${_no_amp})   # (AMP plays the section's, whose DSP the small tests do without; the real one wins where it is linked)
