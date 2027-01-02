# ============================================================================
# Terrain Module
# Terrain heights from the QGC terrain tiles
# ============================================================================

qt_add_library(
    QGCTerrain STATIC
    TerrainClearance.cc
    TerrainElevation.cc
    TerrainSight.cc
    TerrainTile.cc
    TerrainTileLoader.cc
)
target_sources(
    QGCTerrain
    PUBLIC
        FILE_SET HEADERS
        FILES
            TerrainClearance.h
            TerrainElevation.h
            TerrainRequest.h
            TerrainSight.h
            TerrainTile.h
            TerrainTileLoader.h
)
target_link_libraries(
    QGCTerrain
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Positioning
    PRIVATE
        Qt6::Network
        QGCGeoMath
        QGCLoggingCategory
        QGCMapTiles
        QGCNetwork
)
target_link_libraries(QGCCore PUBLIC QGCTerrain)

qgc_configure_local_targets()
