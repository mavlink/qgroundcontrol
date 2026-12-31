target_include_directories(
    ${_qgc_test_target}
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Utilities/Database
)

add_qgc_test_suites(LIGHTWEIGHT QGCSqlHelperTest LABELS Unit Utilities)
