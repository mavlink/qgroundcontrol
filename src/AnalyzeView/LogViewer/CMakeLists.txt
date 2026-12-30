# ============================================================================
# Unified Log Viewer Module
# Shared shell for .tlog, .bin (DataFlash), and .ulg (PX4 ULog) log workflows
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        APMDataFlash/APMDataFlashLogParser.cc
        APMDataFlash/APMDataFlashLogParser.h
        APMDataFlash/LogViewerDataFlashParser.cc
        APMDataFlash/LogViewerDataFlashParser.h
        LogFileParser.cc
        LogFileParser.h
        LogParseResultPrivate.h
        LogViewerController.cc
        LogViewerController.h
        LogViewerParamMetaData.cc
        LogViewerParamMetaData.h
        PX4ULog/ULogFullHandler.cc
        PX4ULog/ULogFullHandler.h
        PX4ULog/LogViewerULogParser.cc
        PX4ULog/LogViewerULogParser.h
)

# Shares file-local helper names with APMDataFlashLogParser.cc, so it cannot share a unity unit.
set_source_files_properties(
    APMDataFlash/LogViewerDataFlashParser.cc
    TARGET_DIRECTORY
    QGCCore
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(
    QGCCore
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/APMDataFlash
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4ULog
)

# ----------------------------------------------------------------------------
# QML Module for Log Viewer UI components
# ----------------------------------------------------------------------------
qt_add_library(LogViewerModule STATIC)

qgc_add_qml_module(
    LogViewerModule
    URI QGroundControl.LogViewer
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        LogViewerAltChart.qml
        LogViewerBaseChart.qml
        LogViewerChart.qml
        LogViewerCursorPopup.qml
        LogViewerFieldsPanel.qml
        LogViewerMap.qml
        LogViewerMessagesTab.qml
        LogViewerParametersTab.qml
    NO_PLUGIN
)

target_link_libraries(QGCCore PRIVATE LogViewerModule)

qgc_configure_local_targets()
