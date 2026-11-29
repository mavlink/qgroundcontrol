# ============================================================================
# Terrain Unit Tests
# Tests for terrain elevation data and tile management
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        ScriptedTerrainDataMonitor.h
        TerrainDataMonitorTest.cc
        TerrainDataMonitorTest.h
        TerrainQueryTest.cc
        TerrainQueryTest.h
        TerrainTileTest.cc
        TerrainTileTest.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(TerrainDataMonitorTest LABELS Unit Terrain)
add_qgc_test(TerrainQueryTest LABELS Integration Terrain)
add_qgc_test(TerrainTileTest LABELS Unit Terrain)
