target_include_directories(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Utilities/Database
)

add_qgc_test_suites(QGCSqlHelperTest LABELS Unit Utilities)
