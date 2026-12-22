target_sources(
    QGCUnitTests
    PRIVATE
        LogTestHelpers.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LogEntryTest
    LogFormatterTest
    LogManagerTest
    LogModelTest
    LoggingCategoryModelTest
    LoggingQmlBindingTest
    LABELS Unit Utilities
)
