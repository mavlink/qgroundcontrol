# ============================================================================
# MapTiles Unit Tests
# Tests for tile cache database operations
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    MapProviderTest
    QGCCacheWorkerTest
    QGCCachedTileSetTest
    QGCMapEngineManagerTest
    LIGHTWEIGHT
        QGCTileCacheDatabaseTest
        QGCTileSetTest
        UrlFactoryTest
    LABELS Unit
)
