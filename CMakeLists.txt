# ============================================================================
# QGroundControl CMake Build Configuration
# ============================================================================

cmake_minimum_required(VERSION 3.28)

# ----------------------------------------------------------------------------
# CMake Module Paths
# ----------------------------------------------------------------------------
list(
    APPEND
    CMAKE_MODULE_PATH
    "${CMAKE_SOURCE_DIR}/cmake"
    "${CMAKE_SOURCE_DIR}/cmake/install"
    "${CMAKE_SOURCE_DIR}/cmake/install/CPack"
    "${CMAKE_SOURCE_DIR}/cmake/modules"
    "${CMAKE_SOURCE_DIR}/cmake/platform"
)

include(Helpers)
include(Launchers)

# ----------------------------------------------------------------------------
# Default Build Type
# ----------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE
        "Release"
        CACHE STRING "Build type (Debug or Release)" FORCE
    )
    message(STATUS "No build type specified. Defaulting to Release.")
endif()

# ----------------------------------------------------------------------------
# CMake Policy Configuration
# ----------------------------------------------------------------------------
set(CMAKE_REQUIRED_QUIET ON)
set(CMAKE_POLICY_VERSION_MINIMUM ${CMAKE_MINIMUM_REQUIRED_VERSION})
# QGC does not use C++20 modules; skip the import scanning CMP0155 enables for C++20 targets.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# ============================================================================
# Custom Build Configuration
# ============================================================================

# Load default options and allow custom builds to override
include(CustomOptions)

if(NOT QGC_CUSTOM_DIR
   OR IS_ABSOLUTE "${QGC_CUSTOM_DIR}"
   OR QGC_CUSTOM_DIR MATCHES "(^|[/\\\\])[.][.]([/\\\\]|$)"
)
    message(FATAL_ERROR "QGC_CUSTOM_DIR must be a non-empty path relative to the source root without '..': " "'${QGC_CUSTOM_DIR}'")
endif()

option(QGC_VERBOSE_CONFIGURE "Prefix configure messages with module context labels" OFF)
set(CMAKE_MESSAGE_CONTEXT_SHOW ${QGC_VERBOSE_CONFIGURE})
list(APPEND CMAKE_MESSAGE_CONTEXT qgc)

# build-config.json is the source of truth; keep cmake_minimum_required(...) above in sync.
if(CMAKE_VERSION VERSION_LESS QGC_CONFIG_CMAKE_MINIMUM)
    message(FATAL_ERROR "QGC: requires CMake ${QGC_CONFIG_CMAKE_MINIMUM}+, found ${CMAKE_VERSION}")
endif()

if(IS_DIRECTORY "${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}")
    message(STATUS "QGC: Custom build directory detected: ${QGC_CUSTOM_DIR}")
    set(_qgc_custom_overrides "${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}/cmake/CustomOverrides.cmake")
    if(NOT EXISTS "${_qgc_custom_overrides}" OR NOT EXISTS "${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "QGC custom overlay '${QGC_CUSTOM_DIR}' must contain CMakeLists.txt and " "cmake/CustomOverrides.cmake")
    endif()
    set(QGC_CUSTOM_BUILD ON)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}/cmake")
    include("${_qgc_custom_overrides}")
endif()

# Disable testing if not explicitly enabled
if(NOT QGC_BUILD_TESTING AND NOT QGC_BUILD_PORTABLE_TESTS)
    set(BUILD_TESTING
        OFF
        CACHE BOOL "Disable testing by default" FORCE
    )
endif()

# ============================================================================
# Project Configuration
# ============================================================================

# ----------------------------------------------------------------------------
# Apple-Specific Pre-Project Settings
# ----------------------------------------------------------------------------
# The iOS preset sets CMAKE_SYSTEM_NAME before project(); otherwise this is macOS.
if(APPLE)
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        set(CMAKE_OSX_DEPLOYMENT_TARGET
            "${QGC_CONFIG_IOS_DEPLOYMENT_TARGET}"
            CACHE STRING "iOS minimum deployment target"
        )
    else()
        set(CMAKE_OSX_DEPLOYMENT_TARGET
            "${QGC_CONFIG_MACOS_DEPLOYMENT_TARGET}"
            CACHE STRING "macOS minimum deployment target"
        )
        if(QGC_MACOS_UNIVERSAL_BUILD)
            set(CMAKE_OSX_ARCHITECTURES "x86_64h;arm64")
        endif()
    endif()
