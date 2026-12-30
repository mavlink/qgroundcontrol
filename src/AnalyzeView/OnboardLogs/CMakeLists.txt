# ============================================================================
# Onboard Logs Module
# Onboard log list and download functionality
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        OnboardLogController.cc
        OnboardLogController.h
        OnboardLogEntry.cc
        OnboardLogEntry.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
