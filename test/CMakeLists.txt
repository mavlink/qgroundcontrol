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

# Tests compile against everything QGCCore does, including what its libraries propagate.
# Test include directories and test support libraries go on QGCUnitTests, never on QGCCore:
# its objects would otherwise recompile whenever a test directory is added.
qgc_link_core(QGCUnitTests)
target_compile_options(QGCUnitTests PRIVATE $<TARGET_PROPERTY:QGCCore,COMPILE_OPTIONS>)
target_precompile_headers(
    QGCUnitTests
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src/pch.h"
        <QtTest/QTest>
)
# Tests include generated protocol headers, so order them after the generators.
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
find_package(Qt6 REQUIRED COMPONENTS Test)
target_link_libraries(QGCUnitTests PRIVATE Qt6::Test)

target_include_directories(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Portable
)

# QGC_UNITTEST_BUILD is defined directory-wide from the root CMakeLists.txt when
# QGC_BUILD_TESTING is enabled, covering this target and all src/ targets.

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

add_subdirectory(Utilities/Timing/Support)
target_link_libraries(QGCUnitTests PRIVATE QGCTestTiming)

add_subdirectory(UnitTestFramework)
add_subdirectory(ADSB)
add_subdirectory(AnalyzeView)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(Android/Serial)
endif()
add_subdirectory(AutoPilotPlugins)
add_subdirectory(Camera)
add_subdirectory(VideoManager)
add_subdirectory(Comms)
add_subdirectory(FactSystem)
add_subdirectory(FlyView)
add_subdirectory(FollowMe)
add_subdirectory(GeoMap)
add_subdirectory(Gimbal)
add_subdirectory(GPS)
add_subdirectory(Joystick)
add_subdirectory(MAVLink)
add_subdirectory(MissionManager)
add_subdirectory(MapTiles)
add_subdirectory(QmlControls)
add_subdirectory(Settings)
add_subdirectory(Terrain)
add_subdirectory(Utilities)
add_subdirectory(Vehicle)
add_subdirectory(QmlUITests)
qgc_generate_test_labels(QGCUnitTests)
qgc_track_test_moc_sources(QGCUnitTests)

# ----------------------------------------------------------------------------
# Test Target Dependencies
# ----------------------------------------------------------------------------
# Tests use QGCCore's dependencies, whose usage requirements also mark third-party headers as
# system headers. Only targets visible here can be named; QGCCore brings every dependency to
# the link, so this adds no objects or archives to it.
get_target_property(_qgc_core_links QGCCore LINK_LIBRARIES)
get_target_property(_qgc_core_includes QGCCore INCLUDE_DIRECTORIES)
foreach(_qgc_link IN LISTS _qgc_core_links)
    if(TARGET "${_qgc_link}")
        set_property(
            TARGET QGCUnitTests
            APPEND
            PROPERTY LINK_LIBRARIES "${_qgc_link}"
        )
        get_target_property(_qgc_link_includes ${_qgc_link} INTERFACE_INCLUDE_DIRECTORIES)
        if(_qgc_link_includes)
            list(APPEND _qgc_core_includes ${_qgc_link_includes})
        endif()
    endif()
endforeach()

# QGCCore must not gain a test include directory, its own or a linked library's.
foreach(_qgc_include IN LISTS _qgc_core_includes)
    string(REGEX REPLACE "^\\$<BUILD_INTERFACE:(.*)>$" "\\1" _qgc_include "${_qgc_include}")
    cmake_path(IS_PREFIX CMAKE_CURRENT_SOURCE_DIR "${_qgc_include}" NORMALIZE _qgc_is_test_include)
    if(_qgc_is_test_include)
        message(FATAL_ERROR "QGC: '${_qgc_include}' is an include directory of QGCCore. Attach test include " "directories and test support libraries to QGCUnitTests instead.")
    endif()
endforeach()

qgc_configure_local_targets()
