# ============================================================================
# Vehicle Parameters Subsystem
# Parameter loading, caching and writing, and the controller for setup pages
# ============================================================================

qgc_add_module(
    SOURCES
        BulkRefreshJob.cc
        BulkRefreshJob.h
        FactPanelController.cc
        FactPanelController.h
        ParameterManager.cc
        ParameterManager.h
        ParameterMetaData.cc
        ParameterMetaData.h
)
