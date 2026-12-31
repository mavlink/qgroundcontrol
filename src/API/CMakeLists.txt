# ============================================================================
# API Module
# Core plugin architecture and QML component interfaces
# ============================================================================

qgc_add_module(
    SOURCES
        PluginQmlTypes.h
)

qt_add_library(
    QGCPluginAPI STATIC
    QGCCorePlugin.cc
    QGCOptions.cc
    QGCPalette.cc
    QmlComponentInfo.cc
)
target_sources(
    QGCPluginAPI
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCCorePlugin.h
            QGCOptions.h
            QGCPalette.h
            QmlComponentInfo.h
)
target_link_libraries(
    QGCPluginAPI
    PUBLIC
        Qt6::Gui
        Qt6::Qml
    PRIVATE
        QGCLoggingCategory
        QGCObjectModels
        QGCSettings
)
if(QGC_CUSTOM_BUILD)
    target_compile_definitions(QGCPluginAPI PUBLIC QGC_CUSTOM_BUILD)
endif()
if(ANDROID)
    if(QGC_NO_SERIAL_LINK)
        target_compile_definitions(QGCPluginAPI PRIVATE QGC_NO_SERIAL_LINK)
    else()
        target_link_libraries(QGCPluginAPI PRIVATE QGCAndroidSerialPort)
    endif()
endif()
target_link_libraries(QGCCore PUBLIC QGCPluginAPI)
