cmake_minimum_required(VERSION 3.25)

project(QGCMultiConfigCTest LANGUAGES NONE)

if(NOT QGC_MODULE_DIR)
    message(FATAL_ERROR "QGC_MODULE_DIR is required")
endif()

add_custom_target(QGCUnitTests COMMENT "Fixture target for QGCTest dependencies")
set(VALGRIND_EXECUTABLE valgrind)
set(QGC_VALGRIND_TIMEOUT_MULTIPLIER 20)
# Older CTest versions require an existing checker even for --show-only. This fixture only lists tests.
set(MEMORYCHECK_TYPE Valgrind)
set(MEMORYCHECK_COMMAND "${CMAKE_COMMAND}")
file(WRITE "${CMAKE_BINARY_DIR}/CTestCustom.cmake" "")
set(QGC_BUILD_TESTING ON)
include(CTest)
include("${QGC_MODULE_DIR}/QGCTest.cmake")

add_test(NAME PassingTest COMMAND "${CMAKE_COMMAND}" -E true)
set_tests_properties(
    PassingTest
    PROPERTIES
        LABELS Unit
        TIMEOUT 7
)
_qgc_add_memcheck_test(PassingTest 7 "${CMAKE_COMMAND}" -E true)
