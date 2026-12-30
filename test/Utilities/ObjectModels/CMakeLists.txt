target_sources(
    QGCUnitTests
    PRIVATE
        TestDirtyObject.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LIGHTWEIGHT
        ObjectItemModelBaseTest
        ObjectListModelBaseTest
        QmlObjectListModelTest
    LABELS Unit Utilities
)
