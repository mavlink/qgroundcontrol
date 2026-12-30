# ============================================================================
# Terrain Module
# Terrain heights from the QGC terrain tiles
# ============================================================================

target_sources(
    QGCCore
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

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
