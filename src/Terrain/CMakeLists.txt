# ============================================================================
# Terrain Module
# Terrain heights from the QGC terrain tiles
# ============================================================================

qgc_add_module(
    SOURCES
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
