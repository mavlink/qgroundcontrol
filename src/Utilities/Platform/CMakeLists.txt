# ============================================================================
# Platform Subsystem
# Platform abstractions, single-instance guard, and signal handling
# ============================================================================

qt_add_library(
    QGCPlatform STATIC
    GraphicsSetup.cc
    Platform.cc
    RunGuard.cc
)
set_target_properties(
    QGCPlatform
    PROPERTIES
        AUTOMOC ON
)
target_sources(
    QGCPlatform
    PUBLIC
        FILE_SET HEADERS
        FILES
            GraphicsSetup.h
            Platform.h
            RunGuard.h
)

# Signal handling uses POSIX signals, not available on mobile platforms
if(NOT ANDROID AND NOT IOS)
    target_sources(
        QGCPlatform
        PRIVATE
            SignalHandler.cc
        PUBLIC
            FILE_SET HEADERS
            FILES
                SignalHandler.h
    )
endif()

# iOS-specific screen management
if(IOS)
    target_sources(
        QGCPlatform
        PRIVATE
            MobileScreenMgr.mm
        PUBLIC
            FILE_SET HEADERS
            FILES
                MobileScreenMgr.h
    )
    target_link_libraries(QGCPlatform PRIVATE "-framework UIKit")
elseif(APPLE)
    target_link_libraries(QGCPlatform PRIVATE "-framework CoreFoundation")
endif()

target_link_libraries(
    QGCPlatform
    PUBLIC Qt6::Core
    PRIVATE
        Qt6::Gui
        Qt6::GuiPrivate
        Qt6::Quick
        QGCCommandLine
        QGCLoggingCategory
        QGCVersion
)

if(IOS)
    target_link_libraries(QGCCore PRIVATE QGCPlatform)
endif()

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
