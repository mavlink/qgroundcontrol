target_sources(
    ${_qgc_test_target}
    PRIVATE
        TestDirtyObject.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LIGHTWEIGHT
        ObjectItemModelBaseTest
        ObjectListModelBaseTest
        QmlObjectListModelTest
    LABELS Unit Utilities
)
