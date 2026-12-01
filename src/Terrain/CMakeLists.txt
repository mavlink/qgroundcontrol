# ============================================================================
# Terrain Module
# Terrain heights from the QGC terrain tiles
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        TerrainDataMonitor.cc
        TerrainDataMonitor.h
        TerrainElevation.cc
        TerrainElevation.h
        TerrainRequest.h
        TerrainTile.cc
        TerrainTile.h
        TerrainTileLoader.cc
        TerrainTileLoader.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
