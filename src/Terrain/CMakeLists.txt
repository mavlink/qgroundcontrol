# ============================================================================
# Terrain Module
# Provides terrain elevation data and queries using Copernicus data
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        Providers/TerrainQueryCopernicus.cc
        Providers/TerrainQueryCopernicus.h
        Providers/TerrainTileCopernicus.cc
        Providers/TerrainTileCopernicus.h
        TerrainDataMonitor.cc
        TerrainDataMonitor.h
        TerrainQuery.cc
        TerrainQuery.h
        TerrainQueryInterface.cc
        TerrainQueryInterface.h
        TerrainTile.cc
        TerrainTile.h
        TerrainTileManager.cc
        TerrainTileManager.h
)

target_include_directories(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Providers
)
