target_sources(
    ${_qgc_test_target}
    PRIVATE
        ParameterManagerTest.cc
        ParameterManagerTest.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(FactPanelControllerTest LABELS Integration Vehicle)
add_qgc_test_suites(HashCheckTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(ParameterManagerTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED} SHARDS 3)
