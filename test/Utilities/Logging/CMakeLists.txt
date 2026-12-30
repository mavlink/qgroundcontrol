target_sources(
    ${_qgc_test_target}
    PRIVATE
        LogTestHelpers.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LoggingQmlBindingTest
    LIGHTWEIGHT
        LogEntryTest
        LogFormatterTest
        LogManagerTest
        LoggingCategoryModelTest
    SEPARATE LogModelTest
    LABELS Unit Utilities
)
