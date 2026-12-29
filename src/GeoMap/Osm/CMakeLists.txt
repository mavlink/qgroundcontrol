# ============================================================================
# Buildings from OpenStreetMap files
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        OsmBuildings.cc
        OsmBuildings.h
        OsmParserThread.cc
        OsmParserThread.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