endif()

# ----------------------------------------------------------------------------
# Git Integration & Version Extraction
# ----------------------------------------------------------------------------
include(Git)

# ----------------------------------------------------------------------------
# Compiler Caching Configuration
# ----------------------------------------------------------------------------
qgc_forget_cached_launchers()
if(QGC_USE_CACHE)
    qgc_config_caching()
endif()

include(HostEnvironment)
qgc_warn_build_environment()
if(QGC_USE_CACHE)
    qgc_warn_old_ccache()
endif()
qgc_skip_ccache_links()

# ----------------------------------------------------------------------------
# Project Declaration
# ----------------------------------------------------------------------------
# CMake 4.5 treats qt-cmake's bin/../ path as a toolchain change inside try_compile().
# Keep the preset or -D toolchain instead of letting the probe inherit the wrapper's default.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5
   AND CMAKE_TOOLCHAIN_FILE
   AND NOT "$ENV{CMAKE_TOOLCHAIN_FILE}" STREQUAL "${CMAKE_TOOLCHAIN_FILE}"
)
    unset(ENV{CMAKE_TOOLCHAIN_FILE}) # cmake-lint: disable=W0106
endif()

project(
    ${QGC_APP_NAME}
    VERSION ${QGC_APP_VERSION}
    DESCRIPTION "${QGC_APP_DESCRIPTION}"
    HOMEPAGE_URL "https://${QGC_ORG_DOMAIN}"
    LANGUAGES C CXX
)

# Ninja otherwise makes each custom command (rcc, Qt metatypes and type registration) wait for every target its
# target links, which runs the libraries, the tests and the application one after another. Commands must therefore
# list the files they read in DEPENDS: a target name alone no longer orders them. The end of this file restores the
# default for Qt's APK steps.
set(CMAKE_ADD_CUSTOM_COMMAND_DEPENDS_EXPLICIT_ONLY ON)

# ============================================================================
# CMake & Build System Configuration
# ============================================================================

# Standard CMake modules
include(GNUInstallDirs)
include(FetchContent)
include(CMakePrintHelpers)
if(QGC_BUILD_TESTING OR QGC_BUILD_PORTABLE_TESTS)
    qgc_set_memcheck_options()
    include(CTest)
    enable_testing()
endif()

# ----------------------------------------------------------------------------
# CPM (CMake Package Manager) Configuration
# ----------------------------------------------------------------------------
if(NOT CPM_SOURCE_CACHE)
    if(DEFINED ENV{CPM_SOURCE_CACHE} AND NOT "$ENV{CPM_SOURCE_CACHE}" STREQUAL "")
        set(CPM_SOURCE_CACHE
            "$ENV{CPM_SOURCE_CACHE}"
            CACHE PATH "CPM source cache directory"
        )
    else()
        set(CPM_SOURCE_CACHE
            "${CMAKE_SOURCE_DIR}/.cache/CPM"
            CACHE PATH "CPM source cache directory"
        )
    endif()
endif()
include(CPM)
include(GitSparseCheckout)

# CPM drops the empty value of GIT_SUBMODULES "". Exclude all submodules in the clone's
# Git config for packages that only use them for tests, examples or benchmarks.
set(QGC_GIT_NO_SUBMODULES "submodule.active=:(exclude)*")

# ----------------------------------------------------------------------------
# Toolchain Configuration (Compiler, Linker, Build Settings)
# ----------------------------------------------------------------------------
qgc_warn_ccache_compiler()
include(Toolchain)

# ----------------------------------------------------------------------------
# Python interpreter for code generators (prefer workspace .venv)
# ----------------------------------------------------------------------------
include(PythonVenv)
find_package(Python3 ${QGC_PYTHON_VERSION} REQUIRED COMPONENTS Interpreter)
include(QGCQmlCodegen)

# Set before a dependency looks for pkg-config itself: on macOS it could find the tools environment's launcher.
if(CMAKE_HOST_APPLE)
    include(ApplePkgConfig)
    qgc_find_apple_pkg_config(PKG_CONFIG_EXECUTABLE)
endif()

