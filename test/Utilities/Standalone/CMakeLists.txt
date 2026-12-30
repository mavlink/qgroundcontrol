cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/modules/LibraryBoundaryChecks.cmake")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(QGCUtilityLibraryTests LANGUAGES CXX)
    enable_testing()
    set(_qgc_utilities_root "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Utilities")
    option(QGC_UTILITY_CRC_ONLY "Build only the Qt-free CRC consumer" OFF)
    option(QGC_UTILITY_QT_FREE_ONLY "Build only Qt-free utility consumers" OFF)
endif()

add_executable(CRC32Consumer Consumers/CRC32.cc)
set_target_properties(
    CRC32Consumer
    PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
)
target_compile_features(CRC32Consumer PRIVATE cxx_std_20)
target_include_directories(CRC32Consumer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Utilities/Math")
add_test(NAME CRC32Consumer COMMAND CRC32Consumer)
set_tests_properties(
    CRC32Consumer
    PROPERTIES
        LABELS "Unit;Utilities"
        TIMEOUT 30
)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    if(QGC_UTILITY_CRC_ONLY)
        return()
    endif()
    add_subdirectory("${_qgc_utilities_root}/Parsing/Wire" Wire)
endif()

qgc_add_library_consumer(
    QGCWire
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Consumers/QGCWire.cc"
    LABELS Unit Utilities
    TIMEOUT 30
)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    if(QGC_UTILITY_QT_FREE_ONLY)
        return()
    endif()
    find_package(
        Qt6 6.8 REQUIRED
        COMPONENTS
            Concurrent
            Core
            Network
            Qml
            Sql
            StateMachine
            Test
    )
    foreach(
        directory
        AppMessages
        Concurrency
        Database
        Diagnostics
        FileSystem
        Format
        Geo/Units
        IO
        Logging/Category
        Math
        Memory
        Network/Client
        Network/IO
        ObjectModels
        Parsing/Json
        StateMachine
        Timing
    )
        string(REPLACE "/" "" _qgc_binary_directory "${directory}")
        add_subdirectory("${_qgc_utilities_root}/${directory}" "${_qgc_binary_directory}")
    endforeach()
endif()

if(NOT TARGET QGCTestTiming)
    add_subdirectory(../Timing/Support TestTiming)
endif()

add_executable(QGCUtilityLibraryTest UtilityLibraryTest.cc)
set_target_properties(
    QGCUtilityLibraryTest
    PROPERTIES
        AUTOMOC ON
)
target_include_directories(QGCUtilityLibraryTest PRIVATE ../../UnitTestFramework)
target_link_libraries(
    QGCUtilityLibraryTest
    PRIVATE
        QGCIO
        QGCTestTiming
        QGCNetworkIO
        QGCJsonValidation
        QGCLoggingCategory
        Qt6::Test
)
add_test(NAME UtilityLibraryTest COMMAND QGCUtilityLibraryTest)
set_tests_properties(
    UtilityLibraryTest
    PROPERTIES
        LABELS "Unit;Utilities"
        TIMEOUT 30
)

qgc_check_library_headers(QGCChecksums)

set(_qgc_utility_libraries
    QGCAppMessages
    QGCClock
    QGCConcurrency
    QGCCoordinateUnits
    QGCDatabase
    QGCDiagnostics
    QGCFileSystem
    QGCFormat
    QGCIO
    QGCJsonValidation
    QGCLoggingCategory
    QGCMath
    QGCNetworkClient
    QGCNetworkIO
    QGCObjectModels
    QGCSecureMemory
    QGCStateMachine
    QGCTiming
)
# These need the version of the application, which only its own build generates.
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    list(APPEND _qgc_utility_libraries QGCCommandLine QGCPlatform)
endif()
foreach(target IN LISTS _qgc_utility_libraries)
    qgc_add_library_consumer(
        ${target}
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Consumers/${target}.cc"
        LABELS Unit Utilities
        TIMEOUT 30
    )
endforeach()
target_compile_features(QGCAppMessagesConsumer PRIVATE cxx_std_20)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
