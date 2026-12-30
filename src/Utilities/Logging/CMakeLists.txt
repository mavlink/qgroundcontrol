# Leaf lib so Compression/FileSystem/Network can PRIVATE-link without cycles.
# The heavier log UI / store / remote sink lives in ../LogManager.

add_subdirectory(Category)

qt_add_library(
    QGCLogging STATIC
    QGCLoggingCategoryManager.cc
    QGCLoggingCategoryManager.h
    LoggingCategoryModel.cc
    LoggingCategoryModel.h
)

qt_add_qml_module(
    QGCLogging
    URI QGroundControl.Logging
    VERSION 1.0
    RESOURCE_PREFIX /qml
)

target_link_libraries(
    QGCLogging
    PUBLIC
        QGCLoggingCategory
        Qt6::Core
        Qt6::Qml
        Qt6::QmlIntegration
)

target_include_directories(QGCLogging PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(QGCCore PRIVATE QGCLogging)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