# ----------------------------------------------------------------------------
# Output Directories
# ----------------------------------------------------------------------------
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
if(ANDROID)
    set(CMAKE_PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
else()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
endif()

# ----------------------------------------------------------------------------
# CMake Policies
# ----------------------------------------------------------------------------
# CMP0168: Modern FetchContent integration
if(POLICY CMP0168)
    cmake_policy(SET CMP0168 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0168 NEW)
endif()

# CMP0141: MSVC debug information format
cmake_policy(SET CMP0141 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0141 NEW)

# CMP0075: Include files in CheckIncludeFile
cmake_policy(SET CMP0075 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0075 NEW)

# CMP0194: zstd enables ASM unconditionally but adds no assembler sources under MSVC; OLD lets cl
# stand in instead of failing on runner images without a GNU assembler on PATH
if(POLICY CMP0194)
    cmake_policy(SET CMP0194 OLD)
    set(CMAKE_POLICY_DEFAULT_CMP0194 OLD)
endif()

# CMP0207: Match runtime dependency filters against forward-slash paths
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0207 NEW)
endif()

# ============================================================================
# Vulkan Headers (needed by Qt on Windows when Vulkan SDK is not installed)
# ============================================================================
if(WIN32)
    include(VulkanHeaders)
endif()

# ============================================================================
# Qt6 Configuration
# ============================================================================

set(QT_NO_PRIVATE_MODULE_WARNING ON)

find_package(Qt6 ${QGC_QT_MINIMUM_VERSION} QUIET COMPONENTS Core)
if(NOT Qt6_FOUND)
    message(
        FATAL_ERROR "Qt6 ${QGC_QT_MINIMUM_VERSION}+ not found.\n" "Set CMAKE_PREFIX_PATH to your Qt installation, e.g.:\n"
                    "  cmake -DCMAKE_PREFIX_PATH=~/Qt/${QGC_QT_MINIMUM_VERSION}/gcc_64 ..\n" "  (or use qt-cmake which sets this automatically)\n" "Searched: ${CMAKE_PREFIX_PATH}"
    )
endif()

find_package(
    Qt6 ${QGC_QT_MINIMUM_VERSION}...${QGC_QT_MAXIMUM_VERSION} REQUIRED
    COMPONENTS
        Graphs
        Concurrent
        Core
        Gui
        HttpServer
        LinguistTools
        Multimedia
        MultimediaPrivate
        MultimediaQuickPrivate
        Network
        Positioning
        Qml
        QmlIntegration
        Quick
        QuickControls2
        QuickDialogs2Private
        QuickDialogs2UtilsPrivate
        QuickTemplates2Private
        QuickVectorImage
        QuickWidgets
        Sensors
        Sql
        Svg
        TextToSpeech
        Xml
        Quick3D
        StateMachine
    OPTIONAL_COMPONENTS Bluetooth OpenGL QuickTest SerialPort Test
)

if(LINUX AND NOT ANDROID)
    find_package(Qt6 ${QGC_QT_MINIMUM_VERSION}...${QGC_QT_MAXIMUM_VERSION} COMPONENTS WaylandClient)
endif()

# On Android QGC has its own serial port (src/Android/Serial), under the class and header names of Qt Serial Port,
# which Qt installs there as well and whose classes differ in size. Every target of an Android build therefore finds
# QGC's <QtSerialPort/...> headers ahead of Qt's, whether or not it links QGCAndroidSerialPort: nothing would report
# a target that compiled against Qt's classes. Directory scope is intentional for that, set before the first
# directory is added.
if(ANDROID)
    include_directories(BEFORE "${CMAKE_SOURCE_DIR}/src/Android/Serial/include")
endif()

if(QGC_USE_MOCCACHE)
    qgc_config_moccache()
endif()

qgc_config_rcc_launcher()
qgc_config_qmlcachegen_launcher()

qt_standard_project_setup(REQUIRES ${QGC_QT_MINIMUM_VERSION} SUPPORTS_UP_TO ${QGC_QT_MAXIMUM_VERSION} I18N_SOURCE_LANGUAGE en)

if(QT_QML_NO_CACHEGEN)
    add_compile_definitions(QT_QML_NO_CACHEGEN)
endif()

# ============================================================================
# QGroundControl Resources
# ============================================================================

