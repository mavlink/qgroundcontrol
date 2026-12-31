# ============================================================================
# QGroundControl Module Library
# ============================================================================

qt_add_library(QGroundControlModule STATIC)

# ----------------------------------------------------------------------------
# QML Resources
# ----------------------------------------------------------------------------
set_source_files_properties(
    MainWindow/MainWindow.qml
    PROPERTIES
        QT_RESOURCE_ALIAS MainWindow.qml
)

qgc_add_qml_module(
    QGroundControlModule
    URI QGroundControl
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        MainWindow/MainWindow.qml
        MainWindow/MainWindowSavedState.qml
    IMPORTS
        QGC
    NO_PLUGIN
)

if(IOS)
    set(QGC_NO_SERIAL_LINK
        ON
        CACHE BOOL "Disable serial port communication" FORCE
    )
endif()

# ============================================================================
# Subdirectories
# ============================================================================

# Vehicle and the firmware and autopilot base classes share one model.
qt_add_library(QGCVehicle STATIC)

# Core subsystems
add_subdirectory(ADSB)
add_subdirectory(AnalyzeView)
add_subdirectory(API)
add_subdirectory(AutoPilotPlugins)
add_subdirectory(Camera)
add_subdirectory(Comms)
add_subdirectory(FactSystem)
add_subdirectory(FirmwarePlugin)
add_subdirectory(FlyView)
add_subdirectory(FlightMap)
add_subdirectory(GeoMap)
add_subdirectory(FollowMe)
add_subdirectory(Gimbal)
add_subdirectory(GPS)
add_subdirectory(Utilities)
# Must be added after Utilities — links QGCLogging/QGCFileSystem/QGCNetwork/QGCCompression.
add_subdirectory(LogManager)
add_subdirectory(Joystick)
add_subdirectory(MAVLink)
add_subdirectory(MissionManager)
add_subdirectory(PlanView)
add_subdirectory(QmlControls)
add_subdirectory(Settings)
add_subdirectory(Terrain)
add_subdirectory(AppSettings)
add_subdirectory(FirstRunPromptDialogs)
add_subdirectory(Toolbar)
add_subdirectory(Vehicle)
add_subdirectory(VideoManager)

# Platform-specific
add_subdirectory(Android)

# Qt plugins
add_subdirectory(MapTiles)

# ============================================================================
# Main Application Sources
# ============================================================================

target_sources(
    QGCAppStartup
    PRIVATE
        QGCApplication.cc
        QGCApplication.h
        QGCVersionCheck.cc
        QGCVersionCheck.h
)

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        main.cc
)
qgc_link_core(${CMAKE_PROJECT_NAME})

# ----------------------------------------------------------------------------
# Include Directories
# ----------------------------------------------------------------------------
target_include_directories(
    QGCCore
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_BINARY_DIR}
)

# ============================================================================
# Link Libraries
# ============================================================================

# Public, because Qt finds the plugins that a program needs (to deploy, or to link where Qt is static) through these.
target_link_libraries(
    QGCCore
    PUBLIC
        # Qt6 Core
        Qt6::Graphs
        Qt6::Concurrent
        Qt6::Core
        Qt6::CorePrivate
        Qt6::Gui
        Qt6::GuiPrivate
        Qt6::HttpServer
        Qt6::Network
        Qt6::StateMachine
        Qt6::Svg
        Qt6::Xml
        # Qt6 QML/Quick
        Qt6::Qml
        Qt6::QmlIntegration
        Qt6::Quick
        Qt6::Quick3D
        Qt6::QuickControls2
        Qt6::QuickVectorImage
        # Qt6 Positioning
        Qt6::Positioning
        Qt6::Sql
        # Qt6 Multimedia
        Qt6::Multimedia
    PRIVATE
        # QGCFileDialogController uses QQuickAbstractDialog, whose popup needs Qt Quick's private headers.
        Qt6::QuickPrivate
        Qt6::QuickDialogs2Private
        Qt6::QuickDialogs2UtilsPrivate
        Qt6::QuickTemplates2Private
        # QGC Modules
        AnalyzeViewModule
        AppSettingsModule
        AutoPilotPluginsCommonModule
        FactControlsModule
        FirstRunPromptDialogsModule
        FlyViewModule
        FlightMapModule
        GeoMapModule
        PlanViewModule
        QGroundControlControlsModule
        QGroundControlModule
        ToolbarModule
        VehicleSetupModule
)

