# ============================================================================
# Buildings from OpenStreetMap files
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        OsmBuildings.cc
        OsmBuildings.h
        OsmParserThread.cc
        OsmParserThread.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