set(QGC_APP_RESOURCES
    "${CMAKE_SOURCE_DIR}/resources/BingNoTileBytes.dat"
    "${CMAKE_SOURCE_DIR}/resources/CameraGimbal.png"
    "${CMAKE_SOURCE_DIR}/resources/chevron-double-right.svg"
    "${CMAKE_SOURCE_DIR}/resources/GeoFence.svg"
    "${CMAKE_SOURCE_DIR}/resources/QGCLogoFull.svg"
    "${CMAKE_SOURCE_DIR}/resources/QGCLogoWhite.svg"
    "${CMAKE_SOURCE_DIR}/resources/QGCLogoArrow.svg"
    "${CMAKE_SOURCE_DIR}/resources/rtl.svg"
    "${CMAKE_SOURCE_DIR}/resources/SplashScreen.png"
    "${CMAKE_SOURCE_DIR}/resources/takeoff.svg"
    "${CMAKE_SOURCE_DIR}/resources/TrashCan.svg"
    "${CMAKE_SOURCE_DIR}/resources/TrashDelete.svg"
    "${CMAKE_SOURCE_DIR}/resources/WarningEmergency.svg"
    "${CMAKE_SOURCE_DIR}/resources/XDelete.svg"
    "${CMAKE_SOURCE_DIR}/resources/icons/qgroundcontrol.ico"
)
qgc_set_qt_resource_alias(${QGC_APP_RESOURCES})
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/SplashScreen.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "SplashScreen"
)

set(QGC_FONT_RESOURCES "${CMAKE_SOURCE_DIR}/resources/fonts/OpenSans-Regular.ttf" "${CMAKE_SOURCE_DIR}/resources/fonts/OpenSans-Semibold.ttf"
                       "${CMAKE_SOURCE_DIR}/resources/fonts/NanumGothic-Regular.ttf" "${CMAKE_SOURCE_DIR}/resources/fonts/NanumGothic-Bold.ttf"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/fonts/OpenSans-Regular.ttf"
    PROPERTIES
        QT_RESOURCE_ALIAS "opensans"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/fonts/OpenSans-Semibold.ttf"
    PROPERTIES
        QT_RESOURCE_ALIAS "opensans-demibold"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/fonts/NanumGothic-Regular.ttf"
    PROPERTIES
        QT_RESOURCE_ALIAS "NanumGothic-Regular"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/fonts/NanumGothic-Bold.ttf"
    PROPERTIES
        QT_RESOURCE_ALIAS "NanumGothic-Bold"
)

# ============================================================================
# QGroundControl Executable Target
# ============================================================================

include(Hardening)
qgc_apply_global_hardening()

qt_add_executable(
    ${CMAKE_PROJECT_NAME} WIN32 # Windows GUI application
    MACOSX_BUNDLE # macOS application bundle
)

# Everything but main(), shared by the application and QGCUnitTests. Link it with qgc_link_core().
# Static because qt_add_qml_module() accepts no object library.
qt_add_library(QGCCore STATIC)

qgc_add_big_resources(
    QGCCore qgc_fonts
    PREFIX "/fonts"
    BASE "${CMAKE_SOURCE_DIR}/resources/fonts"
    FILES
        ${QGC_FONT_RESOURCES}
)

qt_add_resources(
    QGCCore qgc_app_resources
    PREFIX "/res"
    BASE "${CMAKE_SOURCE_DIR}/resources"
    FILES
        ${QGC_APP_RESOURCES}
)

include(Sanitizers)

include(Coverage)

# The autogen step (moc) of every project target waits for the generated protocol headers instead of the libraries
# the target links (qgc_configure_target). Custom builds may introduce additional generators, so they retain CMake's
# dependency graph.
if(NOT QGC_CUSTOM_BUILD)
    set(QGC_AUTOGEN_TARGET_DEPENDS qgc-analysis-headers)
endif()

qgc_apply_warning_flags()

# ============================================================================
# Custom Build Subdirectory
# ============================================================================

# Custom Android package overlays must exist before platform deployment setup.
if(QGC_CUSTOM_BUILD)
    add_subdirectory("${QGC_CUSTOM_DIR}")
endif()

# ----------------------------------------------------------------------------
# Platform-Specific Configuration
# ----------------------------------------------------------------------------
if(WIN32)
    include(Windows)
