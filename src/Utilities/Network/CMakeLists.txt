add_subdirectory(IO)
add_subdirectory(Client)

qt_add_library(
    QGCNetwork STATIC
    QGCCachedFileDownload.cc
    QGCCachedFileDownload.h
    QGCFileDownload.cc
    QGCFileDownload.h
    QGCNetworkAvailabilityMonitor.cc
    QGCNetworkAvailabilityMonitor.h
    QGCNetworkHelper.cc
    QGCNetworkHelper.h
)

target_include_directories(QGCNetwork PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(
    QGCNetwork
    PUBLIC
        QGCNetworkIO
        QGCNetworkClient
        Qt6::Core
        Qt6::Network
    PRIVATE
        Qt6::HttpServer
        QGCCompression
        QGCFileSystem
        QGCLoggingCategory
)

target_precompile_headers(
    QGCNetwork
    PRIVATE
        <QtCore/QObject>
        <QtCore/QString>
        <QtCore/QByteArray>
        <QtCore/QUrl>
        <QtNetwork/QNetworkReply>
)

target_link_libraries(QGCCore PRIVATE QGCNetwork)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
