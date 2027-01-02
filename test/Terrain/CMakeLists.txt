# ============================================================================
# Terrain Unit Tests
# Tests for terrain elevation data and tile management
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        ScriptedTerrainDataMonitor.h
        TerrariumImage.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

qt_add_resources(
    QGCUnitTests "TerrainTest_res"
    PREFIX "/unittest"
    FILES
        TerrainTile_13_1590_3188.png
        TerrainTile_13_1590_3189.png
        TerrainTile_13_1591_3188.png
        TerrainTile_13_1591_3189.png
        TerrainTile_13_558_3635.png
)

add_qgc_test_suites(
    TerrainDataMonitorTest
    LIGHTWEIGHT
        TerrainClearanceTest
        TerrainSightTest
        TerrainTileTest
    LABELS Unit Terrain
)
add_qgc_test_suites(
    TerrainElevationTest
    TerrainTileLoaderTest
    LABELS Integration Terrain
)
