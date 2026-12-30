# ============================================================================
# MAVLink Console Module
# MAVLink serial console controller
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        MAVLinkConsoleController.cc
        MAVLinkConsoleController.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