elseif(APPLE)
    include(Apple)
elseif(ANDROID)
    include(Android)
elseif(LINUX)
    include(Linux)
endif()

# ----------------------------------------------------------------------------
# QML Module Configuration
# ----------------------------------------------------------------------------
qt_add_qml_module(
    QGCCore
    URI QGC
    VERSION 1.0
    RESOURCE_PREFIX /qml
    IMPORTS
        QtQuick
        QtQuick.Controls
        QtQuick.Dialogs
        QtQuick.Layouts
    # Application types expose GPS library types registered by the GPS module.
    DEPENDENCIES
        QGroundControl.GPS
    NO_PLUGIN
)

if(NOT QGC_CUSTOM_BUILD)
    # List the slow generated sources early so Ninja can overlap them with the application sources.
    qgc_optimize_autogen_sources(QGCCore)
endif()

# ----------------------------------------------------------------------------
# Source & Test Subdirectories
# ----------------------------------------------------------------------------
if(QGC_BUILD_TESTING)
    # Marks test-capable builds at the preprocessor level so production code can
    # compile out unit-test-only hooks (e.g. QGCCacheWorker::setUnitTestTileGenerator).
    # Directory scope is intentional: the hooks live in sources compiled into several
    # targets (QGCCore, QGroundControlModule, QGCMapTiles), so a single
    # target-scoped definition would not cover them all.
    add_compile_definitions(QGC_UNITTEST_BUILD)
endif()
if(QGC_ENABLE_MOCKLINK)
    add_compile_definitions(QGC_ENABLE_MOCKLINK)
endif()

# Global flags are final here, and the dependencies under src/ run most configure checks.
include(CheckResultCache)
qgc_restore_check_results()

add_subdirectory(src)

if(QGC_BUILD_TESTING)
    add_subdirectory(test)
    # Exclude test directory from translation scanning
    set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/test" PROPERTY QT_EXCLUDE_FROM_TRANSLATION ON)
    add_subdirectory(cmake/GStreamer/tests)
    add_subdirectory(cmake/tests)
endif()

# A thin archive lists QGCCore's objects instead of copying them, about 1 GB in a Debug build. Set after the
# subdirectories, whose libraries keep the default.
if(LINUX)
    set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> qcT <TARGET> <LINK_FLAGS> <OBJECTS>")
endif()

add_custom_target(
    qgc-analysis-headers
    DEPENDS mavlink_enums mavlink_instance_fields generate_c_headers libevents_receive
    COMMENT "Generate protocol headers for compiler analysis"
)

if(QGC_AUTOGEN_TARGET_DEPENDS
   AND QGC_BUILD_TESTING
   AND CMAKE_GENERATOR STREQUAL "Ninja"
)
    add_test(
        NAME CMake.AutogenGraph COMMAND "${CMAKE_COMMAND}" "-DNINJA=${CMAKE_MAKE_PROGRAM}" "-DBUILD_DIR=${PROJECT_BINARY_DIR}" "-DAPP_TARGET=QGCCore" -P
                                        "${CMAKE_SOURCE_DIR}/cmake/tests/check_autogen_graph.cmake"
    )
    set_tests_properties(CMake.AutogenGraph PROPERTIES LABELS "CMake;Unit")
endif()

if(QGC_BUILD_PORTABLE_TESTS)
    add_subdirectory(test/Portable)
endif()

# Apply compile policy after all project targets exist.
qgc_configure_directory_targets("${CMAKE_SOURCE_DIR}/src")
if(QGC_CUSTOM_BUILD)
    qgc_configure_directory_targets("${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}")
endif()
if(QGC_BUILD_TESTING)
    qgc_configure_directory_targets("${CMAKE_SOURCE_DIR}/test")
endif()
# test/Portable is added from this directory, so configuring test/ does not reach it.
if(QGC_BUILD_PORTABLE_TESTS)
    qgc_configure_directory_targets("${CMAKE_SOURCE_DIR}/test/Portable")
endif()

