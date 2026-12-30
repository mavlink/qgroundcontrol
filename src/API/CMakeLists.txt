# ============================================================================
# API Module
# Core plugin architecture and QML component interfaces
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        QGCCorePlugin.cc
        QGCCorePlugin.h
        QGCOptions.cc
        QGCOptions.h
        QmlComponentInfo.cc
        QmlComponentInfo.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
