# ============================================================================
# Map Tiles Module
# Map tile providers and caching engine
# ============================================================================

qt_add_library(
    QGCMapTiles STATIC
    Providers/BingMapProvider.cpp
    Providers/ElevationMapProvider.cpp
    Providers/EsriMapProvider.cpp
    Providers/GenericMapProvider.cpp
    Providers/GoogleMapProvider.cpp
    Providers/MapboxMapProvider.cpp
    Providers/MapProvider.cpp
    Providers/TianDiTuProvider.cpp
    QGCCachedTileSet.cpp
    QGCMapEngine.cpp
    QGCMapEngineManager.cc
    QGCMapTasks.cpp
    QGCMapUrlEngine.cpp
    QGCTileCacheDatabase.cpp
    QGCTileCacheWorker.cpp
    TerrainDataMonitor.cc
)
target_sources(
    QGCMapTiles
    PUBLIC
        FILE_SET HEADERS
        FILES
            Providers/BingMapProvider.h
            Providers/ElevationMapProvider.h
            Providers/EsriMapProvider.h
            Providers/GenericMapProvider.h
            Providers/GoogleMapProvider.h
            Providers/MapboxMapProvider.h
            Providers/MapProvider.h
            Providers/TianDiTuProvider.h
            QGCCachedTileSet.h
            QGCCacheTile.h
            QGCMapEngine.h
            QGCMapEngineManager.h
            QGCMapTaskBase.h
            QGCMapTasks.h
            QGCMapUrlEngine.h
            QGCTile.h
            QGCTileCacheDatabase.h
            QGCTileCacheTypes.h
            QGCTileCacheWorker.h
            QGCTileSet.h
            TerrainDataMonitor.h
)

if(IOS)
    target_compile_definitions(QGCMapTiles PRIVATE QGC_NO_GOOGLE_MAPS)
endif()

target_link_libraries(
    QGCMapTiles
    PRIVATE
        Qt6::Gui
        Qt6::Positioning
        Qt6::Qml
        Qt6::Sql
        QGCAppMessages
        QGCCompression
        QGCDatabase
        QGCFileSystem
        QGCFormat
        QGCLogging
        QGCNetwork
        QGCObjectModels
        QGCSettings
    PUBLIC
        QGCConcurrency
        Qt6::Core
        Qt6::Network
)

target_include_directories(QGCMapTiles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Providers)

target_link_libraries(QGCCore PUBLIC QGCMapTiles)

target_precompile_headers(
    QGCMapTiles
    PRIVATE
        <QtCore/QDir>
        <QtCore/QLoggingCategory>
        <QtCore/QObject>
        <QtCore/QString>
        <QtCore/QStringList>
        <QtCore/QVariant>
        <QtNetwork/QNetworkRequest>
        <QtPositioning/QGeoCoordinate>
        <QtQml/QQmlEngine>
)

qgc_configure_local_targets()
