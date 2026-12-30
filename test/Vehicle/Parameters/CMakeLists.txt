target_sources(
    QGCUnitTests
    PRIVATE
        ParameterManagerTest.cc
        ParameterManagerTest.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(FactPanelControllerTest LABELS Integration Vehicle)
add_qgc_test_suites(HashCheckTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(ParameterManagerTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED} SHARDS 3)
