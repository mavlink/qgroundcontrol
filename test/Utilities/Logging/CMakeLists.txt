target_sources(
    QGCUnitTests
    PRIVATE
        LogTestHelpers.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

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