# ----------------------------------------------------------------------------
# Translation/Localization Configuration
# ----------------------------------------------------------------------------
file(GLOB TS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/translations/qgc_*.ts")
# Exclude pseudo-localization files from non-debug builds.
# Multi-config generators (VS, Xcode, Ninja Multi-Config) do not set CMAKE_BUILD_TYPE
# at configure time, so _eo files cannot be conditionally included for Debug only —
# excluding them from all multi-config configurations avoids shipping them in Release.
get_property(_qgc_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_qgc_is_multi_config OR NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(FILTER TS_SOURCES EXCLUDE REGEX "_eo\\.ts$")
endif()

set(QT_NO_MISSING_CATALOG_LANGUAGE_WARNING ON)

# Embed the catalogs as big resources at the same :/i18n/ paths. Qt's own embedding stays for Xcode,
# which needs its lrelease ordering workaround and cannot use two-pass resources for iOS.
if(CMAKE_GENERATOR STREQUAL "Xcode")
    set(_qgc_translation_embedding RESOURCE_PREFIX "/")
else()
    set(_qgc_translation_embedding QM_FILES_OUTPUT_VARIABLE _qgc_qm_files)
endif()

qt_add_translations(
    ${CMAKE_PROJECT_NAME}
    TS_FILES
        ${TS_SOURCES}
        ${_qgc_translation_embedding}
    LUPDATE_OPTIONS -no-obsolete
    TS_FILE_DIR "${CMAKE_SOURCE_DIR}/translations"
    TS_FILE_BASE ${CMAKE_PROJECT_NAME} QM_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/i18n" MERGE_QT_TRANSLATIONS
)

if(_qgc_qm_files)
    qgc_add_big_resources(
        QGCCore ${CMAKE_PROJECT_NAME}_translations
        PREFIX "/"
        BASE "${CMAKE_BINARY_DIR}"
        FILES
            ${_qgc_qm_files}
    )
endif()

# ----------------------------------------------------------------------------
# Qt Quick Controls Configuration
# ----------------------------------------------------------------------------
qgc_set_qt_resource_alias("${CMAKE_SOURCE_DIR}/resources/qtquickcontrols2.conf")

qt_add_resources(
    QGCCore "qgcresources_cmake"
    PREFIX "/"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/qtquickcontrols2.conf"
)

# ----------------------------------------------------------------------------
# Qt Plugin Configuration
# ----------------------------------------------------------------------------
qt_import_plugins(
    ${CMAKE_PROJECT_NAME}
    INCLUDE Qt6::QSvgPlugin Qt6::QOffscreenIntegrationPlugin
    EXCLUDE_BY_TYPE geoservices # Use built-in location plugins
    INCLUDE_BY_TYPE sqldrivers Qt6::QSQLiteDriverPlugin
)

# Linux-specific Qt platform plugins
if(LINUX)
    qt_import_plugins(
        ${CMAKE_PROJECT_NAME}
        INCLUDE
            Qt6::QWaylandIntegrationPlugin # Wayland support (libqwayland.so)
            Qt6::QXcbIntegrationPlugin # X11 support
            Qt6::QEglFSIntegrationPlugin # Embedded GL support
    )
endif()

qgc_apply_moccache()
qgc_order_qmlcachegen()

get_property(_moccache_launcher GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE)
if(_moccache_launcher
   AND QGC_BUILD_TESTING
   AND CMAKE_HOST_APPLE
   AND CMAKE_GENERATOR STREQUAL "Ninja"
)
    add_test(NAME CMake.MoccacheIncludeOrder COMMAND "${QGC_MOCCACHE_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/moccache_launcher.py" --check-include-order "${CMAKE_BINARY_DIR}")
    set_tests_properties(CMake.MoccacheIncludeOrder PROPERTIES LABELS "CMake;Unit")
endif()

# ============================================================================
# Installation & Packaging
# ============================================================================

include(Install)

add_library(QGCVersion STATIC)
qgc_add_version_source(QGCVersion)
target_include_directories(QGCVersion PUBLIC "${CMAKE_BINARY_DIR}")
target_link_libraries(QGCCore PRIVATE QGCVersion)

# ============================================================================
# Build Summary
# ============================================================================

include(PrintSummary)

# Qt adds the APK steps after this file. They order themselves after the binary copy only through a utility target, so
# with explicit dependencies they would package a partial copy.
if(ANDROID)
    set(CMAKE_ADD_CUSTOM_COMMAND_DEPENDS_EXPLICIT_ONLY OFF)
endif()
