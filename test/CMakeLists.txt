# ============================================================================
# QGroundControl Unit Tests
# ============================================================================

if(NOT QGC_BUILD_TESTING)
    return()
endif()

# ----------------------------------------------------------------------------
# Test Target
# ----------------------------------------------------------------------------
# The test program: every suite and its own main() on top of QGCCore. Nothing of it is in the application.
qt_add_executable(QGCUnitTests main.cc UnitTestList.cc UnitTestList.h)
if(NOT QGC_CUSTOM_BUILD)
    qgc_optimize_autogen_sources(QGCUnitTests)
endif()

qgc_link_core(QGCUnitTests)
add_dependencies(QGCUnitTests qgc-analysis-headers)

# Qt links a permission plugin only into a program whose Info.plist describes the use, and reads the description again
# at run time. The program is not a bundle, so the application's Info.plist goes into the executable.
if(MACOS)
    set(_qgc_test_plist "${CMAKE_CURRENT_BINARY_DIR}/QGCUnitTests.plist")
    set(MACOSX_BUNDLE_BUNDLE_NAME QGCUnitTests)
    set(MACOSX_BUNDLE_EXECUTABLE_NAME QGCUnitTests)
    set(MACOSX_BUNDLE_GUI_IDENTIFIER "${QGC_MACOS_BUNDLE_ID}")
    configure_file("${QGC_MACOS_PLIST_PATH}" "${_qgc_test_plist}")
    set_target_properties(
        QGCUnitTests
        PROPERTIES
            LINK_DEPENDS "${_qgc_test_plist}"
            MACOSX_BUNDLE_INFO_PLIST "${_qgc_test_plist}"
    )
    target_link_options(QGCUnitTests PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${_qgc_test_plist}")
endif()

# ----------------------------------------------------------------------------
# Test Dependencies
# ----------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Test MultimediaQuickPrivate)
add_library(QGCTestSupport INTERFACE)
target_link_libraries(
    QGCTestSupport
    INTERFACE
        QGCCore
        Qt6::Test
        QGCTestTiming
)
target_compile_definitions(
    QGCTestSupport
    INTERFACE
        QGC_UNITTEST_BUILD
        $<$<TARGET_EXISTS:QGCGStreamerVideo>:QGC_GST_STREAMING>
)
target_include_directories(
    QGCTestSupport
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Portable
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework/BaseClasses
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework/Fixtures
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework/QmlTesting
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework/Benchmarking
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestFramework/PropertyTesting
)
target_precompile_headers(
    QGCTestSupport
    INTERFACE
        "${CMAKE_SOURCE_DIR}/src/pch.h"
        <QtTest/QTest>
)
if(MSVC)
    target_compile_options(
        QGCTestSupport INTERFACE
        /bigobj
        /Zc:preprocessor
    )
endif()
target_link_libraries(
    QGCUnitTests
    PRIVATE
        QGCTestSupport
        QGCMAVLinkEvents
)

# ----------------------------------------------------------------------------
# CTest Integration (CTest included in root CMakeLists.txt)
# ----------------------------------------------------------------------------
include(QGCTest)
include(Coverage)
include(Sanitizers)

# Sanitizers, coverage and Windows' debug runtime and Qt add significant runtime overhead; expand CTest per-test
# limits to avoid false timeout failures in the CI jobs that use them.
if(QGC_ENABLE_ASAN
   OR QGC_ENABLE_UBSAN
   OR QGC_ENABLE_TSAN
   OR QGC_ENABLE_MSAN
   OR QGC_ENABLE_COVERAGE
   OR (MSVC AND CMAKE_BUILD_TYPE STREQUAL "Debug")
)
    # Preserve longer user timeouts while allowing for the instrumentation.
    macro(_qgc_raise_test_timeout variable minimum description)
        if(${variable} LESS ${minimum})
            set(${variable}
                ${minimum}
                CACHE STRING "${description}" FORCE
            )
        endif()
    endmacro()
    _qgc_raise_test_timeout(QGC_TEST_TIMEOUT_UNIT 180 "Timeout for unit tests (seconds)")
    _qgc_raise_test_timeout(QGC_TEST_TIMEOUT_INTEGRATION 360 "Timeout for integration tests (seconds)")
    _qgc_raise_test_timeout(QGC_TEST_TIMEOUT_SLOW 540 "Timeout for slow tests (seconds)")
    _qgc_raise_test_timeout(QGC_TEST_TIMEOUT_DEFAULT 270 "Default test timeout (seconds)")
    set(QGC_TEST_TIMEOUT_EXTENDED 360)
else()
    set(QGC_TEST_TIMEOUT_EXTENDED 180)
endif()

# ============================================================================
# Test Subdirectories
# ============================================================================

include(LibraryBoundaryChecks)
foreach(target IN ITEMS QGCMAVLink QGCMAVLinkEvents QGCComms QGCLinkManager)
    qgc_add_library_consumer(
        ${target}
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/${target}Consumer.cc"
        LABELS Unit Comms
        TIMEOUT 30
    )
endforeach()

qgc_add_library_consumer(
    QGCFactSystem
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/QGCFactSystemConsumer.cc"
    LABELS Unit FactSystem
    TIMEOUT 30
)

qgc_check_library_headers(QGCFirmwareFeatures)
qgc_check_library_headers(QGCParameterMetaData)
foreach(
    target IN
    ITEMS
        QGCComponentInformation
        QGCVehicle
        QGCVehicleCommands
        QGCVehicleFacts
        QGCVehicleFTP
        QGCVehicleParameters
        QGCVehicleStateMachine
)
    qgc_add_library_consumer(
        ${target}
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/${target}Consumer.cc"
        LABELS Unit Vehicle
        TIMEOUT 30
    )
endforeach()

qgc_add_library_consumer(
    QGCSettings
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/QGCSettingsConsumer.cc"
    LABELS Unit Settings
    TIMEOUT 30
)

qgc_add_library_consumer(
    QGCPluginAPI
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/QGCPluginAPIConsumer.cc"
    LABELS Unit API
    TIMEOUT 30
)

qgc_add_library_consumer(
    QGCGPS
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/QGCGPSConsumer.cc"
    LABELS Unit GPS
    TIMEOUT 30
)

qgc_add_library_consumer(
    QGCMapGeometry
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/QGCMapGeometryConsumer.cc"
    LABELS Unit MapGeometry
    TIMEOUT 30
)

foreach(target IN ITEMS QGCMapTiles QGCTerrain)
    qgc_add_library_consumer(
        ${target}
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/${target}Consumer.cc"
        LABELS Unit Terrain
        TIMEOUT 30
    )
endforeach()

add_subdirectory(Utilities/Timing/Support)
add_subdirectory(UnitTestFramework)
target_link_libraries(
    QGCTestSupport
    INTERFACE
        nanobench
        rapidcheck
)
if(TARGET Qt6::QuickTest)
    target_link_libraries(QGCTestSupport INTERFACE Qt6::QuickTest)
endif()

# Link objects directly so suites registered by static constructors survive dead stripping.
# Each group compiles its PCH with the definitions of its own dependencies.
function(qgc_add_test_group _qgc_test_target)
    cmake_parse_arguments(PARSE_ARGV 1 GROUP "" "" "DIRECTORIES;LIBRARIES;INCLUDES")
    add_library(${_qgc_test_target} OBJECT)
    target_link_libraries(
        ${_qgc_test_target}
        PRIVATE
            QGCTestSupport
            ${GROUP_LIBRARIES}
    )
    target_include_directories(${_qgc_test_target} PRIVATE ${GROUP_INCLUDES})
    add_dependencies(${_qgc_test_target} qgc-analysis-headers)
    set_property(
        TARGET ${_qgc_test_target}
        APPEND
        PROPERTY AUTOGEN_TARGET_DEPENDS qgc-analysis-headers
    )
    foreach(_directory IN LISTS GROUP_DIRECTORIES)
        add_subdirectory(${_directory})
    endforeach()
    qgc_track_test_moc_sources(${_qgc_test_target})
    target_link_libraries(QGCUnitTests PRIVATE ${_qgc_test_target})
    set_property(
        TARGET QGCUnitTests
        APPEND
        PROPERTY QGC_TEST_GROUPS ${_qgc_test_target}
    )
endfunction()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(Android/Serial)
endif()
qgc_add_test_group(
    QGCGPSTests
    DIRECTORIES GPS
    LIBRARIES QGCGPSCore QGCNTRIPHttp
    INCLUDES Comms
)
qgc_add_test_group(
    QGCVehicleTests
    DIRECTORIES
        ADSB
        AutoPilotPlugins
        Camera
        Comms
        FactSystem
        FollowMe
        Gimbal
        Joystick
        MAVLink
        Settings
        Vehicle
    LIBRARIES QGCSDL QGCGPSTestTransports QGCMAVLinkEvents
    INCLUDES GPS QmlUITests Utilities/StateMachine/states
)
qgc_add_test_group(
    QGCPlanTests
    DIRECTORIES AnalyzeView GeoMap MissionManager MapTiles Terrain
    LIBRARIES QGCMapTiles QGCGeoFormats QGCCompression QGCParsing
    INCLUDES Utilities/Compression
)
qgc_add_test_group(
    QGCUtilitiesTests
    DIRECTORIES Utilities
    LIBRARIES QGCCommandLine QGCCompression QGCGeoFormats QGCPlatform QGCParsing QGCNetwork
)
qgc_add_test_group(
    QGCVideoTests
    DIRECTORIES VideoManager
    LIBRARIES QGCQtMultimediaVideo Qt6::MultimediaPrivate Qt6::MultimediaQuickPrivate
    INCLUDES GPS
)
if(TARGET QGCFFmpegVideo)
    qgc_add_test_group(
        QGCFFmpegTests
        DIRECTORIES VideoManager/FFmpeg
        LIBRARIES QGCFFmpegVideo FFmpeg::avformat FFmpeg::avcodec FFmpeg::avutil
        INCLUDES VideoManager
    )
endif()
qgc_add_test_group(
    QGCUITests
    DIRECTORIES QmlControls FlyView QmlUITests
    LIBRARIES QGCMapTiles QGCCompression QGCGPSProtocolTestSupport QGCMAVLinkEvents
    INCLUDES AnalyzeView Camera GPS Joystick Utilities/Compression VideoManager
)
qgc_generate_test_labels(QGCUnitTests)
qgc_track_test_moc_sources(QGCUnitTests)

# Check direct and linked include directories without copying dependencies into the runner.
get_target_property(_qgc_core_includes QGCCore INCLUDE_DIRECTORIES)
get_target_property(_qgc_core_links QGCCore LINK_LIBRARIES)
foreach(_qgc_link IN LISTS _qgc_core_links)
    if(TARGET "${_qgc_link}")
        get_target_property(_qgc_link_includes ${_qgc_link} INTERFACE_INCLUDE_DIRECTORIES)
        if(_qgc_link_includes)
            list(APPEND _qgc_core_includes ${_qgc_link_includes})
        endif()
    endif()
endforeach()
foreach(_qgc_include IN LISTS _qgc_core_includes)
    string(REGEX REPLACE "^\\$<BUILD_INTERFACE:(.*)>$" "\\1" _qgc_include "${_qgc_include}")
    cmake_path(IS_PREFIX CMAKE_CURRENT_SOURCE_DIR "${_qgc_include}" NORMALIZE _qgc_is_test_include)
    if(_qgc_is_test_include)
        message(FATAL_ERROR "QGC: '${_qgc_include}' is an include directory of QGCCore. Attach test include " "directories and test support libraries to the test targets instead.")
    endif()
endforeach()

qgc_configure_local_targets()
