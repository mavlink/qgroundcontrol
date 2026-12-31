# ============================================================================
# GeoTag Module
# Image geotagging from flight logs
# ============================================================================

qgc_add_module(
    SOURCES
        DataFlashParser.cc
        DataFlashParser.h
        GeoTagController.cc
        GeoTagController.h
        GeoTagData.h
        GeoTagImageModel.cc
        GeoTagImageModel.h
        ULogParser.cc
        ULogParser.h
)

# ----------------------------------------------------------------------------
# QML Module for GeoTag UI
# ----------------------------------------------------------------------------
qt_add_library(GeoTagModule STATIC)

qgc_add_qml_module(
    GeoTagModule
    URI QGroundControl.AnalyzeView.GeoTag
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        GeoTagPage.qml
    RESOURCES
        GeoTagIcon.svg
    NO_PLUGIN
)

target_link_libraries(GeoTagModule PRIVATE AnalyzeViewModule)
target_link_libraries(QGCCore PRIVATE GeoTagModule)
