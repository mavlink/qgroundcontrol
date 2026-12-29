# ============================================================================
# Terrain Unit Tests
# Tests for terrain elevation data and tile management
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        ScriptedTerrainDataMonitor.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

qt_add_resources(
    ${CMAKE_PROJECT_NAME} "TerrainTest_res"
    PREFIX "/unittest"
    FILES
        TerrainTile_13_558_3635.png
)

add_qgc_test_suites(
    TerrainDataMonitorTest
    LIGHTWEIGHT
    TerrainTileTest
    LABELS Unit Terrain
)
add_qgc_test_suites(
    TerrainElevationTest
    TerrainTileLoaderTest
    LABELS Integration Terrain
)
