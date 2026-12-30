# ============================================================================
# Vehicle Parameters Subsystem
# Parameter loading, caching and writing, and the controller for setup pages
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        BulkRefreshJob.cc
        BulkRefreshJob.h
        FactPanelController.cc
        FactPanelController.h
        ParameterManager.cc
        ParameterManager.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