# ----------------------------------------------------------------------------
# Optional/Conditional Modules
# ----------------------------------------------------------------------------
target_link_libraries(QGCCore PRIVATE AutoPilotPluginsAPMModule)
target_link_libraries(QGCCore PRIVATE AutoPilotPluginsBetaflightModule)
target_link_libraries(QGCCore PRIVATE AutoPilotPluginsPX4Module)

# ============================================================================
# Compile Definitions
# ============================================================================

# Application metadata (version macros provided via generated qgc_version.h)
target_compile_definitions(QGCCore PUBLIC $<$<NOT:$<BOOL:${QGC_STABLE_BUILD}>>:QGC_DAILY_BUILD>)

target_compile_definitions(QGCCore PUBLIC $<$<AND:$<NOT:$<CONFIG:Release>>,$<BOOL:${QGC_DEBUG_QML}>>:QT_QML_DEBUG>)

# ============================================================================
# Target Properties
# ============================================================================

set_target_properties(
    QGCCore
    PROPERTIES
        QT_RESOURCE_PREFIX "/qml"
)

# Helper STATIC libs declare their own tailored PCH; REUSE_FROM is impractical
# because clang's PCH validator requires matching link-set-derived defines.
target_precompile_headers(QGCCore PRIVATE pch.h)

# Keep the PCH small for ccache. Unity builds have too few translation units per library to amortize it.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang"
   AND NOT MSVC
   AND NOT QGC_UNITY_BUILD
)
    foreach(_target IN ITEMS QGCGPS QGCSettings QGCVehicle QGCVehicleFacts)
        target_precompile_headers(
            ${_target}
            PRIVATE
                <chrono>
                <optional>
                <QtCore/QList>
                <QtCore/QObject>
                <QtCore/QString>
                <QtCore/QVariant>
        )
    endforeach()
    foreach(_target IN ITEMS QGCGPS QGCVehicle)
        target_precompile_headers(
            ${_target}
            PRIVATE
                <QtCore/QLoggingCategory>
                <QtPositioning/QGeoCoordinate>
        )
    endforeach()
    foreach(_target IN ITEMS QGCVehicle QGCVehicleFacts)
        target_precompile_headers(
            ${_target}
            PRIVATE
                <QtCore/QTimer>
                <MAVLinkLib.h>
        )
    endforeach()
endif()

# Side-effect-free (no qt_add_qml_module / qt_add_resources / static-init registration) — link-interface
# pruning is safe.
set_target_properties(
    QGCFileSystem
    QGCSensors
    QGCAudio
    PROPERTIES
        OPTIMIZE_DEPENDENCIES ON
)

# ============================================================================
# Custom Build Configuration
# ============================================================================

if(QGC_CUSTOM_BUILD)
    if(CUSTOM_QT_COMPONENTS)
        find_package(Qt6 REQUIRED COMPONENTS ${CUSTOM_QT_COMPONENTS})
    endif()

    if(CUSTOM_SOURCES)
        target_sources(
            QGCCore
            PRIVATE
                ${CUSTOM_SOURCES}
        )
    endif()

    if(CUSTOM_LIBRARIES)
        target_link_libraries(QGCCore PRIVATE ${CUSTOM_LIBRARIES})
    endif()

    if(CUSTOM_INCLUDE_DIRECTORIES)
        target_include_directories(QGCCore PUBLIC ${CUSTOM_INCLUDE_DIRECTORIES})
    endif()

    if(CUSTOM_DEFINITIONS)
        target_compile_definitions(QGCCore PUBLIC ${CUSTOM_DEFINITIONS})
        target_compile_definitions(QGCSettings PRIVATE ${CUSTOM_DEFINITIONS})
    endif()

    message(STATUS "QGC: Custom build configuration applied")
endif()

qgc_configure_local_targets()
