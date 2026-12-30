# ============================================================================
# MapTiles Unit Tests
# Tests for tile cache database operations
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    MapProviderTest
    MapSuppliersTest
    QGCCacheWorkerTest
    QGCCachedTileSetTest
    QGCMapEngineManagerTest
    TileServerPausesTest
    LIGHTWEIGHT
        QGCTileCacheDatabaseTest
        QGCTileSetTest
        UrlFactoryTest
    LABELS Unit
)
